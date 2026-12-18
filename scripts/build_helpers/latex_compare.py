#!/usr/bin/env python3
"""Compare two latex_audit.py manifests without treating page-number changes as loss."""
from __future__ import annotations

import argparse
import json
import sys
from collections import Counter
from pathlib import Path
from typing import Dict, List


def map_delta(old: Dict[str, int], new: Dict[str, int]) -> Dict[str, object]:
    a, b = Counter(old), Counter(new)
    missing = a - b
    added = b - a
    return {
        "old_unique": len(a),
        "new_unique": len(b),
        "old_total": sum(a.values()),
        "new_total": sum(b.values()),
        "missing": dict(sorted(missing.items())),
        "added": dict(sorted(added.items())),
    }


def heading_multiset(manifest: dict) -> Counter:
    return Counter((item["level"], item["text"]) for item in manifest["tex"]["headings"])


def main(argv: List[str] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("final", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    old = json.loads(args.baseline.read_text(encoding="utf-8"))
    new = json.loads(args.final.read_text(encoding="utf-8"))
    ot, nt = old["tex"], new["tex"]
    old_headings, new_headings = heading_multiset(old), heading_multiset(new)
    heading_missing = old_headings - new_headings
    heading_added = new_headings - old_headings
    signatures = {
        "old": len(ot["signatures"]),
        "new": len(nt["signatures"]),
        "missing_anchors": sorted(set(ot["signatures"]) - set(nt["signatures"])),
        "changed": sorted(
            key for key in set(ot["signatures"]) & set(nt["signatures"])
            if ot["signatures"][key] != nt["signatures"][key]
        ),
    }
    pdf_old, pdf_new = old.get("pdf", {}), new.get("pdf", {})
    outline_missing = Counter(pdf_old.get("outline_titles", {})) - Counter(pdf_new.get("outline_titles", {}))
    outline_added = Counter(pdf_new.get("outline_titles", {})) - Counter(pdf_old.get("outline_titles", {}))
    result = {
        "baseline": str(args.baseline),
        "final": str(args.final),
        "baseline_pages": pdf_old.get("page_count"),
        "final_pages": pdf_new.get("page_count"),
        "tex_files": {"old": ot["tex_files"], "new": nt["tex_files"]},
        "chapters": {"old": len(ot["chapters"]), "new": len(nt["chapters"])},
        "labels": map_delta(ot["labels"], nt["labels"]),
        "hypertargets": map_delta(ot["hypertargets"], nt["hypertargets"]),
        "anchor_pairs": map_delta(ot["anchor_pairs"], nt["anchor_pairs"]),
        "links": map_delta(ot["links"], nt["links"]),
        "image_refs": map_delta(ot["image_refs"], nt["image_refs"]),
        "index_keys": map_delta(ot["index_keys"], nt["index_keys"]),
        "headings": {
            "old_total": sum(old_headings.values()),
            "new_total": sum(new_headings.values()),
            "missing": [{"level": key[0], "text": key[1], "count": value} for key, value in sorted(heading_missing.items())],
            "added": [{"level": key[0], "text": key[1], "count": value} for key, value in sorted(heading_added.items())],
        },
        "signatures": signatures,
        "pdf": {
            "outline_old": len(pdf_old.get("outline", [])),
            "outline_new": len(pdf_new.get("outline", [])),
            "outline_missing": dict(sorted(outline_missing.items())),
            "outline_added": dict(sorted(outline_added.items())),
            "named_destinations_old": pdf_old.get("named_destination_count"),
            "named_destinations_new": pdf_new.get("named_destination_count"),
            "link_kind_counts_old": pdf_old.get("link_kind_counts"),
            "link_kind_counts_new": pdf_new.get("link_kind_counts"),
        },
        "diagnostics_final": new.get("diagnostics", {}),
    }
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    else:
        print(text)
    print("comparison written" if args.output else "comparison complete")
    return 0


if __name__ == "__main__":
    sys.exit(main())
