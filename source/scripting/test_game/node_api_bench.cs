using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace deren {
    // `--node-api-bench <file>`: measures the node entry points before and after the node-context
    // migration. Release, 64 warm-up calls, five trials, best and median reported.
    internal static unsafe class node_api_bench {
        internal static string? output_path;
        private static bool checked_once;
        private static scene_tree? tree;
        private static bench_script? script;
        private static node_id parent;
        private static node_id child;
        private static double sink;

        private sealed class bench_script : script_base {
            internal node_id node => self;
        }

        internal static script_status initialize(managed_api* scripts) {
            if (!scene_tree.try_create(out var created) || created == null) {
                return script_status.script_failure;
            }
            tree = created;
            if (!tree.try_activate()) {
                return script_status.script_failure;
            }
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
                    File.WriteAllText(output_path, $"node api bench failed: {error}\n");
                }
                return script_status.script_failure;
            }
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static (double best, double median) measure(Action action, int iterations) {
            for (var warmup = 0; warmup < 64; ++warmup) {
                action();
            }
            var trials = new double[5];
            for (var trial = 0; trial < 5; ++trial) {
                var start = Stopwatch.GetTimestamp();
                for (var i = 0; i < iterations; ++i) {
                    action();
                }
                var elapsed = (double)(Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency;
                trials[trial] = elapsed / iterations;
            }
            Array.Sort(trials);
            return (trials[0], trials[2]);
        }

        private static double allocated_per_call(Action action, int iterations) {
            for (var warmup = 0; warmup < 64; ++warmup) {
                action();
            }
            var before = GC.GetAllocatedBytesForCurrentThread();
            for (var i = 0; i < iterations; ++i) {
                action();
            }
            var after = GC.GetAllocatedBytesForCurrentThread();
            return (after - before) / (double)iterations;
        }

        private static void add_timing(List<string> lines, string name, Action action, int iterations) {
            var (best, median) = measure(action, iterations);
            lines.Add($"{name,-36} {best,10:F1} {median,10:F1}");
        }

        private static void add_allocation(List<string> lines, string name, Action action, int iterations) {
            var bytes = allocated_per_call(action, iterations);
            lines.Add($"{name,-36} {bytes,10:F2}");
        }

        private static script_status run() {
            if (output_path == null || tree == null) {
                return script_status.invalid_argument;
            }
            var active = tree;
            var pose = transform_value.identity;
            pose.position.x = 1.0f;
            if (!active.try_create_node(default, "Bench Parent", pose, out parent) ||
                !active.try_create_node(parent, "Bench Child", pose, out child)) {
                return script_status.script_failure;
            }
            script = new bench_script();
            // The Script Scene ID is separate from the tree handle; the legacy script transform
            // benchmark intentionally exercises that no-managed-tree path.
            script.attach(active.native_handle ^ 0x100000000UL, parent.handle);
            var self = script.node;
            if (!self.try_get_transform(out _) || !active.try_get_transform(parent, out _)) {
                File.WriteAllText(output_path, "node api bench: baseline setup failed\n");
                return script_status.script_failure;
            }
            if (!parent.try_get_transform(out _) || !parent.try_get_name(out var parent_name) ||
                parent_name != "Bench Parent" || !parent.try_get_child_count(out var child_count) ||
                child_count != 1 || !parent.try_get_child(0, out var first_child) ||
                !first_child.try_get_transform(out _) || !parent.try_get_flags(out _) ||
                !parent.try_get_bounds(out _, out _) || !parent.try_set_visible(true) ||
                !parent.try_set_name("Bench Parent") || !parent.try_set_flags(0, 0)) {
                File.WriteAllText(output_path, "node api bench: node context operations failed\n");
                return script_status.script_failure;
            }
            var lines = new List<string> {
                "node api benchmark: ns/call, best/median of 5 trials after 64 warmups",
                "node_id.size_bytes: " + Marshal.SizeOf<node_id>(),
                "case                                  best_ns   median_ns",
            };
            add_timing(lines, "is_valid.valid_node", () => sink += parent.is_valid ? 1 : 0, 50000);
            add_timing(lines, "is_valid.invalid_node", () => sink += default(node_id).is_valid ? 1 : 0, 50000);
            add_timing(lines, "is_alive.script_self", () => sink += self.is_alive() ? 1 : 0, 10000);
            add_timing(lines, "is_alive.tree_node_id", () => sink += parent.is_alive() ? 1 : 0, 10000);
            add_timing(lines, "is_alive.invalid_node", () => sink += default(node_id).is_alive() ? 1 : 0, 50000);
            add_timing(lines, "get_transform.script_self", () => sink += self.try_get_transform(out _) ? 1 : 0, 10000);
            add_timing(lines, "set_transform.script_self", () => sink += self.try_set_transform(pose) ? 1 : 0, 10000);
            add_timing(lines, "get_transform.tree_direct", () => sink += active.try_get_transform(parent, out _) ? 1 : 0, 10000);
            add_timing(lines, "set_transform.tree_direct", () => sink += active.try_set_transform(parent, pose) ? 1 : 0, 10000);
            add_timing(lines, "get_transform.tree_node_id", () => sink += parent.try_get_transform(out _) ? 1 : 0, 10000);
            add_timing(lines, "set_transform.tree_node_id", () => sink += parent.try_set_transform(pose) ? 1 : 0, 10000);
            add_timing(lines, "get_child_count.tree_direct",
                       () => sink += active.try_get_child_count(parent, out var count) ? count : 0, 10000);
            add_timing(lines, "get_child.tree_direct",
                       () => sink += active.try_get_child(parent, 0, out var found) && found.is_valid ? 1 : 0, 10000);
            add_timing(lines, "get_child_count.node_id",
                       () => sink += parent.try_get_child_count(out var count) ? count : 0, 10000);
            add_timing(lines, "get_child.node_id",
                       () => sink += parent.try_get_child(0, out var found) && found.is_valid ? 1 : 0, 10000);
            add_timing(lines, "node_id.copy", () => { var copy = parent; sink += copy.is_valid ? 1 : 0; }, 50000);
            add_timing(lines, "invalid.get_transform", () => sink += default(node_id).try_get_transform(out _) ? 1 : 0, 50000);

            lines.Add("");
            lines.Add("allocated managed bytes/call");
            lines.Add("case                                   bytes");
            add_allocation(lines, "get_transform.script_self", () => self.try_get_transform(out _), 20000);
            add_allocation(lines, "set_transform.script_self", () => self.try_set_transform(pose), 20000);
            add_allocation(lines, "get_transform.tree_direct", () => active.try_get_transform(parent, out _), 20000);
            add_allocation(lines, "set_transform.tree_direct", () => active.try_set_transform(parent, pose), 20000);
            add_allocation(lines, "get_transform.tree_node_id", () => parent.try_get_transform(out _), 20000);
            add_allocation(lines, "set_transform.tree_node_id", () => parent.try_set_transform(pose), 20000);
            add_allocation(lines, "node_id.copy", () => { var copy = parent; _ = copy.is_valid; }, 20000);
            add_allocation(lines, "invalid.get_transform", () => default(node_id).try_get_transform(out _), 20000);
            add_allocation(lines, "create_child.tree_node_id", () => {
                parent.try_create_child("Bench Temp", pose, out var temporary);
                temporary.try_destroy();
            }, 200);

            // Detach must make a previously copied node unusable without clearing its handle.
            var detached = self;
            script.detach();
            add_timing(lines, "is_alive.detached_context", () => sink += detached.is_alive() ? 1 : 0, 50000);
            lines.Add("sink=" + sink.ToString("F0", System.Globalization.CultureInfo.InvariantCulture));
            File.WriteAllLines(output_path, lines);
            return script_status.success;
        }
    }
}
