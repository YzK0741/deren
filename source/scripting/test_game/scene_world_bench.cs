using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    // `--scene-world-bench <file>`: measures the managed parent-chain composition that
    // scene_collision used before query_node_space against the native query on the same chains.
    // Run against the real host (deren run), which publishes the optional node_bounds space entry.
    internal static unsafe class scene_world_bench {
        internal static string? output_path;
        private static bool checked_once;
        private static scene_tree? tree;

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
                    File.WriteAllText(output_path, $"scene world bench failed: {error}\n");
                }
                return script_status.script_failure;
            }
        }

        private static bool managed_world(scene_tree active, node_id node, Dictionary<node_id, node_id> parents,
                                          out Matrix4x4 world, out Matrix4x4 parent) {
            parent = Matrix4x4.Identity;
            for (var current = parents[node]; current.is_valid; current = parents[current]) {
                if (!active.try_get_transform(current, out var pose)) {
                    world = default;
                    return false;
                }
                parent *= scene_math.local_matrix(pose);
            }
            if (!active.try_get_transform(node, out var local)) {
                world = default;
                return false;
            }
            world = scene_math.local_matrix(local) * parent;
            return true;
        }

        private static bool near(Matrix4x4 a, Matrix4x4 b) {
            static bool close(float left, float right) => MathF.Abs(left - right) <= 0.002f;
            return close(a.M11, b.M11) && close(a.M12, b.M12) && close(a.M13, b.M13) && close(a.M14, b.M14) &&
                   close(a.M21, b.M21) && close(a.M22, b.M22) && close(a.M23, b.M23) && close(a.M24, b.M24) &&
                   close(a.M31, b.M31) && close(a.M32, b.M32) && close(a.M33, b.M33) && close(a.M34, b.M34) &&
                   close(a.M41, b.M41) && close(a.M42, b.M42) && close(a.M43, b.M43) && close(a.M44, b.M44);
        }

        private static double measure(Action action, int iterations) {
            for (var warmup = 0; warmup < 64; ++warmup) {
                action();
            }
            var best = double.MaxValue;
            for (var trial = 0; trial < 5; ++trial) {
                var start = Stopwatch.GetTimestamp();
                for (var i = 0; i < iterations; ++i) {
                    action();
                }
                var elapsed = (double)(Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency;
                best = Math.Min(best, elapsed / iterations);
            }
            return best;
        }

        private static script_status run() {
            if (output_path == null || tree == null) {
                return script_status.invalid_argument;
            }
            var active = tree;
            var lines = new List<string> {
                "scene world matrix benchmark (ns per call, best of 5)",
                "depth  native_ns  managed_ns  speedup  match",
            };
            var sink = 0.0;
            foreach (var depth in new[] { 1, 8, 32 }) {
                var ids = new List<node_id>();
                var parents = new Dictionary<node_id, node_id>();
                var pose = new transform_value {
                    position = new vector_3 { x = 0.25f, y = 0.5f, z = 0.75f },
                    rotation_degrees = new vector_3 { x = 10.0f, y = 20.0f, z = 30.0f },
                    scale = new vector_3 { x = 1.1f, y = 0.9f, z = 1.0f },
                };
                var parent = default(node_id);
                for (var i = 0; i <= depth; ++i) {
                    if (!active.try_create_node(parent, $"bench-{i}", pose, out var node) || !node.is_valid) {
                        lines.Add($"depth {depth}: create failed");
                        File.WriteAllLines(output_path, lines);
                        return script_status.script_failure;
                    }
                    parents[node] = parent;
                    ids.Add(node);
                    parent = node;
                }
                var target = ids[ids.Count - 1];
                if (!managed_world(active, target, parents, out var managed_world_matrix, out var managed_parent) ||
                    active.query_node_space(target, out var native_world, out var native_parent) !=
                        script_status.success) {
                    lines.Add($"depth {depth}: query paths unavailable");
                    File.WriteAllLines(output_path, lines);
                    return script_status.script_failure;
                }
                var match = near(managed_world_matrix, native_world) && near(managed_parent, native_parent);
                var iterations = depth == 1 ? 100000 : depth == 8 ? 20000 : 4000;
                var native_ns = measure(() => {
                    if (active.query_node_space(target, out var w, out var p) == script_status.success) {
                        sink += w.M11 + p.M11;
                    }
                }, iterations);
                var managed_ns = measure(() => {
                    if (managed_world(active, target, parents, out var w, out var p)) {
                        sink += w.M11 + p.M11;
                    }
                }, iterations);
                lines.Add($"{depth,5} {native_ns,10:F1} {managed_ns,11:F1} {managed_ns / native_ns,9:F2}x {(match ? "yes" : "NO")}");
            }
            if (!double.IsFinite(sink)) {
                lines.Add("benchmark sink is not finite");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            lines.Add("speedup is managed_ns / native_ns; greater than 1 means the native query is faster");
            File.WriteAllLines(output_path, lines);
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }
    }
}
