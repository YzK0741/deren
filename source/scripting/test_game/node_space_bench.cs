using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    // Real-host Phase 6B-2B benchmark. Build the hierarchy in host initialization; update only
    // measures after warm-up, never creates a tree or initializes a module inside a timed loop.
    internal static unsafe class node_space_bench {
        internal static string? output_path;
        internal static string? filter;
        private static bool measured;
        private static scene_tree? tree;
        private static node_id depth_1;
        private static node_id depth_8;
        private static node_id depth_32;
        private static node_id depth_128;
        private static node_id depth_1024;
        private static node_id wide_parent;
        private static node_id wide_child;
        private static node_id stale;
        private static node_id detached;
        private static node_id imported_rotation_node;
        private static node_id shear_rotation_node;
        private static asset_handle imported_asset;
        private static scene_nodes? script_nodes;
        private static context_script? script;
        private static double sink;

        private sealed class context_script : script_base {
            internal node_id node => self;

            internal void bind(ulong tree_handle, node_handle handle) {
                attach(tree_handle, handle);
            }

            internal void unbind() {
                detach();
            }
        }

        private static bool create_chain(scene_tree target, int depth, out node_id leaf) {
            leaf = default;
            var parent = default(node_id);
            var pose = transform_value.identity;
            pose.position = new vector_3(0.01f, -0.01f, 0.02f);
            pose.rotation_degrees = new vector_3(0.1f, 0.2f, 0.3f);
            for (var index = 0; index < depth; ++index) {
                if (!target.try_create_node(parent, $"Depth {depth} {index}", pose, out leaf)) {
                    return false;
                }
                parent = leaf;
            }
            return leaf.is_valid;
        }

        internal static script_status initialize(managed_api* scripts) {
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            tree = created;
            if (!create_chain(created, 1, out depth_1) ||
                !create_chain(created, 8, out depth_8) ||
                !create_chain(created, 32, out depth_32) ||
                !create_chain(created, 128, out depth_128) ||
                !create_chain(created, 1024, out depth_1024)) {
                return script_status.script_failure;
            }
            if (!created.try_create_node(default, "Wide Parent", transform_value.identity, out wide_parent)) {
                return script_status.script_failure;
            }
            var wide_pose = transform_value.identity;
            wide_pose.position = new vector_3(0.5f, 0.25f, -0.25f);
            for (var index = 0; index < 10000; ++index) {
                if (!created.try_create_node(wide_parent, "Wide " + index, wide_pose, out var node)) {
                    return script_status.script_failure;
                }
                if (index == 9999) { wide_child = node; }
            }
            if (!created.try_create_node(default, "Stale Node", transform_value.identity, out stale) ||
                !stale.try_destroy()) {
                return script_status.script_failure;
            }
            if (!created.try_create_node(default, "Script Root", transform_value.identity, out var script_root)) {
                return script_status.script_failure;
            }
            script_nodes = new scene_nodes(created, new[] { script_root });
            script = new context_script();
            var scratch_pose = transform_value.identity;
            script.bind(created.native_handle ^ 0x610000000UL, script_root.handle);
            script.nodes = script_nodes;
            var script_root_node = script.node;
            if (!script_root_node.try_create_child("Script Bench Child", scratch_pose, out var current_script_node)) {
                return script_status.script_failure;
            }
            script.unbind();
            detached = current_script_node;
            scripts->update = &update;
            scripts->stop = &stop;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status update(frame_info* frame) {
            if (measured) {
                return script_status.success;
            }
            measured = true;
            return run();
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static double elapsed_ns(long start) =>
            (Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency;

        private static (double best, double median, double min, double max, int iterations) measure(Action action) {
            const double warmup_ns = 250_000_000.0;
            const double calibration_ns = 10_000_000.0;
            const double target_round_ns = 30_000_000.0;
            const int minimum_iterations = 1_000;
            const int maximum_iterations = 8_000_000;
            var warmup_start = Stopwatch.GetTimestamp();
            while (elapsed_ns(warmup_start) < warmup_ns) {
                for (var index = 0; index < 1000; ++index) { action(); }
            }
            var calibration_start = Stopwatch.GetTimestamp();
            var calibration_iterations = 0;
            while (elapsed_ns(calibration_start) < calibration_ns) {
                for (var index = 0; index < 100; ++index) { action(); }
                calibration_iterations += 100;
            }
            var per_call = elapsed_ns(calibration_start) / calibration_iterations;
            var iterations = per_call > 0.0
                ? (int)Math.Clamp(target_round_ns / per_call, minimum_iterations, maximum_iterations)
                : maximum_iterations;
            var trials = new double[5];
            for (var trial = 0; trial < 5; ++trial) {
                var start = Stopwatch.GetTimestamp();
                for (var index = 0; index < iterations; ++index) { action(); }
                trials[trial] = elapsed_ns(start) / iterations;
            }
            Array.Sort(trials);
            return (trials[0], trials[2], trials[0], trials[4], iterations);
        }

        private static double allocated_per_call(Action action, int iterations) {
            var before = GC.GetAllocatedBytesForCurrentThread();
            for (var index = 0; index < iterations; ++index) { action(); }
            var after = GC.GetAllocatedBytesForCurrentThread();
            return (after - before) / (double)iterations;
        }

        private static script_status run() {
            var target = tree;
            if (target == null) {
                return script_status.script_failure;
            }
            if (!imported_asset.is_valid) {
                if (!asset_manager.try_load("damaged-helmet", out imported_asset) || !imported_asset.is_valid ||
                    !target.try_bind_asset(default, imported_asset, transform_value.identity, out var asset_root) ||
                    !asset_root.try_get_child_count(out var asset_child_count) || asset_child_count == 0 ||
                    !asset_root.try_get_child(0, out imported_rotation_node)) {
                    return script_status.script_failure;
                }
                var shear_source_pose = transform_value.identity;
                var shear_child_pose = transform_value.identity;
                shear_child_pose.rotation_degrees = new vector_3(0f, 0f, 45f);
                shear_child_pose.position = new vector_3(1f, 2f, 3f);
                var shear_target_pose = transform_value.identity;
                shear_target_pose.scale = new vector_3(2f, 1f, 1f);
                if (!target.try_create_node(default, "Rotation Bench Shear Source", shear_source_pose,
                                            out var shear_source) ||
                    !target.try_create_node(shear_source, "Rotation Bench Shear Child", shear_child_pose,
                                            out var shear_child) ||
                    !target.try_create_node(default, "Rotation Bench Shear Target", shear_target_pose,
                                            out var shear_target) ||
                    !shear_child.try_reparent(shear_target, true, out var reparent_status) ||
                    reparent_status != script_status.success) {
                    return script_status.script_failure;
                }
                shear_rotation_node = shear_child;
            }
            var lines = new List<string> {
                "node_space benchmark (Release; time-based warmup 250ms; 5 rounds of >=30ms each)",
                "tiered_env=" + (Environment.GetEnvironmentVariable("DOTNET_TieredCompilation") ?? "unset"),
                "runtime=" + RuntimeInformation.FrameworkDescription,
                "case,best_ns,median_ns,min_ns,max_ns,alloc_bytes,iterations",
            };
            void row(string name, Action action) {
                if (filter != null && Array.IndexOf(filter.Split(','), name) < 0) {
                    return;
                }
                var result = measure(action);
                var allocation = allocated_per_call(action, 10000);
                lines.Add(string.Create(CultureInfo.InvariantCulture,
                    $"{name},{result.best:F2},{result.median:F2},{result.min:F2},{result.max:F2},{allocation:F3},{result.iterations}"));
            }
            void parent_native(string name, node_id node) {
                row(name, () => {
                    node_handle parent_handle = default;
                    sink += (double)(int)node_transform_api.read_parent(target.native_handle, node.handle, &parent_handle);
                    sink += parent_handle.value & 1;
                });
            }
            void parent_csharp(string name, node_id node) {
                row(name, () => {
                    if (node.try_get_parent(out var parent, out var status)) {
                        sink += parent.is_valid ? 1 : 0;
                    }
                    sink += (int)status;
                });
            }
            parent_native("parent_native_depth_1", depth_1);
            parent_native("parent_native_depth_8", depth_8);
            parent_native("parent_native_depth_32", depth_32);
            parent_native("parent_native_depth_128", depth_128);
            parent_native("parent_native_depth_1024", depth_1024);
            parent_native("parent_native_wide_10000", wide_child);
            parent_native("parent_native_stale", stale);
            parent_csharp("parent_csharp_depth_1", depth_1);
            parent_csharp("parent_csharp_depth_8", depth_8);
            parent_csharp("parent_csharp_depth_32", depth_32);
            parent_csharp("parent_csharp_depth_128", depth_128);
            parent_csharp("parent_csharp_depth_1024", depth_1024);
            parent_csharp("parent_csharp_wide_10000", wide_child);
            parent_csharp("parent_csharp_stale", stale);

            void world_bounds(string name, node_id node) {
                row(name, () => {
                    var status = target.query_node_space(node, out var world, out _);
                    sink += (int)status;
                    sink += world.M11 + world.M22 + world.M33 + world.M44;
                });
            }
            void world_new(string name, node_id node) {
                row(name, () => {
                    if (node.try_get_world_matrix(out var world, out var status)) {
                        sink += world.m00 + world.m11 + world.m22 + world.m33;
                    }
                    sink += (int)status;
                });
            }
            world_bounds("world_bounds_space_depth_1", depth_1);
            world_bounds("world_bounds_space_depth_8", depth_8);
            world_bounds("world_bounds_space_depth_32", depth_32);
            world_bounds("world_bounds_space_depth_128", depth_128);
            world_new("world_node_transform_depth_1", depth_1);
            world_new("world_node_transform_depth_8", depth_8);
            world_new("world_node_transform_depth_32", depth_32);
            world_new("world_node_transform_depth_128", depth_128);
            void world_native_new(string name, node_id node) {
                row(name, () => {
                    var value = new matrix_4x4();
                    var status = node_transform_api.read_world_matrix(target.native_handle, node.handle,
                                                                      (float*)&value);
                    sink += (int)status;
                    sink += value.m00 + value.m11 + value.m22 + value.m33;
                });
            }
            world_native_new("world_native_node_transform_depth_1", depth_1);
            world_native_new("world_native_node_transform_depth_8", depth_8);
            world_native_new("world_native_node_transform_depth_32", depth_32);
            world_native_new("world_native_node_transform_depth_128", depth_128);

            row("local_matrix", () => {
                if (depth_32.try_get_local_matrix(out var matrix, out var status)) {
                    sink += matrix.m00 + matrix.m11 + matrix.m22 + matrix.m33;
                }
                sink += (int)status;
            });
            row("world_position", () => {
                if (depth_32.try_get_world_position(out var position, out var status)) {
                    sink += position.x + position.y + position.z;
                }
                sink += (int)status;
            });
            row("world_matrix", () => {
                if (depth_32.try_get_world_matrix(out var matrix, out var status)) {
                    sink += matrix.m00 + matrix.m11 + matrix.m22 + matrix.m33;
                }
                sink += (int)status;
            });
            row("world_to_local_matrix", () => {
                if (depth_32.try_get_world_to_local_matrix(out var matrix, out var status)) {
                    sink += matrix.m00 + matrix.m11 + matrix.m22 + matrix.m33;
                }
                sink += (int)status;
            });
            row("world_matrix_fallback_old_space", () => {
                var status = target.query_node_space(depth_32, out var world, out _);
                sink += (int)status;
                sink += world.M11 + world.M22 + world.M33 + world.M44;
            });
            row("invalid_node", () => {
                sink += (int)(stale.try_get_world_matrix(out _, out var status) ? script_status.success : status);
            });
            row("detached_context", () => {
                sink += (int)(detached.try_get_world_matrix(out _, out var status) ? script_status.success : status);
            });

            row("get_local_position_native", () => {
                var position = default(vector_3);
                sink += (int)node_transform_api.read_local_position(target.native_handle, depth_32.handle, &position);
                sink += position.x + position.y + position.z;
            });
            row("get_local_position_csharp", () => {
                if (depth_32.try_get_local_position(out var position, out var status)) {
                    sink += position.x + position.y + position.z;
                }
                sink += (int)status;
            });
            row("get_local_position_managed", () => {
                if (depth_32.try_get_local_matrix(out var matrix, out var status)) {
                    sink += matrix.m30 + matrix.m31 + matrix.m32;
                }
                sink += (int)status;
            });
            var local_unchanged = default(vector_3);
            depth_32.try_get_local_position(out local_unchanged);
            row("set_local_position_csharp_unchanged", () => {
                sink += depth_32.try_set_local_position(local_unchanged, out var status) ? 1 : 0;
                sink += (int)status;
            });
            var local_toggle = 0;
            var local_target_a = new vector_3(1f, 2f, 3f);
            var local_target_b = new vector_3(2f, 3f, 4f);
            row("set_local_position_native_changed", () => {
                var value = (local_toggle++ & 1) == 0 ? local_target_a : local_target_b;
                sink += (int)node_transform_api.write_local_position(target.native_handle, depth_32.handle, &value);
            });
            row("set_local_position_csharp_changed", () => {
                var value = (local_toggle++ & 1) == 0 ? local_target_a : local_target_b;
                sink += depth_32.try_set_local_position(value, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("set_local_position_managed_old_path", () => {
                if (depth_32.try_get_transform(out var pose, out var get_status)) {
                    pose.position = (local_toggle++ & 1) == 0 ? local_target_a : local_target_b;
                    if (depth_32.try_set_transform(pose, out var set_status)) {
                        sink += pose.position.x;
                    }
                    sink += (int)set_status;
                } else {
                    sink += (int)get_status;
                }
            });

            var depths = new[] { depth_1, depth_8, depth_32, depth_128 };
            var depth_names = new[] { "1", "8", "32", "128" };
            for (var index = 0; index < depths.Length; ++index) {
                var node = depths[index];
                var name = depth_names[index];
                row("get_world_position_native_depth_" + name, () => {
                    var position = default(vector_3);
                    sink += (int)node_transform_api.read_world_position(target.native_handle, node.handle,
                                                                        (float*)&position);
                    sink += position.x + position.y + position.z;
                });
                row("get_world_position_csharp_depth_" + name, () => {
                    if (node.try_get_world_position(out var position, out var status)) {
                        sink += position.x + position.y + position.z;
                    }
                    sink += (int)status;
                });
                row("get_world_position_managed_depth_" + name, () => {
                    if (node.try_get_world_matrix(out var matrix, out var status)) {
                        sink += matrix.m30 + matrix.m31 + matrix.m32;
                    }
                    sink += (int)status;
                });
                var toggle = index * 2;
                var target_a = new vector_3(1f + index, 2f + index, 3f + index);
                var target_b = new vector_3(2f + index, 3f + index, 4f + index);
                row("set_world_position_native_depth_" + name, () => {
                    var value = (toggle++ & 1) == 0 ? target_a : target_b;
                    sink += (int)node_transform_api.write_world_position(target.native_handle, node.handle, &value);
                });
                row("set_world_position_csharp_depth_" + name, () => {
                    var value = (toggle++ & 1) == 0 ? target_a : target_b;
                    sink += node.try_set_world_position(value, out var status) ? 1 : 0;
                    sink += (int)status;
                });
            }
            var world_unchanged = default(vector_3);
            depth_32.try_get_world_position(out world_unchanged);
            row("set_world_position_csharp_unchanged", () => {
                sink += depth_32.try_set_world_position(world_unchanged, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("set_world_position_native_unchanged", () => {
                var value = world_unchanged;
                sink += (int)node_transform_api.write_world_position(target.native_handle, depth_32.handle, &value);
            });

            for (var index = 0; index < depths.Length; ++index) {
                var node = depths[index];
                var name = depth_names[index];
                row("get_local_rotation_native_depth_" + name, () => {
                    var rotation = default(quaternion);
                    sink += (int)node_transform_api.read_local_rotation(target.native_handle, node.handle,
                                                                        (float*)&rotation);
                    sink += rotation.x + rotation.y + rotation.z + rotation.w;
                });
                row("get_local_rotation_csharp_depth_" + name, () => {
                    if (node.try_get_local_rotation(out var rotation, out var status)) {
                        sink += rotation.x + rotation.y + rotation.z + rotation.w;
                    }
                    sink += (int)status;
                });
                row("get_world_rotation_native_depth_" + name, () => {
                    var rotation = default(quaternion);
                    sink += (int)node_transform_api.read_world_rotation(target.native_handle, node.handle,
                                                                        (float*)&rotation);
                    sink += rotation.x + rotation.y + rotation.z + rotation.w;
                });
                row("get_world_rotation_csharp_depth_" + name, () => {
                    if (node.try_get_world_rotation(out var rotation, out var status)) {
                        sink += rotation.x + rotation.y + rotation.z + rotation.w;
                    }
                    sink += (int)status;
                });
                row("get_world_rotation_managed_depth_" + name, () => {
                    var result = quaternion.identity;
                    var current = node;
                    var depth = 0;
                    while (current.is_valid) {
                        if (!current.try_get_local_rotation(out var local, out _) ||
                            !current.try_get_parent(out var parent, out _)) {
                            break;
                        }
                        result = local * result;
                        current = parent;
                        if (++depth > 512) { break; }
                    }
                    sink += result.x + result.y + result.z + result.w;
                });
                var rotation_toggle = index;
                var rotation_a = quaternion.euler(10f + index, 20f, 30f);
                var rotation_b = quaternion.euler(-10f - index, -20f, -30f);
                row("set_local_rotation_native_depth_" + name, () => {
                    var value = (rotation_toggle++ & 1) == 0 ? rotation_a : rotation_b;
                    sink += (int)node_transform_api.write_local_rotation(target.native_handle, node.handle,
                                                                        (float*)&value);
                });
                row("set_local_rotation_csharp_depth_" + name, () => {
                    var value = (rotation_toggle++ & 1) == 0 ? rotation_a : rotation_b;
                    sink += node.try_set_local_rotation(value, out var status) ? 1 : 0;
                    sink += (int)status;
                });
                row("set_world_rotation_native_depth_" + name, () => {
                    var value = (rotation_toggle++ & 1) == 0 ? rotation_a : rotation_b;
                    sink += (int)node_transform_api.write_world_rotation(target.native_handle, node.handle,
                                                                        (float*)&value);
                });
                row("set_world_rotation_csharp_depth_" + name, () => {
                    var value = (rotation_toggle++ & 1) == 0 ? rotation_a : rotation_b;
                    sink += node.try_set_world_rotation(value, out var status) ? 1 : 0;
                    sink += (int)status;
                });
                if (index == 2) {
                    depth_32.try_get_local_rotation(out var rotation_local_unchanged);
                    depth_32.try_get_world_rotation(out var rotation_world_unchanged);
                    row("set_local_rotation_csharp_unchanged", () => {
                        sink += depth_32.try_set_local_rotation(rotation_local_unchanged, out var status) ? 1 : 0;
                        sink += (int)status;
                    });
                    row("set_world_rotation_csharp_unchanged", () => {
                        sink += depth_32.try_set_world_rotation(rotation_world_unchanged, out var status) ? 1 : 0;
                        sink += (int)status;
                    });
                    row("set_local_rotation_native_unchanged", () => {
                        var value = rotation_local_unchanged;
                        sink += (int)node_transform_api.write_local_rotation(target.native_handle, depth_32.handle,
                                                                            (float*)&value);
                    });
                    row("set_world_rotation_native_unchanged", () => {
                        var value = rotation_world_unchanged;
                        sink += (int)node_transform_api.write_world_rotation(target.native_handle, depth_32.handle,
                                                                            (float*)&value);
                    });
                }
            }
            row("get_local_rotation_matrix_imported", () => {
                if (imported_rotation_node.try_get_local_rotation(out var rotation, out var status)) {
                    sink += rotation.x + rotation.y + rotation.z + rotation.w;
                }
                sink += (int)status;
            });
            row("get_world_rotation_matrix_imported", () => {
                if (imported_rotation_node.try_get_world_rotation(out var rotation, out var status)) {
                    sink += rotation.x + rotation.y + rotation.z + rotation.w;
                }
                sink += (int)status;
            });
            row("set_local_rotation_readonly_imported", () => {
                sink += imported_rotation_node.try_set_local_rotation(quaternion.identity, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("get_local_rotation_shear_rejected", () => {
                sink += shear_rotation_node.try_get_local_rotation(out _, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("get_world_rotation_shear_rejected", () => {
                sink += shear_rotation_node.try_get_world_rotation(out _, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("set_local_rotation_shear_rejected", () => {
                sink += shear_rotation_node.try_set_local_rotation(quaternion.identity, out var status) ? 1 : 0;
                sink += (int)status;
            });
            row("set_world_rotation_shear_rejected", () => {
                sink += shear_rotation_node.try_set_world_rotation(quaternion.identity, out var status) ? 1 : 0;
                sink += (int)status;
            });

            lines.Add("notes: parent_native calls node_transform_api.read_parent directly; parent_csharp calls node_id.try_get_parent. world_bounds_space calls scene_tree.query_node_space (the legacy node_bounds.space path); world_node_transform calls node_id.try_get_world_matrix. world_matrix_fallback_old_space is the old-space proxy on this new host; real fallback requires an old host. Position native rows call node_transform_api directly; csharp rows call node_id; managed rows compose public reads or the old try_get_transform/try_set_transform path. changed setters alternate targets and trigger scene_transforms_changed; unchanged setters should not notify.");
            lines.Add("sink=" + sink.ToString("F0", CultureInfo.InvariantCulture));
            var text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
            if (output_path != null) {
                File.WriteAllText(output_path, text);
            }
            return script_status.success;
        }
    }
}
