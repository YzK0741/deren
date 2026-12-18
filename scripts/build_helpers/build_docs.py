#!/usr/bin/env python3
"""Build the Doxygen HTML documentation and the LaTeX reference manual.

The generated output is published to ``docs/html`` and ``docs/latex``.  Every
build first runs in a private directory under ``tmp/docs-build`` so a failed
compile never removes the last successful PDF.  XeLaTeX uses an explicit,
bounded Python pass loop; the historical pdflatex path still prefers make when
it is installed and otherwise uses the manual fallback.

Usage:
    python scripts/build_helpers/build_docs.py
    python scripts/build_helpers/build_docs.py --dry-run
    python scripts/build_helpers/build_docs.py --pdf-only --latex-engine xelatex
    python scripts/build_helpers/build_docs.py --pdf-only --latex-engine pdflatex
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List, Optional, Sequence

from common import (
    REPO_ROOT,
    prepare_tex_environment,
    print_log_tail,
    run_command,
)
from latex_theme import (
    ThemeError,
    apply_theme,
    inject_chapter_roles,
    install_doxygen_aliases,
    normalize_index,
    transform_api_pages,
    transform_generated_structures,
)


ENGINES = ("xelatex", "pdflatex")
MAX_XELATEX_ROUNDS = 8
NAV_FILES = (
    "refman.aux",
    "refman.toc",
    "refman.out",
    "refman.idx",
    "refman.ind",
    "refman.bbl",
    "refman.lof",
    "refman.lot",
)
DEFAULT_LATEX_ENGINE = "xelatex"


class BuildError(RuntimeError):
    """A deterministic documentation build failure."""


class ImageFlake(BuildError):
    """The historical transient xpdf/epstopdf image-read failure."""


def _doxy_path(path: Path) -> str:
    return '"{}"'.format(path.resolve().as_posix().replace('"', '\\"'))


def _candidate_paths(name: str) -> List[Path]:
    if os.name == "nt":
        local = os.environ.get("LOCALAPPDATA")
        program_files = os.environ.get("PROGRAMFILES")
        roots = []
        if local:
            roots.append(Path(local) / "Programs" / "MiKTeX" / "miktex" / "bin" / "x64")
        if program_files:
            roots.append(Path(program_files) / "MiKTeX" / "miktex" / "bin" / "x64")
        return [root / (name + ".exe") for root in roots]
    return []


def find_doxygen() -> Optional[str]:
    found = shutil.which("doxygen")
    if found:
        return found
    candidates = [
        Path(r"C:\Program Files\doxygen\bin\doxygen.exe"),
        Path("/usr/bin/doxygen"),
        Path("/usr/local/bin/doxygen"),
        Path("/opt/homebrew/bin/doxygen"),
    ]
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    return None


def _tool_kind(name: str) -> str:
    if name == "doxygen":
        return "Doxygen"
    if name in ("xelatex", "pdflatex", "makeindex"):
        return "MiKTeX/TeX Live"
    return "build tool"


def require_executable(name: str, path: Optional[str], *, what: str = "executable") -> str:
    if path:
        return path
    candidate_text = ", ".join(str(item) for item in _candidate_paths(name)) or "PATH"
    raise BuildError(
        "missing required {} tool: {} ({}). Looked on PATH and at: {}. "
        "Install the {} component and make {} available on PATH, then rerun; "
        "no fallback engine was used.".format(what, name, _tool_kind(name), candidate_text, _tool_kind(name), name)
    )


def _tex_tool(name: str) -> Optional[str]:
    prepare_tex_environment()
    return shutil.which(name)


def _run_logged(
    command: Sequence[str],
    log_path: Path,
    cwd: Path,
    *,
    env: Optional[Dict[str, str]] = None,
) -> int:
    log_path.parent.mkdir(parents=True, exist_ok=True)
    return run_command(command, cwd=cwd, env=env, check=False, log_path=log_path)


def _write_doxygen_config(
    path: Path,
    repo_root: Path,
    output_root: Path,
    latex_engine: str,
    pdf_only: bool,
    warning_log: Path,
) -> None:
    text = "\n".join([
        "@INCLUDE = {}".format(_doxy_path(repo_root / "Doxyfile")),
        "OUTPUT_DIRECTORY = {}".format(_doxy_path(output_root)),
        "GENERATE_HTML = {}".format("NO" if pdf_only else "YES"),
        "GENERATE_LATEX = YES",
        "HTML_OUTPUT = html",
        "LATEX_OUTPUT = latex",
        "LATEX_CMD_NAME = {}".format(latex_engine),
        "WARN_LOGFILE = {}".format(_doxy_path(warning_log)),
        "",
    ])
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def _sha_or_dash(path: Path) -> str:
    if not path.is_file():
        return "-"
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _state(latex: Path) -> Dict[str, str]:
    return {name: _sha_or_dash(latex / name) for name in NAV_FILES}


def _index_has_entries(index: Path) -> bool:
    if not index.is_file():
        return False
    return any(
        line.startswith("\\indexentry")
        for line in index.read_text(encoding="utf-8", errors="replace").splitlines()
    )


def _rerun_requested(log_text: str) -> bool:
    lowered = log_text.lower()
    return any(marker in lowered for marker in (
        "rerun to get",
        "rerun latex",
        "label(s) may have changed",
        "may have changed. rerun",
        "there were undefined references",
        "hyper reference",
        "undefined on input line",
    ))


def _index_was_read(latex: Path, log_text: str) -> bool:
    """The generated index is input through the .aux and need not appear in the log.

    TeX reports a missing file with "No file refman.ind"; XeTeX otherwise may
    omit the short index inclusion from its transcript.  The authoritative
    check is the normalized file produced by makeindex plus the absence of
    that missing-file warning.
    """
    index = latex / "refman.ind"
    if "no file refman.ind" in log_text.lower():
        return False
    return index.is_file() and "\\begin{theindex}" in index.read_text(encoding="utf-8", errors="replace")


def _is_image_flake(log_text: str) -> bool:
    return (
        "xpdf: reading PDF image failed" in log_text
        or "Problems running epstopdf" in log_text
        or "Unable to load picture or PDF file" in log_text
        or "not a recognized image format" in log_text
    )


def _copy_log(source: Path, destination: Path) -> None:
    if source.is_file():
        shutil.copy2(source, destination)


def _read_log(path: Path) -> str:
    if not path.is_file():
        return ""
    return path.read_text(encoding="utf-8", errors="replace")


def _tail(path: Path, lines: int = 30) -> None:
    print_log_tail(path, lines)


def _tex_environment(latex: Path) -> Dict[str, str]:
    env = os.environ.copy()
    parts = [str(latex)]
    old = env.get("TEXINPUTS", "")
    if old:
        parts.append(old)
    env["TEXINPUTS"] = os.pathsep.join(parts) + os.pathsep
    return env


def _xelatex_loop(
    latex: Path,
    logs: Path,
    repo_root: Path,
    xelatex: str,
    makeindex: str,
    theme_dir: Optional[Path],
) -> List[Dict[str, object]]:
    rounds: List[Dict[str, object]] = []
    previous_state: Optional[Dict[str, str]] = None
    indexed_hash: Optional[str] = None
    converged = False
    for number in range(1, MAX_XELATEX_ROUNDS + 1):
        command_log = logs / "xelatex-round-{0:02d}.log".format(number)
        env = _tex_environment(latex)
        if theme_dir is not None and theme_dir.is_dir():
            env["TEXINPUTS"] = "{}{}{}{}".format(
                theme_dir, os.pathsep, latex, os.pathsep
            ) + env.get("TEXINPUTS", "")
        started = time.time()
        command = [
            xelatex,
            "-interaction=nonstopmode",
            "-halt-on-error",
            "-file-line-error",
            "refman.tex",
        ]
        code = _run_logged(command, command_log, latex, env=env)
        elapsed = round(time.time() - started, 2)
        _copy_log(latex / "refman.log", logs / "xelatex-round-{0:02d}-refman.log".format(number))
        text = _read_log(latex / "refman.log") or _read_log(command_log)
        if code != 0:
            _tail(command_log)
            if _is_image_flake(text):
                raise ImageFlake("retryable generated image read failure")
            raise BuildError("xelatex round {} failed with exit {}; see {}".format(number, code, command_log))

        index = latex / "refman.idx"
        idx_hash = _sha_or_dash(index)
        index_updated = False
        if _index_has_entries(index) and idx_hash != indexed_hash:
            index_log = logs / "makeindex-round-{0:02d}.log".format(number)
            index_command = [makeindex]
            if theme_dir is not None and (theme_dir / "deren.ist").is_file():
                index_command += ["-s", str(theme_dir / "deren.ist")]
            index_command.append("refman.idx")
            mk_code = _run_logged(index_command, index_log, latex)
            if mk_code != 0:
                _tail(index_log)
                raise BuildError("makeindex failed with exit {}; see {}".format(mk_code, index_log))
            try:
                normalize_index(latex / "refman.ind")
            except ThemeError as error:
                raise BuildError("index normalization failed: {}".format(error))
            indexed_hash = idx_hash
            index_updated = True

        state = _state(latex)
        rerun = _rerun_requested(text)
        index_read = (not _index_has_entries(index)) or (_index_was_read(latex, text) and not index_updated)
        stable_pair = previous_state is not None and state == previous_state
        rounds.append({
            "round": number,
            "seconds": elapsed,
            "seconds_total": round(sum(float(item["seconds"]) for item in rounds) + elapsed, 2),
            "exit": code,
            "index_updated": index_updated,
            "index_read": index_read,
            "rerun_requested": rerun,
            "stable_pair": stable_pair,
            "state": state,
        })
        print(
            "xelatex round {0}: {1}s, index_updated={2}, index_read={3}, "
            "rerun={4}, stable={5}".format(number, elapsed, index_updated, index_read, rerun, stable_pair)
        )
        previous_state = state
        if stable_pair and not rerun and index_read and not index_updated:
            converged = True
            break

    summary_path = logs / "xelatex-rounds.json"
    summary_path.write_text(json.dumps(rounds, indent=2) + "\n", encoding="utf-8")
    if not converged:
        last_state = rounds[-1]["state"] if rounds else {}
        reason = "xelatex did not converge within {} rounds".format(MAX_XELATEX_ROUNDS)
        if len(rounds) >= 2 and rounds[-1]["state"] == rounds[-2]["state"]:
            reason += " even though the file state pair was stable"
        reason += " (rerun_requested={}, index_read={}, last_state={})".format(
            rounds[-1]["rerun_requested"] if rounds else None,
            rounds[-1]["index_read"] if rounds else None,
            last_state,
        )
        raise BuildError(reason)
    if not (latex / "refman.pdf").is_file():
        raise BuildError("xelatex completed without producing refman.pdf")
    return rounds


def remove_derived_latex(latex: Path) -> None:
    for name in ("refman.aux", "refman.toc", "refman.out"):
        path = latex / name
        if path.exists():
            path.unlink()


def _pdflatex_legacy(
    latex: Path,
    logs: Path,
    pdflatex: str,
    *,
    draft: bool,
    number: int,
) -> int:
    command = [pdflatex]
    if draft:
        command.append("-draftmode")
    command += ["-interaction=nonstopmode", "-halt-on-error", "refman.tex"]
    log = logs / "pdflatex-pass-{0:02d}.log".format(number)
    code = _run_logged(command, log, latex)
    _copy_log(latex / "refman.log", logs / "pdflatex-pass-{0:02d}-refman.log".format(number))
    if code == 0:
        return 0
    _tail(log)
    if _is_image_flake(_read_log(log)) or _is_image_flake(_read_log(latex / "refman.log")):
        raise ImageFlake("retryable generated image read failure")
    raise BuildError("pdflatex failed with exit {}; see {}".format(code, log))


def _manual_latex_legacy(
    latex: Path,
    logs: Path,
    pdflatex: str,
    makeindex: Optional[str],
) -> None:
    print("== latex via pdflatex (no make found, output suppressed) ==")
    _pdflatex_legacy(latex, logs, pdflatex, draft=True, number=1)
    index = latex / "refman.idx"
    if _index_has_entries(index):
        if not makeindex:
            require_executable("makeindex", None, what="index")
        index_log = logs / "makeindex-legacy-01.log"
        code = _run_logged([makeindex or "makeindex", "refman.idx"], index_log, latex)
        if code != 0:
            _tail(index_log)
            raise BuildError("makeindex failed with exit {}; see {}".format(code, index_log))
    count = 0
    fingerprint = _state(latex)
    while _rerun_requested(_read_log(latex / "refman.log")):
        if count >= 4:
            raise BuildError("pdflatex legacy fallback did not converge")
        _pdflatex_legacy(latex, logs, pdflatex, draft=True, number=count + 2)
        count += 1
        state = _state(latex)
        if state == fingerprint:
            break
        fingerprint = state
    if _index_has_entries(index) and makeindex:
        index_log = logs / "makeindex-legacy-02.log"
        code = _run_logged([makeindex, "refman.idx"], index_log, latex)
        if code != 0:
            _tail(index_log)
            raise BuildError("makeindex failed with exit {}; see {}".format(code, index_log))
    _pdflatex_legacy(latex, logs, pdflatex, draft=False, number=count + 2)
    if not (latex / "refman.pdf").is_file():
        raise BuildError("pdflatex completed without producing refman.pdf")


def _compile_pdflatex_legacy(
    latex: Path,
    logs: Path,
    pdflatex: str,
    makeindex: Optional[str],
) -> None:
    remove_derived_latex(latex)
    make = shutil.which("make") or shutil.which("gmake")
    if make:
        print("== latex via make (isolated generated Makefile) ==")
        log = logs / "pdflatex-make.log"
        code = _run_logged([make], log, latex)
        _copy_log(latex / "refman.log", logs / "pdflatex-make-refman.log")
        if code != 0:
            _tail(log)
            raise BuildError("make failed with exit {}; see {}".format(code, log))
        if not (latex / "refman.pdf").is_file():
            raise BuildError("make completed without producing refman.pdf")
        return
    _manual_latex_legacy(latex, logs, pdflatex, makeindex)


def _run_doxygen(doxygen: str, config: Path, logs: Path, repo_root: Path) -> None:
    log = logs / "doxygen.log"
    code = _run_logged([doxygen, str(config)], log, repo_root)
    if code != 0:
        _tail(log)
        raise BuildError("doxygen failed with exit {}; see {}".format(code, log))


def _publish_pdf(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + ".new-{}".format(os.getpid()))
    shutil.copy2(source, temporary)
    os.replace(str(temporary), str(destination))


def _publish_tree(source: Path, destination: Path) -> None:
    if not source.is_dir():
        raise BuildError("cannot publish missing directory {}".format(source))
    destination.parent.mkdir(parents=True, exist_ok=True)
    suffix = "{}-{}".format(os.getpid(), time.time_ns())
    incoming = destination.with_name(destination.name + ".new-" + suffix)
    previous = destination.with_name(destination.name + ".old-" + suffix)
    shutil.copytree(source, incoming)
    had_previous = destination.exists()
    try:
        if had_previous:
            os.replace(str(destination), str(previous))
        os.replace(str(incoming), str(destination))
    except BaseException:
        if had_previous and previous.exists() and not destination.exists():
            os.replace(str(previous), str(destination))
        if incoming.exists():
            shutil.rmtree(incoming, ignore_errors=True)
        raise
    if had_previous and previous.exists():
        shutil.rmtree(previous)


def _new_run_dir(repo_root: Path, latex_engine: str, pdf_only: bool, run_id: Optional[str]) -> Path:
    base = repo_root / "tmp" / "docs-build" / "runs"
    if run_id is None:
        run_id = "{}-{}-{}-{}".format(
            datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ"),
            os.getpid(),
            latex_engine,
            "pdf" if pdf_only else "full",
        )
    if not re.fullmatch(r"[A-Za-z0-9._-]+", run_id):
        raise BuildError("run-id may contain only letters, digits, dot, underscore and hyphen")
    return base / run_id


def _print_dry_run(
    repo_root: Path,
    latex_engine: str,
    pdf_only: bool,
    doxygen: Optional[str],
    engine_tool: Optional[str],
    makeindex: Optional[str],
    make: Optional[str],
) -> None:
    run_dir = repo_root / "tmp" / "docs-build" / "runs" / "<run-id>"
    print("dry run: no files will be written, cleaned, or installed")
    print("repository root: {}".format(repo_root.resolve()))
    print("latex engine: {}".format(latex_engine))
    print("mode: {}".format("pdf-only" if pdf_only else "full (HTML + PDF)"))
    print("doxygen: {}".format(doxygen or "MISSING"))
    print("{}: {}".format(latex_engine, engine_tool or "MISSING"))
    print("makeindex: {}".format(makeindex or "MISSING"))
    if latex_engine == "pdflatex":
        print("pdflatex launcher: {}".format(make or "manual Python fallback"))
    print("effective Doxygen overrides:")
    print("  @INCLUDE = {}".format(_doxy_path(repo_root / "Doxyfile")))
    print("  OUTPUT_DIRECTORY = {}".format(_doxy_path(run_dir / "work-1")))
    print("  GENERATE_HTML = {}".format("NO" if pdf_only else "YES"))
    print("  GENERATE_LATEX = YES")
    print("  LATEX_OUTPUT = latex")
    print("  LATEX_CMD_NAME = {}".format(latex_engine))
    print("  WARN_LOGFILE = {}".format(_doxy_path(run_dir / "logs" / "doxygen-warnings.log")))
    print("compile order:")
    print("  1. doxygen <generated config> (cwd {})".format(repo_root.resolve()))
    if latex_engine == "xelatex":
        print("theme: docs/latex_theme (late-preamble injection, assets copied after Doxygen)")
        print("  2. xelatex -interaction=nonstopmode -halt-on-error -file-line-error refman.tex")
        print("  3. makeindex refman.idx only when index entries exist and their content changed")
        print("  4. repeat steps 2-3 until at least two stable rounds, index read, and no rerun request (maximum 8 rounds)")
        print("  5. on a matching generated-image read error only, regenerate once and repeat from step 2")
    elif make:
        print("  2. make (generated Makefile in the isolated LaTeX directory)")
    else:
        print("  2. pdflatex manual draft/makeindex/final loop (historical fallback)")
    if pdf_only:
        print("publish: {} only; HTML is neither cleaned nor checked".format(repo_root / "docs" / "latex" / "refman.pdf"))
    else:
        print("publish: {} and {}".format(repo_root / "docs" / "html", repo_root / "docs" / "latex"))


def build(
    dry_run: bool = False,
    pdf_only: bool = False,
    latex_engine: str = DEFAULT_LATEX_ENGINE,
    *,
    repo_root: Path = REPO_ROOT,
    run_id: Optional[str] = None,
) -> None:
    repo_root = repo_root.resolve()
    if latex_engine not in ENGINES:
        raise BuildError("unsupported latex engine: {}".format(latex_engine))
    doxygen = find_doxygen()
    engine_tool = _tex_tool(latex_engine)
    makeindex = _tex_tool("makeindex")
    make = shutil.which("make") or shutil.which("gmake")
    if dry_run:
        _print_dry_run(repo_root, latex_engine, pdf_only, doxygen, engine_tool, makeindex, make)
        return
    doxygen = require_executable("doxygen", doxygen)
    engine_tool = require_executable(latex_engine, engine_tool, what="LaTeX engine")
    makeindex = require_executable("makeindex", makeindex, what="index")

    run_dir = _new_run_dir(repo_root, latex_engine, pdf_only, run_id)
    if run_dir.exists():
        raise BuildError("refusing to reuse existing build directory {}".format(run_dir))
    logs = run_dir / "logs"
    logs.mkdir(parents=True, exist_ok=False)
    started = time.time()
    started_utc = datetime.now(timezone.utc).isoformat()
    print("documentation build: engine={} mode={}".format(latex_engine, "pdf-only" if pdf_only else "full"))
    print("private output: {}".format(run_dir))
    rounds: List[Dict[str, object]] = []
    work: Optional[Path] = None
    succeeded = False
    for attempt in (1, 2):
        work = run_dir / "work-{0}".format(attempt)
        config = logs / "Doxyfile-{0}".format(attempt)
        warnings = logs / "doxygen-warnings-{0}.log".format(attempt)
        _write_doxygen_config(config, repo_root, work, latex_engine, pdf_only, warnings)
        _run_doxygen(doxygen, config, logs / "doxygen-attempt-{0}.log".format(attempt), repo_root)
        latex = work / "latex"
        if not (latex / "refman.tex").is_file():
            raise BuildError("Doxygen did not generate {}".format(latex / "refman.tex"))
        if not pdf_only and not (work / "html" / "index.html").is_file():
            raise BuildError("Doxygen did not generate {}".format(work / "html" / "index.html"))
        try:
            if latex_engine == "xelatex":
                theme_dir = repo_root / "docs" / "latex_theme"
                try:
                    version = apply_theme(latex, theme_dir, repo_root)
                    roles = inject_chapter_roles(latex / "refman.tex")
                    aliases = install_doxygen_aliases(latex)
                    structure_stats = transform_generated_structures(latex)
                    api_stats = transform_api_pages(latex)
                except ThemeError as error:
                    raise BuildError("LaTeX theme injection failed: {}".format(error))
                (logs / "theme-roles.json").write_text(json.dumps(roles, indent=2) + "\n", encoding="utf-8")
                (logs / "doxygen-link-aliases.json").write_text(json.dumps(aliases, indent=2) + "\n", encoding="utf-8")
                (logs / "structure-transform.json").write_text(json.dumps(structure_stats, indent=2) + "\n", encoding="utf-8")
                (logs / "api-transform.json").write_text(json.dumps(api_stats, indent=2) + "\n", encoding="utf-8")
                print("applied deren LaTeX theme for version {} (attempt {})".format(version, attempt))
                rounds = _xelatex_loop(latex, logs, repo_root, engine_tool, makeindex, theme_dir)
            else:
                _compile_pdflatex_legacy(latex, logs, engine_tool, makeindex)
            succeeded = True
            break
        except ImageFlake as error:
            if attempt == 1:
                print(
                    "{}; regenerating Doxygen output and retrying ONCE".format(error),
                    file=sys.stderr,
                )
                continue
            raise BuildError("generated-image read failure persisted after one retry; see {}".format(logs))
    if not succeeded or work is None:
        raise BuildError("build did not produce a publishable result")
    final_pdf = work / "latex" / "refman.pdf"
    if not final_pdf.is_file():
        raise BuildError("build completed without {}".format(final_pdf))
    docs = repo_root / "docs"
    if pdf_only:
        _publish_pdf(final_pdf, docs / "latex" / "refman.pdf")
    else:
        _publish_tree(work / "html", docs / "html")
        _publish_tree(work / "latex", docs / "latex")
    elapsed = round(time.time() - started, 2)
    summary = {
        "started_utc": started_utc,
        "seconds": elapsed,
        "engine": latex_engine,
        "pdf_only": pdf_only,
        "rounds": rounds,
        "published_pdf": str((docs / "latex" / "refman.pdf").resolve()),
        "private_work": str(work.resolve()),
    }
    (logs / "build-summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("")
    print("documentation built in {}s:".format(elapsed))
    print("  pdf:  docs/latex/refman.pdf")
    if not pdf_only:
        print("  html: docs/html/index.html")


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Build Doxygen HTML and the LaTeX reference manual.")
    parser.add_argument("--dry-run", action="store_true", help="print effective configuration without writing files")
    parser.add_argument("--pdf-only", action="store_true", help="build the PDF in isolation and leave HTML untouched")
    parser.add_argument(
        "--latex-engine",
        choices=ENGINES,
        default=DEFAULT_LATEX_ENGINE,
        help="LaTeX engine (default: {})".format(DEFAULT_LATEX_ENGINE),
    )
    args = parser.parse_args(argv)
    try:
        build(args.dry_run, args.pdf_only, args.latex_engine)
    except BuildError as error:
        print("build_docs: error: {}".format(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
