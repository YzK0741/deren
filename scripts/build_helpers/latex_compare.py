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
    parser.add_argument("--strict", action="store_true", help="fail on regressions, empty extraction, or broken named targets")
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
    errors: List[str] = []
    for category in ("labels", "hypertargets", "anchor_pairs", "links", "image_refs", "index_keys"):
        delta = result[category]
        if delta["old_total"] > 0 and delta["new_total"] == 0:
            errors.append("{} extraction became empty".format(category))
        if delta["missing"]:
            errors.append("{} missing {} occurrence(s)".format(category, sum(delta["missing"].values())))
    if not ot.get("signatures"):
        errors.append("baseline signature extraction is empty")
    elif not nt.get("signatures"):
        errors.append("final signature extraction is empty")
    if signatures["missing_anchors"]:
        errors.append("{} signature anchor(s) missing".format(len(signatures["missing_anchors"])))
    if signatures["changed"]:
        errors.append("{} signature(s) changed".format(len(signatures["changed"])))
    if heading_missing:
        errors.append("{} heading occurrence(s) missing".format(sum(heading_missing.values())))
    if outline_missing:
        errors.append("{} PDF bookmark(s) missing".format(sum(outline_missing.values())))
    if pdf_old.get("link_kind_counts") and not pdf_new.get("link_kind_counts"):
        errors.append("PDF link extraction became empty")
    if pdf_new.get("error"):
        errors.append(str(pdf_new["error"]))
    broken = pdf_new.get("broken_named_links", {})
    if broken:
        errors.append("{} internal link target(s) not in the final PDF named destinations".format(len(broken)))
    if pdf_old and pdf_new and pdf_old.get("named_destination_count", 0) > 0:
        old_names_present = pdf_old.get("named_destination_sha256") is not None
        new_names_present = pdf_new.get("named_destination_sha256") is not None
        if old_names_present and not new_names_present:
            errors.append("final PDF named destination extraction is empty")
    result["strict_errors"] = errors
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    else:
        print(text)
    print("comparison written" if args.output else "comparison complete")
    if args.strict and errors:
        for error in errors:
            print("latex_compare: {}".format(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
