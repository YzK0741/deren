#!/usr/bin/env python3
"""Find visible word boxes outside the physical PDF page by more than two points."""
from __future__ import annotations

import argparse
import csv
import sys
from pathlib import Path
from typing import List, Optional

import fitz


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdf", type=Path)
    parser.add_argument("csv", type=Path)
    parser.add_argument("--threshold", type=float, default=2.0)
    args = parser.parse_args(argv)
    doc = fitz.open(args.pdf)
    rows = []
    horizontal_pages = vertical_pages = total_horizontal = total_vertical = 0
    for page in doc:
        width, height = page.rect.width, page.rect.height
        horizontal, vertical = [], []
        for word in page.get_text("words", clip=fitz.INFINITE_RECT()):
            x0, y0, x1, y1, text = word[:5]
            h_excess = max(-2.0 - x0, x1 - width - args.threshold)
            v_excess = max(-2.0 - y0, y1 - height - args.threshold)
            if h_excess > 0:
                horizontal.append((h_excess, text))
            if v_excess > 0:
                vertical.append((v_excess, text))
        if horizontal:
            horizontal_pages += 1
            total_horizontal += len(horizontal)
        if vertical:
            vertical_pages += 1
            total_vertical += len(vertical)
        if horizontal or vertical:
            sample = max(horizontal + vertical, key=lambda item: item[0])
            rows.append([
                page.number + 1, len(horizontal), len(vertical), round(sample[0], 1), sample[1],
            ])
    args.csv.parent.mkdir(parents=True, exist_ok=True)
    with args.csv.open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["page", "horizontal", "vertical", "max_pt", "sample"])
        writer.writerows(rows)
    print("pages", len(rows), "horizontal_pages", horizontal_pages, "vertical_pages", vertical_pages,
          "horizontal_words", total_horizontal, "vertical_words", total_vertical)
    return 0


if __name__ == "__main__":
    sys.exit(main())
