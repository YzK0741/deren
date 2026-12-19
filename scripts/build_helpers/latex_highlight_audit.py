#!/usr/bin/env python3
"""Audit syntax-highlighted code panels in a PDF for low contrast and TeX substitutions."""
from __future__ import annotations

import argparse
import collections
import csv
import sys
from pathlib import Path
from typing import List, Optional

import fitz


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("csv", type=Path, help="optional report path; '-' prints only the summary")
    parser.add_argument("--expect-panels", type=int, default=1, help="minimum dark panel rectangles required")
    args = parser.parse_args(argv)
    doc = fitz.open(args.pdf)
    counts = collections.Counter()
    pages = collections.defaultdict(set)
    panels = 0
    rows = []
    for page in doc:
        rects = sorted(set(
            drawing["rect"] for drawing in page.get_cdrawings()
            if drawing.get("fill")
            and tuple(round(component * 255) for component in drawing["fill"]) == (11, 38, 52)
        ))
        if not rects:
            continue
        spans = [
            span for block in page.get_text("dict", flags=fitz.TEXTFLAGS_TEXT)["blocks"]
            for line in block.get("lines", []) for span in line["spans"] if span["text"].strip()
        ]
        for rect in rects:
            panels += 1
            parts = [span for span in spans if fitz.Point(*span["origin"]) in fitz.Rect(rect)]
            bycolor = collections.Counter()
            for span in parts:
                bycolor[span["color"]] += len(span["text"].strip())
            text = "".join(span["text"] for span in parts)
            row = [
                bycolor[0], bycolor[0x087267],
                sum(text.count(char) for char in "“”‘’"),
                text.count("\u2010"),
            ]
            if any(row):
                rows.append([page.number + 1, round(rect[1], 1), *row])
            for index, value in enumerate(row):
                if value:
                    pages[index].add(page.number + 1)
                    counts[index] += 1
    if str(args.csv) != "-":
        args.csv.parent.mkdir(parents=True, exist_ok=True)
        with args.csv.open("w", encoding="utf-8-sig", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["pdf_page", "top_pt", "black_chars", "dark_teal_chars", "curly_quotes", "unicode_hyphens"])
            writer.writerows(rows)
    print("panels", panels, "bad_regions", counts, "pages", {key: len(value) for key, value in pages.items()})
    failed = False
    if panels < args.expect_panels:
        print("highlight audit: no sufficient dark code panels detected", file=sys.stderr)
        failed = True
    names = ("black characters", "dark-teal characters", "curly quotes", "U+2010 hyphens")
    for index, name in enumerate(names):
        if counts[index]:
            print("highlight audit: {} bad region(s) with {}".format(counts[index], name), file=sys.stderr)
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
