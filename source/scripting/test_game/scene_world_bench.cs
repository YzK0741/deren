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

#pragma warning disable CS0649 // The host populates the table behind this layout.
        private struct node_bounds_direct_api {
            public delegate* unmanaged<ulong, node_handle, vector_3*, float*, script_status> query;
            public delegate* unmanaged<ulong, vector_3*, vector_3*, node_handle*, script_status> pick;
            public delegate* unmanaged<ulong, node_handle, float*, float*, script_status> space;
        }
#pragma warning restore CS0649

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

        private static script_status run() {
            if (output_path == null || tree == null) {
                return script_status.invalid_argument;
            }
            var active = tree;
            var lines = new List<string> {
                "scene world matrix benchmark (ns per call, best of 5; median of 5 trials)",
                "depth  native_best  native_median  managed_best  managed_median  speedup(best)  match",
            };
            var sink = 0.0;
            foreach (var depth in new[] { 1, 8, 32 }) {
                var ids = new List<node_id>();
                var parents = new Dictionary<node_id, node_id>();
                var parent = default(node_id);
                for (var i = 0; i <= depth; ++i) {
                    // Distinct per-level transforms keep multiplication order observable in the
                    // native-vs-managed match check; one repeated pose would hide an inverse order.
                    var pose = new transform_value {
                        position = new vector_3 { x = 0.25f + i * 0.125f, y = 0.5f - i * 0.0625f,
                                                  z = 0.75f + i * 0.03125f },
                        rotation_degrees = new vector_3 { x = 10.0f + i * 3.0f, y = 20.0f - i * 2.0f,
                                                          z = 30.0f + i * 5.0f },
                        scale = new vector_3 { x = 1.1f + i * 0.01f, y = 0.9f + i * 0.005f,
                                               z = 1.0f - i * 0.002f },
                    };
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
                var (native_best, native_median) = measure(() => {
                    if (active.query_node_space(target, out var w, out var p) == script_status.success) {
                        sink += w.M11 + p.M11;
                    }
                }, iterations);
                var (managed_best, managed_median) = measure(() => {
                    if (managed_world(active, target, parents, out var w, out var p)) {
                        sink += w.M11 + p.M11;
                    }
                }, iterations);
                lines.Add($"{depth,5} {native_best,12:F1} {native_median,14:F1} {managed_best,12:F1} {managed_median,14:F1} {managed_best / native_best,8:F2}x {(match ? "yes" : "NO")}");
            }
            if (!double.IsFinite(sink)) {
                lines.Add("benchmark sink is not finite");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            lines.Add("speedup(best) is managed_best / native_best (native timed before managed); >1 means native is faster");
            lines.Add("abi benchmark (ns per call, best / median of 5 trials)");
            lines.Add("case  best_ns  median_ns");
            var core = managed_bootstrap.core;
            var api = &core;
            var sink_u64 = 0UL;
            var (get_module_best, get_module_median) = measure(() => {
                void* table = null;
                uint size = 0;
                if (api->get_module((uint)native_module.scene, &table, &size) == script_status.success) {
                    sink_u64 += size;
                }
            }, 20000);
            lines.Add($"{"get_module",-22} {get_module_best,10:F1} {get_module_median,11:F1}");
            var (scene_resolve_best, scene_resolve_median) = measure(() => {
                if (scene_api.initialize(api) == script_status.success) {
                    sink_u64 += 1;
                }
            }, 2000);
            lines.Add($"{"resolve scene",-22} {scene_resolve_best,10:F1} {scene_resolve_median,11:F1}");
            var (collision_resolve_best, collision_resolve_median) = measure(() => {
                if (collision_api.initialize(api) == script_status.success) {
                    sink_u64 += 1;
                }
            }, 5000);
            lines.Add($"{"resolve collision",-22} {collision_resolve_best,10:F1} {collision_resolve_median,11:F1}");
            var transform_pose = new transform_value {
                position = new vector_3 { x = 0.25f, y = 0.5f, z = 0.75f },
                rotation_degrees = new vector_3 { x = 10.0f, y = 20.0f, z = 30.0f },
                scale = new vector_3 { x = 1.0f, y = 1.0f, z = 1.0f },
            };
            if (!active.try_create_node(default, "transform-bench", transform_pose, out var transform_node)) {
                lines.Add("transform-bench create failed");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            var (get_transform_best, get_transform_median) = measure(() => {
                if (active.try_get_transform(transform_node, out var value)) {
                    sink += value.position.x;
                }
            }, 20000);
            lines.Add($"{"try_get_transform",-22} {get_transform_best,10:F1} {get_transform_median,11:F1}");
            var (set_transform_best, set_transform_median) = measure(() => {
                if (active.try_set_transform(transform_node, transform_pose)) {
                    sink += 1.0;
                }
            }, 20000);
            lines.Add($"{"try_set_transform",-22} {set_transform_best,10:F1} {set_transform_median,11:F1}");
            if (sink_u64 == 0 || !double.IsFinite(sink)) {
                lines.Add("abi benchmark sink failed");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            lines.Add("node_bounds layer benchmark (ns per call, best / median of 5 trials)");
            lines.Add("case  best_ns  median_ns");
            var (bounds_get_best, bounds_get_median) = measure(() => {
                void* table = null;
                uint size = 0;
                if (api->get_module((uint)native_module.node_bounds, &table, &size) == script_status.success) {
                    sink_u64 += size;
                }
            }, 20000);
            lines.Add($"{"get_module(node_bounds)",-28} {bounds_get_best,10:F1} {bounds_get_median,11:F1}");
            var (bounds_resolve_best, bounds_resolve_median) = measure(() => {
                if (native_module_resolver.resolve(api, native_module.node_bounds, (uint)sizeof(nint), out var table,
                                                   out var size) == script_status.success) {
                    sink_u64 += size;
                }
            }, 20000);
            lines.Add($"{"resolve(node_bounds)",-28} {bounds_resolve_best,10:F1} {bounds_resolve_median,11:F1}");
            var bounds_status = native_module_resolver.resolve(api, native_module.node_bounds, (uint)sizeof(nint),
                                                               out var bounds_table, out var bounds_size);
            if (bounds_status != script_status.success || bounds_table == null ||
                bounds_size < (uint)sizeof(node_bounds_direct_api) ||
                (bounds_size % (uint)sizeof(nint)) != 0) {
                lines.Add($"node_bounds resolve failed ({bounds_status})");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            var bounds = (node_bounds_direct_api*)bounds_table;
            if (bounds->space == null) {
                lines.Add("node_bounds space entry is missing");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            ulong raw_tree = 0;
            if (scene_api.active_tree(&raw_tree) != script_status.success || raw_tree == 0) {
                lines.Add("node_bounds layer active tree lookup failed");
                File.WriteAllLines(output_path, lines);
                return script_status.script_failure;
            }
            var raw_pose = new transform_value { scale = new vector_3 { x = 1.0f, y = 1.0f, z = 1.0f } };
            var raw_nodes = stackalloc node_handle[33];
            var raw_parent = default(node_handle);
            for (var i = 0; i <= 32; ++i) {
                if (scene_api.create_tree_node(raw_tree, raw_parent, default(utf8_view), &raw_pose, &raw_nodes[i]) !=
                        script_status.success || raw_nodes[i].value == 0) {
                    lines.Add("node_bounds layer node create failed");
                    File.WriteAllLines(output_path, lines);
                    return script_status.script_failure;
                }
                raw_parent = raw_nodes[i];
            }
            var space_tree = raw_tree;
            foreach (var depth in new[] { 1, 8, 32 }) {
                var target = raw_nodes[depth];
                var iterations = depth == 1 ? 100000 : depth == 8 ? 20000 : 4000;
                var space = bounds->space;
                var (space_best, space_median) = measure(() => {
                    Matrix4x4 world = default;
                    Matrix4x4 parent = default;
                    if (space(space_tree, target, (float*)&world, (float*)&parent) == script_status.success) {
                        sink += world.M11 + parent.M11;
                    }
                }, iterations);
                lines.Add($"{"direct space depth-" + depth,-28} {space_best,10:F1} {space_median,11:F1}");
            }
            File.WriteAllLines(output_path, lines);
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }
    }
}
