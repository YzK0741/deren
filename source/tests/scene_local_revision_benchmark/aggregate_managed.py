#!/usr/bin/env python3
"""Aggregate five independent Managed Host benchmark processes per variant."""
import csv
import math
import statistics
import sys
from pathlib import Path


def read_node_space(path):
    rows = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if not line or not line[0].islower() or "," not in line:
            continue
        parts = line.split(",")
        if len(parts) != 7 or parts[0] == "case":
            continue
        try:
            values = [float(value) for value in parts[1:6]]
            iterations = int(float(parts[6]))
        except ValueError:
            continue
        if not all(math.isfinite(value) for value in values):
            raise SystemExit("non-finite node-space value in {}".format(path))
        rows.append({"case": parts[0], "best_ns": values[0], "median_ns": values[1], "min_ns": values[2],
                     "max_ns": values[3], "alloc_bytes": values[4], "iterations": iterations})
    return rows


def read_scene_world(path):
    rows = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        parts = line.split()
        if len(parts) != 7 or not parts[0].isdigit():
            continue
        try:
            depth = int(parts[0])
            values = [float(value) for value in parts[1:5]] + [float(parts[5].rstrip("x"))]
        except ValueError:
            continue
        if parts[6] not in ("yes", "no") or not all(math.isfinite(value) for value in values):
            raise SystemExit("invalid scene-world row in {}".format(path))
        rows.append({"depth": depth, "native_best": values[0], "native_median": values[1], "managed_best": values[2],
                     "managed_median": values[3], "speedup": values[4], "match": parts[6]})
    return rows


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: aggregate_managed.py <managed-root>")
    root = Path(sys.argv[1])
    variants = ("before", "after")
    runs = {variant: sorted(p for p in (root / variant).iterdir() if p.is_dir()) for variant in variants}
    for variant, dirs in runs.items():
        if len(dirs) != 5:
            raise SystemExit("expected exactly 5 {} runs, found {}".format(variant, len(dirs)))

    node = {}
    world = {}
    for variant in variants:
        for run in runs[variant]:
            node_path = run / "node-space-bench.txt"
            world_path = run / "scene-world-bench.txt"
            if not node_path.exists() or not world_path.exists():
                raise SystemExit("missing benchmark output in {}".format(run))
            node_rows = read_node_space(node_path)
            if len(node_rows) != 109:
                raise SystemExit("expected 109 node-space cases in {}, found {}".format(run, len(node_rows)))
            if any(row["alloc_bytes"] != 0.0 for row in node_rows):
                raise SystemExit("non-zero allocation in {}".format(run))
            for row in node_rows:
                key = row["case"]
                node.setdefault(key, {}).setdefault(variant, []).append(row)
            world_rows = read_scene_world(world_path)
            if [row["depth"] for row in world_rows] != [1, 8, 32]:
                raise SystemExit("unexpected scene-world depths in {}".format(run))
            if any(row["match"] != "yes" for row in world_rows):
                raise SystemExit("scene-world mismatch in {}".format(run))
            for row in world_rows:
                key = row["depth"]
                world.setdefault(key, {}).setdefault(variant, []).append(row)

    node_summary = []
    for case in sorted(node):
        before = node[case]["before"]
        after = node[case]["after"]
        if len(before) != 5 or len(after) != 5:
            raise SystemExit("missing node-space runs for {}".format(case))
        bm = statistics.median(row["median_ns"] for row in before)
        am = statistics.median(row["median_ns"] for row in after)
        node_summary.append({
            "case": case,
            "before_median_ns": bm, "after_median_ns": am,
            "change_percent": (am / bm - 1.0) * 100.0,
            "before_median_min_ns": min(row["median_ns"] for row in before),
            "before_median_max_ns": max(row["median_ns"] for row in before),
            "after_median_min_ns": min(row["median_ns"] for row in after),
            "after_median_max_ns": max(row["median_ns"] for row in after),
            "before_alloc_max": max(row["alloc_bytes"] for row in before),
            "after_alloc_max": max(row["alloc_bytes"] for row in after),
            "before_iterations_min": min(row["iterations"] for row in before),
            "after_iterations_min": min(row["iterations"] for row in after),
        })
    with (root / "node-space-comparison.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(node_summary[0]))
        writer.writeheader()
        writer.writerows(node_summary)

    world_summary = []
    for depth in sorted(world):
        before = world[depth]["before"]
        after = world[depth]["after"]
        if len(before) != 5 or len(after) != 5:
            raise SystemExit("missing scene-world runs for depth {}".format(depth))
        row = {"depth": depth}
        for variant, rows in (("before", before), ("after", after)):
            for metric in ("native_best", "native_median", "managed_best", "managed_median"):
                values = [entry[metric] for entry in rows]
                row["{}_{}_median".format(variant, metric)] = statistics.median(values)
                row["{}_{}_min".format(variant, metric)] = min(values)
                row["{}_{}_max".format(variant, metric)] = max(values)
            row["{}_match".format(variant)] = all(entry["match"] == "yes" for entry in rows)
        row["native_median_change_percent"] = (row["after_native_median_median"] / row["before_native_median_median"] - 1.0) * 100.0
        row["managed_median_change_percent"] = (row["after_managed_median_median"] / row["before_managed_median_median"] - 1.0) * 100.0
        world_summary.append(row)
    with (root / "scene-world-comparison.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(world_summary[0]))
        writer.writeheader()
        writer.writerows(world_summary)
    print("aggregated {} node-space cases and {} scene-world depths across 5+5 processes".format(len(node_summary), len(world_summary)))


if __name__ == "__main__":
    main()
