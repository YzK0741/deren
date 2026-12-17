using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace deren {
    // `--dynamic-roots-bench <file>`: measures full dynamic-root traversal, last-root name lookup,
    // and 100,000 create/destroy cycles (including stored-root-slot count) through scene_access.
    internal static unsafe class dynamic_roots_bench {
        internal static string? output_path;
        private static bool checked_once;
        private static scene_tree? tree;
        private static node_id anchor;
        private static bench_script? script;
        private static transform_value pose;

        private sealed class bench_script : script_base {
        }

        internal static script_status initialize(managed_api* scripts) {
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            tree = created;
            pose = transform_value.identity;
            if (!created.try_create_node(default, "Bench Anchor", pose, out anchor)) {
                return script_status.script_failure;
            }
            script = new bench_script();
            script.attach(created.native_handle ^ 0x100000000UL, anchor.handle);
            scripts->update = &update;
            scripts->stop = &stop;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status update(frame_info* frame) {
            if (checked_once) {
                return script_status.success;
            }
            checked_once = true;
            try {
                return run();
            } catch (Exception error) {
                if (output_path != null) {
                    File.WriteAllText(output_path, $"dynamic roots bench failed: {error}\n");
                }
                return script_status.script_failure;
            }
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static double elapsed_ns(long start) {
            return (Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency;
        }

        private static script_status run() {
            if (output_path == null || tree == null || script == null) {
                return script_status.invalid_argument;
            }
            var lines = new List<string> {
                "dynamic roots traversal/name benchmark (ns; best/median of 3 trials; one fresh set per size)",
                "size traverse_best_ns traverse_median_ns find_last_best_ns find_last_median_ns stored_roots_after_fill",
            };
            foreach (var size in new[] { 100, 1000, 10000 }) {
                var nodes = new scene_nodes(tree, new[] { anchor });
                script.nodes = nodes;
                for (var index = 0; index < size; ++index) {
                    if (!nodes.create($"Dynamic {index}", pose, out _, out var create_status) ||
                        create_status != script_status.success) {
                        nodes.Dispose();
                        File.WriteAllText(output_path, $"dynamic roots bench: create failed at {size}/{index}\n");
                        return script_status.script_failure;
                    }
                }
                var access = new scene_access(script);
                if (nodes.count != (uint)(size + 1) ||
                    !access.try_get_root(1, out var first_dynamic) ||
                    !first_dynamic.try_get_name(out var first_name) || first_name != "Dynamic 0" ||
                    !access.try_get_root((uint)size, out var last_dynamic) ||
                    !last_dynamic.try_get_name(out var last_name) || last_name != $"Dynamic {size - 1}") {
                    nodes.Dispose();
                    File.WriteAllText(output_path, $"dynamic roots bench: order mismatch at {size}\n");
                    return script_status.script_failure;
                }
                var traverse = new double[3];
                var find = new double[3];
                for (var trial = 0; trial < 3; ++trial) {
                    var traverse_start = Stopwatch.GetTimestamp();
                    for (uint index = 0; index < nodes.count; ++index) {
                        if (!access.try_get_root(index, out var root) || !root.is_valid) {
                            nodes.Dispose();
                            File.WriteAllText(output_path, $"dynamic roots bench: traversal gap at {size}/{index}\n");
                            return script_status.script_failure;
                        }
                    }
                    traverse[trial] = elapsed_ns(traverse_start);
                    var find_start = Stopwatch.GetTimestamp();
                    if (!access.try_find_root($"Dynamic {size - 1}", out var found) || !found.is_valid) {
                        nodes.Dispose();
                        File.WriteAllText(output_path, $"dynamic roots bench: last root not found at {size}\n");
                        return script_status.script_failure;
                    }
                    find[trial] = elapsed_ns(find_start);
                }
                Array.Sort(traverse);
                Array.Sort(find);
                lines.Add($"{size,5} {traverse[0],17:F0} {traverse[1],20:F0} {find[0],18:F0} {find[1],20:F0} {nodes.root_storage_count,24}");
                nodes.Dispose();
            }

            var cycle_nodes = new scene_nodes(tree, new[] { anchor });
            script.nodes = cycle_nodes;
            var max_storage = 0;
            var cycle_start = Stopwatch.GetTimestamp();
            for (var index = 0; index < 100000; ++index) {
                if (!cycle_nodes.create("Cycle", pose, out var raw, out var create_status) ||
                    create_status != script_status.success) {
                    File.WriteAllText(output_path, $"dynamic roots bench: cycle create failed at {index}\n");
                    return script_status.script_failure;
                }
                var view = new node_id(raw.handle, script.node_context);
                if (!view.try_destroy(out var destroy_status) || destroy_status != script_status.success) {
                    File.WriteAllText(output_path, $"dynamic roots bench: cycle destroy failed at {index}\n");
                    return script_status.script_failure;
                }
                max_storage = Math.Max(max_storage, cycle_nodes.root_storage_count);
            }
            var cycle_ns = elapsed_ns(cycle_start);
            if (cycle_nodes.count != 1 || max_storage > 2 || cycle_nodes.root_storage_count != 0 ||
                cycle_nodes.root_tombstone_count != 0) {
                File.WriteAllText(output_path,
                    $"dynamic roots bench: cycle storage grew max={max_storage} final={cycle_nodes.root_storage_count} " +
                    $"tombstones={cycle_nodes.root_tombstone_count}\n");
                return script_status.script_failure;
            }
            lines.Add("");
            lines.Add("100000 create/destroy cycles");
            lines.Add($"total_ns {cycle_ns:F0}");
            lines.Add($"max_stored_roots {max_storage}");
            lines.Add($"final_stored_roots {cycle_nodes.root_storage_count}");
            lines.Add($"final_tombstones {cycle_nodes.root_tombstone_count}");
            cycle_nodes.Dispose();
            File.WriteAllLines(output_path, lines);
            return script_status.success;
        }
    }
}
