"""Isolated tests for the Doxygen/LaTeX documentation driver (no real TeX)."""
from __future__ import annotations

import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts" / "build_helpers"))
import build_docs as docs  # noqa: E402
import latex_theme as theme  # noqa: E402


def option(config: str, name: str) -> str:
    for line in config.splitlines():
        key, separator, value = line.partition("=")
        if separator and key.strip() == name:
            return value.strip().strip('"')
    return ""


class FakeRunner:
    """A tiny command double that only writes inside the requested isolated tree."""

    def __init__(self, *, make=None, flake_attempt1=False, persistent_flake=False, fail_mode=None):
        self.make = make
        self.flake_attempt1 = flake_attempt1
        self.persistent_flake = persistent_flake
        self.fail_mode = fail_mode
        self.commands = []
        self.doxygen_outputs = []
        self.xelatex_outputs = []
        self.theme_calls = 0
        self._counts = {}

    def _log(self, path, text):
        if path:
            Path(path).parent.mkdir(parents=True, exist_ok=True)
            Path(path).write_text(text, encoding="utf-8")

    def __call__(self, command, *, cwd=None, env=None, dry_run=False, check=True, log_path=None):
        name = Path(command[0]).name.lower().removesuffix(".exe")
        self.commands.append(name)
        if name == "fake-doxygen":
            config = Path(command[1]).read_text(encoding="utf-8")
            output = Path(option(config, "OUTPUT_DIRECTORY"))
            self.doxygen_outputs.append(output)
            latex = output / "latex"
            html = output / "html"
            latex.mkdir(parents=True, exist_ok=True)
            (latex / "refman.tex").write_text("\\begin{document}\n\\end{document}\n", encoding="utf-8")
            if option(config, "GENERATE_HTML").upper() == "YES":
                html.mkdir(parents=True, exist_ok=True)
                (html / "index.html").write_text("<html>generated</html>\n", encoding="utf-8")
            self._log(log_path, "doxygen fake complete\n")
            return 0
        if name == "fake-xelatex":
            folder = Path(cwd)
            key = str(folder)
            self._counts[key] = self._counts.get(key, 0) + 1
            count = self._counts[key]
            self.xelatex_outputs.append(folder)
            attempt_one = "work-1" in folder.parts
            if self.persistent_flake or (self.flake_attempt1 and attempt_one):
                text = "!pdfTeX error: xelatex.EXE (file ./graph.pdf): xpdf: reading PDF image failed\n"
                (folder / "refman.log").write_text(text, encoding="utf-8")
                self._log(log_path, text)
                return 1
            if self.fail_mode == "missing-character":
                text = "Missing character: There is no A in font Baskerville\n"
                (folder / "refman.log").write_text(text, encoding="utf-8")
                self._log(log_path, text)
                return 1
            if self.fail_mode == "fatal":
                text = "! Undefined control sequence.\n"
                (folder / "refman.log").write_text(text, encoding="utf-8")
                self._log(log_path, text)
                return 1
            first = count == 1
            aux = "aux-first" if first else "aux-stable"
            (folder / "refman.aux").write_text(aux + "\n", encoding="utf-8")
            (folder / "refman.toc").write_text("toc-stable\n", encoding="utf-8")
            (folder / "refman.out").write_text("out-stable\n", encoding="utf-8")
            (folder / "refman.idx").write_text("\\indexentry{alpha@\\textrm{alpha}}{1}\n", encoding="utf-8")
            log = "Rerun to get cross-references right.\n" if first else "Package hyperref: (./refman.ind)\n"
            (folder / "refman.log").write_text(log, encoding="utf-8")
            (folder / "refman.pdf").write_bytes(b"fake-xelatex-pdf\n")
            self._log(log_path, log)
            return 0
        if name == "fake-makeindex":
            folder = Path(cwd)
            (folder / "refman.ind").write_text("\\begin{theindex}\n\\item alpha, 1\n\\end{theindex}\n", encoding="utf-8")
            self._log(log_path, "makeindex fake complete\n")
            return 0
        if name == "fake-pdflatex":
            folder = Path(cwd)
            self._counts[str(folder)] = self._counts.get(str(folder), 0) + 1
            (folder / "refman.aux").write_text("aux\n", encoding="utf-8")
            (folder / "refman.idx").write_text("\\indexentry{alpha@\\textrm{alpha}}{1}\n", encoding="utf-8")
            (folder / "refman.log").write_text("pdflatex fake complete\n", encoding="utf-8")
            if "-draftmode" not in command:
                (folder / "refman.pdf").write_bytes(b"fake-pdflatex-pdf\n")
            self._log(log_path, "pdflatex fake complete\n")
            return 0
        if name in ("fake-make", "make", "gmake"):
            folder = Path(cwd)
            (folder / "refman.pdf").write_bytes(b"fake-make-pdflatex-pdf\n")
            (folder / "refman.log").write_text("make fake complete\n", encoding="utf-8")
            self._log(log_path, "make fake complete\n")
            return 0
        self._log(log_path, "unexpected command: {}\n".format(command))
        return 127


class BuildDocsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="docs test ")
        self.repo = Path(self.temporary.name) / "repo with spaces"
        self.repo.mkdir()
        (self.repo / "Doxyfile").write_text("# test input\nPROJECT_NAME = test\n", encoding="utf-8")
        (self.repo / "docs" / "html").mkdir(parents=True)
        (self.repo / "docs" / "latex").mkdir(parents=True)

    def tearDown(self):
        self.temporary.cleanup()

    def patch_tools(self, runner, *, make=None, xelatex=True):
        def which(name):
            if name in ("make", "gmake"):
                return make
            return None

        stack = contextlib.ExitStack()
        stack.enter_context(mock.patch.object(docs.shutil, "which", side_effect=which))
        stack.enter_context(mock.patch.object(docs, "find_doxygen", return_value="fake-doxygen"))
        stack.enter_context(mock.patch.object(
            docs, "_tex_tool", side_effect=lambda name: {
                "xelatex": "fake-xelatex" if xelatex else None,
                "pdflatex": "fake-pdflatex",
                "makeindex": "fake-makeindex",
            }[name],
        ))
        def fake_apply(latex, theme_dir, repo_root):
            runner.theme_calls += 1
            return "0.7.0"

        stack.enter_context(mock.patch.object(docs, "apply_theme", side_effect=fake_apply))
        stack.enter_context(mock.patch.object(docs, "run_command", side_effect=runner))
        return stack

    def test_cli_forwards_all_three_modes(self):
        with mock.patch.object(docs, "build") as build:
            self.assertEqual(docs.main(["--dry-run", "--pdf-only", "--latex-engine", "xelatex"]), 0)
            build.assert_called_once_with(True, True, "xelatex")

    def test_dry_run_does_not_write_or_clean(self):
        (self.repo / "docs" / "html" / "index.html").write_text("old html", encoding="utf-8")
        before = sorted(str(path.relative_to(self.repo)) for path in self.repo.rglob("*"))
        runner = FakeRunner()
        with self.patch_tools(runner):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                docs.build(dry_run=True, pdf_only=True, latex_engine="xelatex", repo_root=self.repo)
        after = sorted(str(path.relative_to(self.repo)) for path in self.repo.rglob("*"))
        self.assertEqual(before, after)
        self.assertIn("compile order", output.getvalue())
        self.assertIn("makeindex refman.idx", output.getvalue())
        self.assertIn("OUTPUT_DIRECTORY", output.getvalue())

    def test_config_quotes_paths_with_spaces_and_keeps_format_yes(self):
        config = self.repo / "tmp" / "docs-build" / "Doxyfile"
        docs._write_doxygen_config(
            config, self.repo, self.repo / "tmp" / "out with spaces", "xelatex", True,
            self.repo / "tmp" / "warnings.log",
        )
        text = config.read_text(encoding="utf-8")
        self.assertIn('@INCLUDE = "{}"'.format((self.repo / "Doxyfile").as_posix()), text)
        self.assertIn('OUTPUT_DIRECTORY = "{}"'.format((self.repo / "tmp" / "out with spaces").as_posix()), text)
        self.assertIn("GENERATE_HTML = NO", text)
        self.assertIn("LATEX_CMD_NAME = xelatex", text)

    def test_missing_engine_reports_package_and_does_not_write(self):
        runner = FakeRunner()
        before = sorted(str(path.relative_to(self.repo)) for path in self.repo.rglob("*"))
        with self.patch_tools(runner, xelatex=False):
            with self.assertRaises(docs.BuildError) as caught:
                docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="missing-engine")
        message = str(caught.exception)
        self.assertIn("xelatex", message)
        self.assertIn("MiKTeX/TeX Live", message)
        self.assertIn("PATH", message)
        self.assertEqual(runner.commands, [])
        after = sorted(str(path.relative_to(self.repo)) for path in self.repo.rglob("*"))
        self.assertEqual(before, after)

    def test_xelatex_loop_updates_index_once_and_converges(self):
        (self.repo / "latex").mkdir()
        runner = FakeRunner()
        with mock.patch.object(docs, "run_command", side_effect=runner):
            rounds = docs._xelatex_loop(
                self.repo / "latex", self.repo / "logs", self.repo, "fake-xelatex", "fake-makeindex", None
            )
        self.assertEqual(len(rounds), 3)
        self.assertEqual(runner.commands, ["fake-xelatex", "fake-makeindex", "fake-xelatex", "fake-xelatex"])
        self.assertTrue(rounds[-1]["stable_pair"])
        self.assertTrue(rounds[-1]["index_read"])
        self.assertFalse(rounds[-1]["rerun_requested"])

    def test_xelatex_loop_fails_at_eight_changing_rounds(self):
        (self.repo / "latex").mkdir()
        original = FakeRunner.__call__

        def changing(runner, command, **kwargs):
            code = original(runner, command, **kwargs)
            if Path(command[0]).name == "fake-xelatex":
                folder = Path(kwargs["cwd"])
                count = runner._counts.get(str(folder), 0)
                # Change a tracked navigation file on every pass while never asking to rerun.
                (folder / "refman.out").write_text("changing-{}\n".format(count), encoding="utf-8")
            return code

        runner = FakeRunner()
        with mock.patch.object(docs, "run_command", side_effect=lambda *a, **k: changing(runner, *a, **k)):
            with self.assertRaises(docs.BuildError) as caught:
                docs._xelatex_loop(
                    self.repo / "latex", self.repo / "logs", self.repo, "fake-xelatex", "fake-makeindex", None
                )
        self.assertIn("did not converge within 8 rounds", str(caught.exception))
        self.assertEqual(runner.commands.count("fake-xelatex"), 8)

    def test_pdf_only_leaves_html_content_and_mtime_unchanged(self):
        html = self.repo / "docs" / "html" / "index.html"
        html.write_text("existing html", encoding="utf-8")
        os.utime(html, (1700000000, 1700000000))
        before = (html.read_bytes(), html.stat().st_mtime_ns)
        runner = FakeRunner()
        with self.patch_tools(runner):
            docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="pdf-only")
        self.assertEqual(before, (html.read_bytes(), html.stat().st_mtime_ns))
        self.assertTrue((self.repo / "docs" / "latex" / "refman.pdf").is_file())
        self.assertFalse((runner.doxygen_outputs[0] / "html").exists())
        self.assertNotIn("make", runner.commands)

    def test_xelatex_never_uses_make_even_when_make_exists(self):
        runner = FakeRunner(make="fake-make")
        with self.patch_tools(runner, make="fake-make"):
            docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="make-present")
        self.assertIn("fake-xelatex", runner.commands)
        self.assertNotIn("fake-make", runner.commands)

    def test_pdflatex_keeps_make_when_available(self):
        runner = FakeRunner(make="fake-make")
        with self.patch_tools(runner, make="fake-make"):
            docs.build(pdf_only=True, latex_engine="pdflatex", repo_root=self.repo, run_id="legacy-make")
        self.assertEqual(runner.commands, ["fake-doxygen", "fake-make"])
        self.assertEqual((self.repo / "docs" / "latex" / "refman.pdf").read_bytes(), b"fake-make-pdflatex-pdf\n")

    def test_pdflatex_manual_fallback_without_make(self):
        runner = FakeRunner()
        with self.patch_tools(runner, make=None):
            docs.build(pdf_only=True, latex_engine="pdflatex", repo_root=self.repo, run_id="legacy-manual")
        self.assertIn("fake-pdflatex", runner.commands)
        self.assertIn("fake-makeindex", runner.commands)
        self.assertEqual((self.repo / "docs" / "latex" / "refman.pdf").read_bytes(), b"fake-pdflatex-pdf\n")

    def test_engines_use_separate_private_trees(self):
        runner = FakeRunner()
        with self.patch_tools(runner):
            docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="engine-xe")
            docs.build(pdf_only=True, latex_engine="pdflatex", repo_root=self.repo, run_id="engine-pdf")
        xe = self.repo / "tmp" / "docs-build" / "runs" / "engine-xe" / "work-1" / "latex"
        pdf = self.repo / "tmp" / "docs-build" / "runs" / "engine-pdf" / "work-1" / "latex"
        self.assertNotEqual(xe, pdf)
        self.assertTrue((xe / "refman.pdf").is_file())
        self.assertTrue((pdf / "refman.pdf").is_file())

    def test_failure_preserves_last_successful_pdf_and_logs(self):
        old = self.repo / "docs" / "latex" / "refman.pdf"
        old.write_bytes(b"last-good-pdf\n")
        runner = FakeRunner(fail_mode="fatal")
        with self.patch_tools(runner):
            with self.assertRaises(docs.BuildError):
                docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="failed-round")
        self.assertEqual(old.read_bytes(), b"last-good-pdf\n")
        logs = self.repo / "tmp" / "docs-build" / "runs" / "failed-round" / "logs"
        self.assertTrue((logs / "xelatex-round-01.log").is_file())
        self.assertIn("Undefined control sequence", (logs / "xelatex-round-01-refman.log").read_text(encoding="utf-8"))

    def test_missing_character_is_not_retried(self):
        runner = FakeRunner(fail_mode="missing-character")
        with self.patch_tools(runner):
            with self.assertRaises(docs.BuildError):
                docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="missing-glyph")
        self.assertEqual(runner.doxygen_outputs.__len__(), 1)
        self.assertEqual(runner.commands.count("fake-xelatex"), 1)

    def test_known_image_flake_regenerates_and_retries_exactly_once(self):
        runner = FakeRunner(flake_attempt1=True)
        with self.patch_tools(runner):
            docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="flake-once")
        self.assertEqual(runner.commands.count("fake-doxygen"), 2)
        self.assertEqual(runner.commands.count("fake-xelatex"), 4)
        self.assertEqual(runner.theme_calls, 2)
        self.assertEqual((self.repo / "docs" / "latex" / "refman.pdf").read_bytes(), b"fake-xelatex-pdf\n")
        work = self.repo / "tmp" / "docs-build" / "runs" / "flake-once"
        self.assertTrue((work / "work-1" / "latex" / "refman.log").is_file())
        self.assertTrue((work / "work-2" / "latex" / "refman.pdf").is_file())

    def test_persistent_image_flake_fails_after_the_single_retry(self):
        runner = FakeRunner(persistent_flake=True)
        with self.patch_tools(runner):
            with self.assertRaises(docs.BuildError) as caught:
                docs.build(pdf_only=True, latex_engine="xelatex", repo_root=self.repo, run_id="flake-twice")
        self.assertIn("one retry", str(caught.exception))
        self.assertEqual(runner.commands.count("fake-doxygen"), 2)
        self.assertEqual(runner.commands.count("fake-xelatex"), 2)

    def test_full_build_publishes_both_html_and_latex_tree(self):
        runner = FakeRunner()
        with self.patch_tools(runner):
            docs.build(pdf_only=False, latex_engine="xelatex", repo_root=self.repo, run_id="full-output")
        self.assertTrue((self.repo / "docs" / "html" / "index.html").is_file())
        self.assertTrue((self.repo / "docs" / "latex" / "refman.tex").is_file())
        self.assertTrue((self.repo / "docs" / "latex" / "refman.pdf").is_file())


class ThemeInjectionTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="theme test ")
        self.root = Path(self.temporary.name)
        self.tex = self.root / "refman.tex"
        self.tex.write_text(
            "% Generated by Doxygen 1.18.0\n"
            "\\renewcommand{\\numberline}[1]{#1~}\n"
            "% End of preamble\n"
            "\\begin{document}\n"
            "\\pagenumbering{alph}\n"
            "\\begin{titlepage}\nGenerated by Doxygen 1.18.0\n\\end{titlepage}\n"
            "\\pagenumbering{roman}\n\\end{document}\n",
            encoding="utf-8",
        )

    def tearDown(self):
        self.temporary.cleanup()

    def test_injection_is_idempotent_and_removes_generated_titlepage(self):
        self.assertTrue(theme.inject_theme(self.tex, "0.7.0"))
        first = self.tex.read_text(encoding="utf-8")
        self.assertEqual(first.count("\\usepackage{deren_theme}"), 1)
        self.assertNotIn("\\begin{titlepage}", first)
        self.assertIn("\\derencoverpage", first)
        self.assertIn("\\newcommand{\\derenversion}{0.7.0}", first)
        self.assertLess(first.index("deren_theme"), first.index("\\begin{document}"))
        self.assertFalse(theme.inject_theme(self.tex, "0.7.0"))
        self.assertEqual(first, self.tex.read_text(encoding="utf-8"))

    def test_drift_and_wrong_version_leave_file_untouched(self):
        original = self.tex.read_text(encoding="utf-8")
        self.tex.write_text(original.replace("\\renewcommand{\\numberline}[1]{#1~}", "% drift"), encoding="utf-8")
        drifted = self.tex.read_text(encoding="utf-8")
        with self.assertRaises(theme.ThemeError):
            theme.inject_theme(self.tex, "0.7.0")
        self.assertEqual(drifted, self.tex.read_text(encoding="utf-8"))
        self.tex.write_text(original, encoding="utf-8")
        self.assertTrue(theme.inject_theme(self.tex, "0.7.0"))
        with self.assertRaises(theme.ThemeError):
            theme.inject_theme(self.tex, "9.9.9")

    def test_unknown_doxygen_fingerprint_is_rejected(self):
        original = self.tex.read_text(encoding="utf-8").replace("1.18.0", "9.9.9")
        self.tex.write_text(original, encoding="utf-8")
        with self.assertRaises(theme.ThemeError):
            theme.inject_theme(self.tex, "0.7.0")

    def test_project_version_comes_from_cmake(self):
        self.assertEqual(theme.project_version(ROOT), "0.7.0")

    def test_assets_are_copied_from_controlled_directory(self):
        theme_dir = self.root / "theme"
        assets = theme_dir / "assets"
        assets.mkdir(parents=True)
        for name in theme.REQUIRED_ASSETS:
            (assets / name).write_bytes(name.encode("utf-8"))
        latex = self.root / "latex"
        latex.mkdir()
        theme.prepare_theme_assets(latex, theme_dir)
        for name in theme.REQUIRED_ASSETS:
            self.assertEqual((assets / name).read_bytes(), (latex / name).read_bytes())

    def test_missing_asset_is_an_error(self):
        theme_dir = self.root / "theme"
        (theme_dir / "assets").mkdir(parents=True)
        (theme_dir / "assets" / theme.REQUIRED_ASSETS[0]).write_bytes(b"x")
        with self.assertRaises(theme.ThemeError):
            theme.prepare_theme_assets(self.root / "latex", theme_dir)

    def test_index_normalization_only_repairs_literal_tt_wrappers(self):
        index = self.root / "refman.ind"
        index.write_text(
            "\\begin{theindex}\n"
            "\\item {$<$tt$>$operator$<$T$>$ $<$/tt$>$: note}, \\hyperpage{4}\n"
            "\\item operator$<$T$>, \\hyperpage{5}\n"
            "\\end{theindex}\n",
            encoding="utf-8",
        )
        self.assertEqual(theme.normalize_index(index), 1)
        result = index.read_text(encoding="utf-8")
        self.assertIn("{\\ttfamily operator$<$T$>$ }: note", result)
        self.assertIn("\\item operator$<$T$>, \\hyperpage{5}", result)
        self.assertEqual(theme.normalize_index(index), 0)


if __name__ == "__main__":
    unittest.main()
