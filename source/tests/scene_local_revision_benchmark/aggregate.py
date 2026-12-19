#!/usr/bin/env python3
"""Aggregate five independent bench_scene_local_revision processes per variant."""
import csv
import math
import statistics
import sys
from pathlib import Path


def read_rows(path):
    with path.open(newline="", encoding="utf-8") as handle:
        return list(csv.DictReader(handle))


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: aggregate.py <phase6b2d2c-directory>")
    root = Path(sys.argv[1])
    variants = ["before", "after"]
    if (root / "normal").exists():
        variants.append("normal")
    runs = {variant: sorted(p for p in (root / variant).iterdir() if p.is_dir()) for variant in variants}
    for variant, dirs in runs.items():
        if len(dirs) < 5:
            raise SystemExit("need at least 5 {} runs, found {}".format(variant, len(dirs)))
    grouped = {}
    order = []
    keys_by_variant = {}
    for variant in variants:
        for run in runs[variant]:
            rows = read_rows(run / "native.csv")
            if not rows:
                raise SystemExit("empty native.csv in {}".format(run))
            seen = set()
            current_keys = set()
            for row in rows:
                key = (row["layer"], row["case"], int(row["nodes"]), variant)
                if key in seen:
                    raise SystemExit("duplicate {} in {}".format(key, run))
                seen.add(key)
                current_keys.add(key[:3])
                if row["variant"] != variant:
                    raise SystemExit("variant mismatch {} in {}".format(row["variant"], run))
                for field in ("best_ns", "median_ns", "min_ns", "max_ns"):
                    value = float(row[field])
                    if not math.isfinite(value) or value <= 0:
                        raise SystemExit("invalid {} in {}".format(field, run))
                if int(row["iterations"]) <= 0:
                    raise SystemExit("invalid iteration count in {}".format(run))
                if int(row["iterations"]) * float(row["min_ns"]) < 30_000_000.0:
                    raise SystemExit("short timing round {} {} {} in {}".format(row["layer"], row["case"], row["nodes"], run))
                base_key = (row["layer"], row["case"], int(row["nodes"]))
                if base_key not in grouped:
                    grouped[base_key] = {}
                    order.append(base_key)
                grouped[base_key][variant] = row
            if variant in keys_by_variant and keys_by_variant[variant] != current_keys:
                raise SystemExit("inconsistent case set across runs for {}".format(variant))
            keys_by_variant[variant] = current_keys
            correctness_path = run / "correctness.csv"
            if correctness_path.exists():
                correctness_rows = read_rows(correctness_path)
                if not correctness_rows:
                    raise SystemExit("empty correctness.csv in {}".format(run))
                for correctness_row in correctness_rows:
                    if correctness_row["valid"] != "1":
                        raise SystemExit("invalid correctness sample {} {} in {}".format(
                            correctness_row["layer"], correctness_row["case"], run))
                    if correctness_row["variant"] != variant:
                        raise SystemExit("correctness variant mismatch in {}".format(run))

    union = set().union(*keys_by_variant.values())
    variant_specific = {("local", "write_unconditional", 1), ("local", "read_local_revision", 1)}
    for variant, keys in keys_by_variant.items():
        missing = union - keys
        unexpected = {key for key in missing if key not in variant_specific}
        if unexpected:
            raise SystemExit("missing cases for {}: {}".format(variant, sorted(unexpected)))

    summary_fields = ["layer", "case", "nodes", "variant", "runs", "iterations", "best_ns", "median_ns",
                      "min_ns", "max_ns", "median_min_ns", "median_max_ns", "changed_nodes", "unchanged_nodes",
                      "revision_delta", "notifications", "total_calls", "positive_results", "min_round_ns"]
    summary_rows = []
    for key in order:
        for variant in variants:
            row = grouped[key].get(variant)
            if row is None:
                continue
            rows = []
            for run in runs[variant]:
                for candidate in read_rows(run / "native.csv"):
                    if (candidate["layer"], candidate["case"], int(candidate["nodes"])) == key:
                        rows.append(candidate)
            if len(rows) != len(runs[variant]):
                raise SystemExit("missing runs for {} {}".format(key, variant))
            medians = sorted(float(row["median_ns"]) for row in rows)
            summary_rows.append({
                "layer": key[0], "case": key[1], "nodes": key[2], "variant": variant,
                "runs": len(rows), "iterations": int(float(rows[0]["iterations"])),
                "best_ns": min(float(row["best_ns"]) for row in rows),
                "median_ns": statistics.median(medians),
                "min_ns": min(float(row["min_ns"]) for row in rows),
                "max_ns": max(float(row["max_ns"]) for row in rows),
                "median_min_ns": medians[0], "median_max_ns": medians[-1],
                "changed_nodes": rows[0]["changed_nodes"], "unchanged_nodes": rows[0]["unchanged_nodes"],
                "revision_delta": rows[0]["revision_delta"], "notifications": rows[0]["notifications"],
                "total_calls": rows[0]["total_calls"], "positive_results": rows[0]["positive_results"],
                "min_round_ns": min(float(row["min_round_ns"]) for row in rows),
            })

    def write_csv(path, fields, rows):
        with path.open("w", newline="", encoding="utf-8") as handle:
            writer = csv.DictWriter(handle, fieldnames=fields)
            writer.writeheader()
            writer.writerows(rows)

    by_layer = {"local": [], "hierarchy": [], "animation": []}
    for row in summary_rows:
        by_layer[row["layer"]].append(row)
    write_csv(root / "native-local.csv", summary_fields, by_layer["local"])
    write_csv(root / "native-hierarchy.csv", summary_fields, by_layer["hierarchy"])
    write_csv(root / "native-animation.csv", summary_fields, by_layer["animation"])
    write_csv(root / "summary.csv", summary_fields, summary_rows)

    comparison_fields = ["layer", "case", "nodes", "before_median_ns", "after_median_ns", "change_percent", "speedup",
                         "before_median_min_ns", "before_median_max_ns", "after_median_min_ns", "after_median_max_ns",
                         "before_runs", "after_runs"]
    comparisons = []
    for key in order:
        before = next((row for row in summary_rows if row["layer"] == key[0] and row["case"] == key[1] and
                       row["nodes"] == key[2] and row["variant"] == "before"), None)
        after = next((row for row in summary_rows if row["layer"] == key[0] and row["case"] == key[1] and
                      row["nodes"] == key[2] and row["variant"] == "after"), None)
        if before and after:
            comparisons.append({
                "layer": key[0], "case": key[1], "nodes": key[2],
                "before_median_ns": before["median_ns"], "after_median_ns": after["median_ns"],
                "change_percent": (after["median_ns"] / before["median_ns"] - 1.0) * 100.0,
                "speedup": before["median_ns"] / after["median_ns"],
                "before_median_min_ns": before["median_min_ns"], "before_median_max_ns": before["median_max_ns"],
                "after_median_min_ns": after["median_min_ns"], "after_median_max_ns": after["median_max_ns"],
                "before_runs": before["runs"], "after_runs": after["runs"],
            })
    write_csv(root / "comparison.csv", comparison_fields, comparisons)
    print("aggregated {} native cases; {} before/after pairs".format(len(summary_rows), len(comparisons)))


if __name__ == "__main__":
    main()
