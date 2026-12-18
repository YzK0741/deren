#!/usr/bin/env python3
"""Create a deterministic structural manifest for generated LaTeX and its PDF.

This is a verification helper, not a build step.  It reads a generated LaTeX
tree (and optionally the compiled PDF) without modifying either.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections import Counter
from pathlib import Path
from typing import Dict, Iterator, List, Optional, Tuple


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def brace_arg(text: str, start: int) -> Tuple[str, int]:
    """Return a balanced brace argument starting at or after ``start``."""
    i = start
    while i < len(text) and text[i] != "{":
        if text[i] in "\r\n%":
            return "", start
        i += 1
    if i >= len(text):
        return "", start
    depth = 0
    begin = i + 1
    i += 1
    while i < len(text):
        char = text[i]
        if char == "\\":
            i += 2
            continue
        if char == "{":
            depth += 1
        elif char == "}":
            if depth == 0:
                return text[begin:i], i + 1
            depth -= 1
        i += 1
    return "", start


def command_args(text: str, command: str, count: int = 1) -> Iterator[List[str]]:
    pattern = re.compile(re.escape("\\" + command) + r"(?![A-Za-z@])")
    for match in pattern.finditer(text):
        pos = match.end()
        args = []
        for index in range(count):
            while pos < len(text) and text[pos] in " \t\r\n":
                pos += 1
            if index == 0 and pos < len(text) and text[pos] == "[":
                close = text.find("]", pos)
                if close < 0:
                    break
                pos = close + 1
            value, end = brace_arg(text, pos)
            if end == pos:
                break
            args.append(value)
            pos = end
        if len(args) == count:
            yield args


def normalize_tex(value: str) -> str:
    """Turn generated title text into a stable human-readable comparison key."""
    text = value
    for _ in range(4):
        new = re.sub(r"\\texorpdfstring\{([^{}]*)\}\{([^{}]*)\}", r"\2", text)
        if new == text:
            break
        text = new

    def keep_last(text_value: str, commands: Tuple[str, ...]) -> str:
        pattern = r"\\(" + "|".join(commands) + r")\{([^{}]*)\}\{([^{}]*)\}"
        return re.sub(pattern, lambda m: m.group(3), text_value)

    for _ in range(4):
        new = keep_last(text, ("doxylink", "doxysectlink", "hyperlink", "ref", "pageref"))
        if new == text:
            break
        text = new
    text = re.sub(r"\\[A-Za-z@]+\*?", "", text)
    text = text.replace("~", " ")
    for old, new in (("\\_", "_"), ("\\&", "&"), ("\\#", "#"), ("\\%", "%"),
                     ("\\$", "$"), ("\\{", "{"), ("\\}", "}"), ("\\+", ""),
                     ("\\-", "-"), ("\\/", "/"), ("\\,", ","), ("\\ ", " ")):
        text = text.replace(old, new)
    text = text.replace("{", "").replace("}", "")
    return re.sub(r"\s+", " ", text).strip()


def ordered_inputs(rules: List[Tuple[Path, str]]) -> Iterator[Tuple[Path, str]]:
    """Walk inputs in the order they appear in refman.tex."""
    for tex_dir, text in rules:
        for line in text.splitlines():
            match = re.match(r"\s*\\input\{([^}]+)\}", line)
            if not match:
                continue
            name = match.group(1)
            child = tex_dir / name
            if not child.suffix:
                child = child.with_suffix(".tex")
            if child.exists():
                yield child, child.read_text(encoding="utf-8", errors="replace")


def idx_keys(path: Optional[Path]) -> Counter:
    keys: Counter = Counter()
    if not path or not path.exists():
        return keys
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if not line.startswith("\\indexentry"):
            continue
        value, end = brace_arg(line, len("\\indexentry"))
        if end > 0:
            keys[value] += 1
    return keys


def _semantic_tex(text: str) -> str:
    """Read the same logical headings and signatures in both TeX layouts.

    Keep the original optional title (including TeX escapes). Reassemble the
    three displayed fields so an edited argument remains visible to the audit.
    """
    out = []
    pos = 0
    for match in re.finditer(r"\\(doxysubsection(?=\[\{)|derenapisummary(?:long|row))\b", text):
        start = match.end()
        if match[1] == "doxysubsection":
            title, end = brace_arg(text, start + 1)
            if not text.startswith(r"]{\derentypeheading", end):
                continue
            _, stop = brace_arg(text, end + 1)
            replacement = r"\doxysubsection{" + title + "}"
        else:
            typ, end = brace_arg(text, start)
            name, end = brace_arg(text, end)
            args, stop = brace_arg(text, end)
            replacement = " ".join(part for part in (typ, r"{\bfseries " + name + "}", args) if part)
        if stop <= start:
            raise ValueError("Malformed API layout at offset {}".format(start))
        out.extend((text[pos:match.start()], replacement))
        pos = stop
    out.append(text[pos:])
    return "".join(out)


def collect_tex(tex_dir: Path) -> Dict[str, object]:
    tex_files = sorted(tex_dir.glob("*.tex"))
    texts: Dict[str, str] = {}
    labels: Counter = Counter()
    hypertargets: Counter = Counter()
    links: Counter = Counter()
    image_refs: Counter = Counter()
    headings: List[Dict[str, str]] = []
    signatures: Dict[str, str] = {}
    anchors = Counter()
    for path in tex_files:
        text = path.read_text(encoding="utf-8", errors="replace")
        text = _semantic_tex(text)
        texts[path.stem] = text
        labels.update(args[0] for args in command_args(text, "label"))
        hypertargets.update(args[0] for args in command_args(text, "hypertarget"))
        hypertargets.update(args[0] for args in command_args(text, "Hypertarget"))
        for command in ("hyperlink", "doxylink", "doxysectlink", "href"):
            links.update(args[0] for args in command_args(text, command))
        image_refs.update(args[0] for args in command_args(text, "includegraphics"))
        for match in re.finditer(r"\\doxy(section|subsection|subsubsection|subsubsubsection|paragraph)(\*?)\{", text):
            title, _ = brace_arg(text, match.end() - 1)
            headings.append({
                "file": path.name,
                "level": match.group(1) + match.group(2),
                "raw": title,
                "text": normalize_tex(title),
            })
        anchor_pattern = re.compile(r"\\Hypertarget\{([^}]+)\}\s*\\label\{([^}]+)\}")
        for match in anchor_pattern.finditer(text):
            anchors[match.group(1)] += 1
            line_end = text.find("\n", match.end())
            segment = text[match.end(): line_end if line_end >= 0 else len(text)]
            signature = normalize_tex(segment)
            signature_source = segment
            if not signature:
                rest = text[line_end + 1:] if line_end >= 0 else ""
                next_line = rest.split("\n", 1)[0]
                stripped = next_line.lstrip()
                declaration_heading = stripped.startswith((
                    "\\subsubsection*{template",
                    "\\subsubsection*{class",
                    "\\subsubsection*{struct",
                    "\\subsubsection*{union",
                ))
                if declaration_heading:
                    signature = normalize_tex(next_line)
                    signature_source = next_line
                elif not stripped.startswith("\\"):
                    signature = normalize_tex(next_line)
                    signature_source = next_line
            if re.search(r"(?<!\\)&", signature_source):
                # A description-table field name is not a declaration even when
                # Doxygen happens to emit a Hypertarget/label pair for it.
                signature = ""
            if signature:
                # TeX layout glue and spaces before HLSL semantics do not
                # change a declaration. Keep accessors and parameter values.
                clean = re.sub(r"\\hspace\{[\d.]+cm\}", " ", signature_source)
                signature = re.sub(r"\s+:(?!:)", ":", normalize_tex(clean))
                signatures[match.group(1) + "|" + match.group(2)] = signature
    refman = texts.get("refman", "")
    # Match only inputs outside the ToC; the first \input after \begin{document}
    # and every continuation are page files.
    begin = refman.find("\\begin{document}")
    refman_inputs = []
    if begin >= 0:
        refman_inputs = re.findall(r"\\input\{([^}]+)\}", refman[begin:])
    chapters = []
    for match in re.finditer(r"\\doxy(section|subsection)\*?\{", refman):
        title, _ = brace_arg(refman, match.end() - 1)
        chapters.append({"level": match.group(1), "raw": title, "text": normalize_tex(title)})
    for name in refman_inputs:
        text = texts.get(name)
        if text is None:
            continue
        match = re.search(r"\\doxysection\*?\{", text)
        if match:
            title, _ = brace_arg(text, match.end() - 1)
            chapters.append({"level": "section", "raw": title, "text": normalize_tex(title), "input": name})
    index_file = tex_dir / "refman.idx"
    index = idx_keys(index_file)
    top_headings = [item for item in headings if item["level"] == "section"]
    return {
        "tex_files": len(tex_files),
        "tex_sha256": {path.name: sha256(path) for path in tex_files},
        "input_order": refman_inputs,
        "chapters": chapters,
        "top_level_headings": top_headings,
        "headings": headings,
        "labels": dict(sorted(labels.items())),
        "hypertargets": dict(sorted(hypertargets.items())),
        "anchor_pairs": dict(sorted(anchors.items())),
        "signatures": dict(sorted(signatures.items())),
        "links": dict(sorted(links.items())),
        "image_refs": dict(sorted(image_refs.items())),
        "index_keys": dict(sorted(index.items())),
    }


def collect_pdf(path: Path, include_links: bool = True) -> Dict[str, object]:
    try:
        import fitz  # type: ignore
    except ImportError:
        return {"error": "PyMuPDF (fitz) is not installed"}
    doc = fitz.open(path)
    toc = doc.get_toc(simple=True)
    outline = [{"level": level, "title": title, "page": page} for level, title, page in toc]
    fonts = set()
    link_kinds: Counter = Counter()
    link_destinations: Counter = Counter()
    for page_index in range(doc.page_count):
        page = doc[page_index]
        for font in page.get_fonts(full=True):
            fonts.add((font[1], font[2], font[3], font[4]))
        if include_links:
            for link in page.get_links():
                link_kinds[str(link.get("kind", ""))] += 1
                if link.get("nameddest"):
                    link_destinations[link["nameddest"]] += 1
    names = doc.resolve_names()
    name_sha = hashlib.sha256("\n".join(sorted(names)).encode("utf-8")).hexdigest()
    broken_named_links = Counter({
        name: count for name, count in link_destinations.items()
        if not 0 <= names.get(name, {}).get("page", -1) < doc.page_count
    })
    result = {
        "page_count": doc.page_count,
        "metadata": {key: doc.metadata.get(key) for key in ("title", "author", "subject", "creator", "producer")},
        "outline": outline,
        "outline_titles": dict(sorted(Counter(item["title"] for item in outline).items())),
        "fonts": [list(item) for item in sorted(fonts)],
        "named_destination_count": len(names),
        "named_destination_sha256": name_sha,
        "broken_named_links": dict(sorted(broken_named_links.items())),
        "link_kind_counts": dict(sorted(link_kinds.items())),
        "link_named_destinations": dict(sorted(link_destinations.items())),
    }
    doc.close()
    return result


def diagnostic_lines(log: Path) -> Dict[str, List[str]]:
    if not log.exists():
        return {}
    text = log.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()
    buckets: Dict[str, List[str]] = {
        "undefined_references": [],
        "rerun_requests": [],
        "missing_characters": [],
        "overfull": [],
        "underfull": [],
        "duplicate_destinations": [],
        "other_warnings": [],
    }
    for line in lines:
        low = line.lower()
        if "undefined references" in low or re.search(r"reference .* undefined", low):
            buckets["undefined_references"].append(line)
        elif "rerun to get" in low or "may have changed" in low or "label(s) may have changed" in low:
            buckets["rerun_requests"].append(line)
        elif "missing character" in low:
            buckets["missing_characters"].append(line)
        elif line.startswith("Overfull "):
            buckets["overfull"].append(line)
        elif line.startswith("Underfull "):
            buckets["underfull"].append(line)
        elif "destination with the same identifier" in low or "duplicate identifier" in low:
            buckets["duplicate_destinations"].append(line)
        elif "warning:" in low and "rerun" not in low:
            buckets["other_warnings"].append(line)
    return buckets


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", required=True, type=Path, help="generated LaTeX directory")
    parser.add_argument("--pdf", type=Path, help="compiled PDF to inspect")
    parser.add_argument("--log", type=Path, help="final TeX log to inspect")
    parser.add_argument("--doxygen-warnings", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--skip-pdf-links", action="store_true")
    args = parser.parse_args(argv)
    work = args.work.resolve()
    manifest: Dict[str, object] = {
        "schema": 1,
        "work": str(work),
        "files": {
            "refman.tex": sha256(work / "refman.tex") if (work / "refman.tex").exists() else None,
            "refman.idx": sha256(work / "refman.idx") if (work / "refman.idx").exists() else None,
            "refman.ind": sha256(work / "refman.ind") if (work / "refman.ind").exists() else None,
        },
        "tex": collect_tex(work),
    }
    if args.pdf:
        manifest["pdf_sha256"] = sha256(args.pdf)
        manifest["pdf_bytes"] = args.pdf.stat().st_size
        manifest["pdf"] = collect_pdf(args.pdf, include_links=not args.skip_pdf_links)
    if args.log:
        manifest["diagnostics"] = diagnostic_lines(args.log)
    if args.doxygen_warnings:
        manifest["doxygen_warnings"] = args.doxygen_warnings.read_text(encoding="utf-8", errors="replace").splitlines() if args.doxygen_warnings.exists() else []
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    tex = manifest["tex"]
    pdf = manifest.get("pdf", {})
    print("manifest written:", args.output)
    print("tex files:", tex["tex_files"], "labels:", len(tex["labels"]),
          "hypertargets:", len(tex["hypertargets"]), "index keys:", len(tex["index_keys"]))
    if isinstance(pdf, dict) and "page_count" in pdf:
        print("pdf pages:", pdf["page_count"], "outline entries:", len(pdf["outline"]),
              "named destinations:", pdf["named_destination_count"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
