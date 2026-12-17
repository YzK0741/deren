using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace deren {
    // `--dynamic-node-bench <file>`: measures dynamic-node destruction through the scene_nodes
    // management path at 100, 1,000 and 10,000 dynamic roots.
    internal static unsafe class dynamic_node_bench {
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
                    File.WriteAllText(output_path, $"dynamic node bench failed: {error}\n");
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

        private static bool create_roots(scene_nodes nodes, int count, out List<node_id> roots) {
            roots = new List<node_id>(count);
            var context = script!.node_context;
            if (context == null) {
                return false;
            }
            for (var index = 0; index < count; ++index) {
                if (!nodes.create("Dynamic Node", pose, out var raw, out var status) ||
                    status != script_status.success) {
                    return false;
                }
                roots.Add(new node_id(raw.handle, context));
            }
            return true;
        }

        private static script_status run() {
            if (output_path == null || tree == null || script == null) {
                return script_status.invalid_argument;
            }
            var lines = new List<string> {
                "dynamic node index benchmark (ns; single destroy best/median of 3 trials, one fresh set per trial)",
                "size single_best_ns single_median_ns batch_destroy_ns document_dispose_ns batch_per_node_ns dispose_per_node_ns",
            };
            foreach (var size in new[] { 100, 1000, 10000 }) {
                var single = new double[3];
                for (var trial = 0; trial < single.Length; ++trial) {
                    var nodes = new scene_nodes(tree, new[] { anchor });
                    script.nodes = nodes;
                    if (!create_roots(nodes, size, out var roots)) {
                        nodes.Dispose();
                        return script_status.script_failure;
                    }
                    var start = Stopwatch.GetTimestamp();
                    var ok = roots[0].try_destroy(out var status);
                    single[trial] = elapsed_ns(start);
                    nodes.Dispose();
                    if (!ok || status != script_status.success) {
                        File.WriteAllText(output_path, $"dynamic node bench: single destroy failed at {size} ({status})\n");
                        return script_status.script_failure;
                    }
                }
                Array.Sort(single);

                var batch_nodes = new scene_nodes(tree, new[] { anchor });
                script.nodes = batch_nodes;
                if (!create_roots(batch_nodes, size, out var batch_roots)) {
                    batch_nodes.Dispose();
                    return script_status.script_failure;
                }
                var batch_start = Stopwatch.GetTimestamp();
                for (var index = 0; index < batch_roots.Count; ++index) {
                    if (!batch_roots[index].try_destroy(out var status)) {
                        File.WriteAllText(output_path,
                            $"dynamic node bench: batch destroy failed at {size}/{index} ({status})\n");
                        return script_status.script_failure;
                    }
                }
                var batch_ns = elapsed_ns(batch_start);
                if (batch_nodes.count != 1) {
                    File.WriteAllText(output_path, $"dynamic node bench: batch left {batch_nodes.count} roots at {size}\n");
                    return script_status.script_failure;
                }
                batch_nodes.Dispose();

                var dispose_nodes = new scene_nodes(tree, new[] { anchor });
                script.nodes = dispose_nodes;
                if (!create_roots(dispose_nodes, size, out _)) {
                    dispose_nodes.Dispose();
                    return script_status.script_failure;
                }
                var dispose_start = Stopwatch.GetTimestamp();
                dispose_nodes.Dispose();
                var dispose_ns = elapsed_ns(dispose_start);

                lines.Add($"{size,5} {single[0],14:F0} {single[1],16:F0} {batch_ns,16:F0} {dispose_ns,20:F0} " +
                          $"{batch_ns / size,16:F1} {dispose_ns / size,19:F1}");
            }
            File.WriteAllLines(output_path, lines);
            return script_status.success;
        }
    }
}
