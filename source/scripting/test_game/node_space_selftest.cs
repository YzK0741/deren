using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    // Real-host integration check for Phase 6B-2B node hierarchy and world matrix queries.
    internal static unsafe class node_space_selftest {
        internal static bool requested;
        private static bool checked_once;
        private static scene_tree? main_tree;
        private static scene_tree? other_tree;
        private static node_id foreign;

        private sealed class context_script : script_base {
            internal node_id node => self;

            internal void bind(ulong tree, node_handle handle) {
                attach(tree, handle);
            }

            internal void unbind() {
                detach();
            }
        }

        internal static script_status initialize(managed_api* scripts) {
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            main_tree = created;
            if (!scene_tree.try_create(out var created_b) || created_b == null ||
                !created_b.try_create_node(default, "Other Tree Root", transform_value.identity, out foreign)) {
                return script_status.script_failure;
            }
            other_tree = created_b;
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
            return run();
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static script_status fail(string message) {
            host_logger.write("Game: node space selftest: " + message);
            return script_status.script_failure;
        }

        private static bool close(matrix_4x4 actual, matrix_4x4 expected, float tolerance = 5e-4f) {
            for (var row = 0; row < 4; ++row) {
                for (var column = 0; column < 4; ++column) {
                    var a = actual[row, column];
                    var b = expected[row, column];
                    var scale = MathF.Max(1f, MathF.Max(MathF.Abs(a), MathF.Abs(b)));
                    if (MathF.Abs(a - b) > tolerance * scale) {
                        return false;
                    }
                }
            }
            return true;
        }

        private static bool close(vector_3 actual, float x, float y, float z, float tolerance = 5e-4f) {
            var scale = MathF.Max(1f, MathF.Max(MathF.Abs(x), MathF.Max(MathF.Abs(y), MathF.Abs(z))));
            return MathF.Abs(actual.x - x) <= tolerance * scale &&
                   MathF.Abs(actual.y - y) <= tolerance * scale &&
                   MathF.Abs(actual.z - z) <= tolerance * scale;
        }

        private static matrix_4x4 from_sn(Matrix4x4 value) => new(
            value.M11, value.M12, value.M13, value.M14,
            value.M21, value.M22, value.M23, value.M24,
            value.M31, value.M32, value.M33, value.M34,
            value.M41, value.M42, value.M43, value.M44);

        private static transform_value random_pose(Random random) {
            var pose = transform_value.identity;
            pose.position = new vector_3(
                (float)(random.NextDouble() * 4.0 - 2.0),
                (float)(random.NextDouble() * 4.0 - 2.0),
                (float)(random.NextDouble() * 4.0 - 2.0));
            pose.rotation_degrees = new vector_3(
                (float)(random.NextDouble() * 360.0 - 180.0),
                (float)(random.NextDouble() * 360.0 - 180.0),
                (float)(random.NextDouble() * 360.0 - 180.0));
            pose.scale = new vector_3(
                (random.Next(2) == 0 ? -1f : 1f) * (0.25f + (float)random.NextDouble() * 1.75f),
                (random.Next(2) == 0 ? -1f : 1f) * (0.25f + (float)random.NextDouble() * 1.75f),
                (random.Next(2) == 0 ? -1f : 1f) * (0.25f + (float)random.NextDouble() * 1.75f));
            return pose;
        }

        private static bool check_parent(scene_tree tree, node_id node, node_id expected, string label) {
            if (!node.try_get_parent(out var parent, out var status) || status != script_status.success) {
                return false;
            }
            if (expected.is_valid) {
                if (parent.handle.value != expected.handle.value || parent.tree_handle != tree.native_handle ||
                    parent.script_scene_id != expected.script_scene_id || !parent.is_alive()) {
                    return false;
                }
            } else if (parent.is_valid || parent.handle.value != 0) {
                return false;
            }
            return true;
        }

        private static script_status run() {
            var tree = main_tree;
            var tree_b = other_tree;
            if (tree == null || tree_b == null) {
                return fail("tree setup failed");
            }
            var pose = transform_value.identity;
            if (!tree.try_create_node(default, "Space Root", pose, out var root) ||
                !tree.try_create_node(root, "Space Child", pose, out var child) ||
                !tree.try_create_node(child, "Space Grandchild", pose, out var grandchild) ||
                !tree.try_create_node(root, "Space Branch", pose, out var branch)) {
                return fail("node creation failed");
            }
            if (!check_parent(tree, root, default, "root parent") ||
                !check_parent(tree, child, root, "child parent") ||
                !check_parent(tree, grandchild, child, "grandchild parent")) {
                return fail("parent query hierarchy failed");
            }
            if (!root.try_get_parent(out var root_parent, out var root_parent_status) ||
                root_parent_status != script_status.success || root_parent.is_valid ||
                !child.try_get_parent(out var child_parent, out var child_parent_status) ||
                child_parent_status != script_status.success || !child_parent.try_get_name(out var child_parent_name) ||
                child_parent_name != "Space Root") {
                return fail("parent context propagation failed");
            }

            var default_node = default(node_id);
            if (default_node.try_get_parent(out _, out var default_parent_status) ||
                default_parent_status != script_status.invalid_node ||
                default_node.try_get_local_matrix(out _, out var default_local_status) ||
                default_local_status != script_status.invalid_node ||
                default_node.try_get_world_matrix(out _, out var default_world_status) ||
                default_world_status != script_status.invalid_node ||
                default_node.try_get_world_position(out _, out var default_position_status) ||
                default_position_status != script_status.invalid_node ||
                default_node.try_get_world_to_local_matrix(out _, out var default_inverse_status) ||
                default_inverse_status != script_status.invalid_node) {
                return fail("default node entered a query");
            }

            // Matrix correctness across primitive and composed poses.
            var poses = new[] {
                transform_value.identity,
                new transform_value {
                    scale = new vector_3(1f, 1f, 1f), position = new vector_3(2f, -3f, 4f),
                    rotation_degrees = vector_3.zero },
                new transform_value {
                    scale = new vector_3(1f, 1f, 1f), position = new vector_3(1f, 2f, -1f),
                    rotation_degrees = new vector_3(20f, -35f, 47f) },
                new transform_value {
                    scale = new vector_3(2f, 2f, 2f), position = new vector_3(-1f, 0.5f, 3f),
                    rotation_degrees = new vector_3(-15f, 25f, 61f) },
                new transform_value {
                    scale = new vector_3(2.5f, 0.75f, 1.25f), position = new vector_3(3f, 1f, -2f),
                    rotation_degrees = new vector_3(33f, -17f, 48f) },
                new transform_value {
                    scale = new vector_3(-2f, 1.5f, -0.5f), position = new vector_3(0.25f, -1.5f, 2f),
                    rotation_degrees = new vector_3(70f, 10f, -30f) }
            };
            for (var index = 0; index < poses.Length; ++index) {
                if (!tree.try_create_node(default, "Pose " + index, poses[index], out var node) ||
                    !node.try_get_local_matrix(out var local, out var local_status) ||
                    local_status != script_status.success || !close(local, poses[index].matrix) ||
                    !node.try_get_world_matrix(out var world, out var world_status) ||
                    world_status != script_status.success || !close(world, local) ||
                    !node.try_get_world_position(out var position, out var position_status) ||
                    position_status != script_status.success ||
                    !close(position, world.m30, world.m31, world.m32)) {
                    return fail($"pose matrix query failed {index}");
                }
            }
            if (!tree.try_create_node(root, "Composed", new transform_value {
                    scale = new vector_3(1.2f, -0.8f, 1.5f), position = new vector_3(0.5f, 2f, -0.25f),
                    rotation_degrees = new vector_3(15f, 40f, -20f) }, out var composed) ||
                !composed.try_get_world_matrix(out var composed_world, out var composed_status) ||
                composed_status != script_status.success ||
                !composed.try_get_local_matrix(out var composed_local, out _) ||
                !composed.try_get_parent(out var composed_parent, out _) ||
                !composed_parent.try_get_world_matrix(out var parent_world, out _) ||
                !close(composed_world, composed_local * parent_world) ||
                tree.query_node_space(composed, out var space_world, out _) != script_status.success ||
                !close(composed_world, from_sn(space_world)) ||
                !composed.try_get_world_position(out var composed_position, out _) ||
                !close(composed_position, composed_world.m30, composed_world.m31, composed_world.m32)) {
                return fail("parent/local/world composition or node_bounds compatibility failed");
            }
            if (!composed.try_get_world_to_local_matrix(out var composed_inverse, out var inverse_status) ||
                inverse_status != script_status.success || !close(composed_inverse * composed_world, matrix_4x4.identity) ||
                !close(composed_world * composed_inverse, matrix_4x4.identity)) {
                return fail("world-to-local inverse failed");
            }
            var singular_pose = transform_value.identity;
            singular_pose.scale = new vector_3(float.Epsilon, 1f, 1f);
            var singular = default(node_id);
            var singular_world_status = script_status.success;
            var singular_world = matrix_4x4.identity;
            var singular_inverse = matrix_4x4.identity;
            var singular_inverse_status = script_status.success;
            if (!tree.try_create_node(default, "Singular", singular_pose, out singular) ||
                !singular.try_get_world_matrix(out singular_world, out singular_world_status) ||
                singular_world_status != script_status.success ||
                singular.try_get_world_to_local_matrix(out singular_inverse, out singular_inverse_status) ||
                singular_inverse_status != script_status.invalid_argument ||
                singular_inverse != matrix_4x4.zero) {
                return fail($"singular world-to-local failure contract failed world={singular_world_status} inverse={singular_inverse_status} zero={(singular_inverse == matrix_4x4.zero)} w00={singular_world.m00} w11={singular_world.m11} w22={singular_world.m22} i00={singular_inverse.m00} i11={singular_inverse.m11}");
            }

            // A nonuniform parent and rotated child produce an actual sheared world matrix.
            var shear_parent_pose = transform_value.identity;
            shear_parent_pose.scale = new vector_3(2f, 1f, 1f);
            var shear_child_pose = transform_value.identity;
            shear_child_pose.rotation_degrees = new vector_3(0f, 0f, 45f);
            shear_child_pose.position = new vector_3(1f, 0f, 0f);
            if (!tree.try_create_node(default, "Shear Parent", shear_parent_pose, out var shear_parent) ||
                !tree.try_create_node(shear_parent, "Shear Child", shear_child_pose, out var shear_child) ||
                !shear_child.try_get_world_matrix(out var shear_world, out var shear_status) ||
                shear_status != script_status.success ||
                !shear_child.try_get_local_matrix(out var shear_local, out _) ||
                !shear_parent.try_get_world_matrix(out var shear_parent_world, out _) ||
                !close(shear_world, shear_local * shear_parent_world) ||
                shear_world.try_decompose(out _, out _, out _) ||
                tree.query_node_space(shear_child, out var shear_space, out _) != script_status.success ||
                !close(shear_world, from_sn(shear_space))) {
                return fail("sheared world matrix preservation failed");
            }

            // Reparent, move to root, parent destruction, and cross-scene checks.
            if (!tree.try_create_node(default, "Reparent A", transform_value.identity, out var reparent_a) ||
                !tree.try_create_node(default, "Reparent B", new transform_value {
                    scale = new vector_3(1.7f, 0.6f, 1.2f), position = new vector_3(-2f, 1f, 0.5f),
                    rotation_degrees = new vector_3(25f, -30f, 10f) }, out var reparent_b) ||
                !tree.try_create_node(reparent_a, "Reparent Child", new transform_value {
                    scale = new vector_3(0.8f, 1.4f, 1f), position = new vector_3(1f, 2f, 3f),
                    rotation_degrees = new vector_3(10f, 20f, 35f) }, out var reparent_child) ||
                !reparent_child.try_get_world_matrix(out var before_reparent, out _) ||
                !reparent_child.try_reparent(reparent_b, true, out var reparent_status) ||
                reparent_status != script_status.success || !check_parent(tree, reparent_child, reparent_b, "reparented parent") ||
                !reparent_child.try_get_world_matrix(out var after_reparent, out _) ||
                !close(before_reparent, after_reparent) ||
                !reparent_child.try_get_parent(out var reparent_parent, out _) ||
                !reparent_parent.try_get_world_matrix(out var reparent_parent_world, out _) ||
                !reparent_child.try_get_local_matrix(out var reparent_local, out _) ||
                !close(after_reparent, reparent_local * reparent_parent_world)) {
                return fail("reparent keep-world failed");
            }
            if (!reparent_child.try_reparent(default, true, out var root_reparent_status) ||
                root_reparent_status != script_status.success || !check_parent(tree, reparent_child, default, "move to root") ||
                !reparent_child.try_get_world_matrix(out var after_root_reparent, out _) ||
                !close(after_reparent, after_root_reparent)) {
                return fail("move to root keep-world failed");
            }
            if (!tree.try_create_node(default, "Doomed Parent", transform_value.identity, out var doomed_parent) ||
                !tree.try_create_node(doomed_parent, "Doomed Child", transform_value.identity, out var doomed_child) ||
                !doomed_parent.try_destroy() || doomed_child.is_alive() ||
                doomed_child.try_get_parent(out _, out var doomed_parent_status) ||
                doomed_parent_status != script_status.invalid_node ||
                !check_parent(tree, child, root, "parent after destruction")) {
                return fail("parent destruction invalidation failed");
            }
            if (!foreign.try_get_parent(out var foreign_parent, out var foreign_parent_status) ||
                foreign_parent_status != script_status.success || foreign_parent.is_valid ||
                child.try_reparent(foreign, true) || !check_parent(tree, child, root, "cross-scene parent unchanged")) {
                return fail("cross-scene parent behavior failed");
            }

            // Imported asset root and an internal imported node.
            if (!asset_manager.try_load("damaged-helmet", out var asset) || !asset.is_valid) {
                return fail("asset load failed");
            }
            try {
                var asset_pose = transform_value.identity;
                asset_pose.position = new vector_3(4f, 0f, -3f);
                asset_pose.rotation_degrees = new vector_3(5f, 30f, -10f);
                if (!tree.try_bind_asset(default, asset, asset_pose, out var asset_root) || !asset_root.is_alive() ||
                    !check_parent(tree, asset_root, default, "asset root parent") ||
                    !asset_root.try_get_local_matrix(out var asset_local, out _) ||
                    !asset_root.try_get_world_matrix(out var asset_world, out _) ||
                    !close(asset_world, asset_local) ||
                    !asset_root.try_get_child_count(out var asset_child_count)) {
                    return fail("asset root queries failed");
                }
                if (asset_child_count > 0) {
                    if (!asset_root.try_get_child(0, out var asset_child) ||
                        !asset_child.try_get_parent(out var asset_parent, out var asset_parent_status) ||
                        asset_parent_status != script_status.success || !asset_parent.is_valid ||
                        asset_parent.handle.value != asset_root.handle.value ||
                        !asset_parent.try_get_name(out _) ||
                        !asset_parent.try_get_world_position(out _) ||
                        !asset_child.try_get_local_matrix(out _) ||
                        !asset_child.try_get_world_matrix(out _)) {
                        return fail("imported internal node queries failed");
                    }
                }
            } finally {
                asset_manager.release(asset);
            }

            // Script-managed context: parent propagation and detach/reattach invalidation.
            var nodes = new scene_nodes(tree, new[] { root });
            try {
                var script = new context_script();
                var scene_id = tree.native_handle ^ 0x510000000UL;
                script.bind(scene_id, root.handle);
                script.nodes = nodes;
                var script_root = script.node;
                if (!script_root.is_alive() || script.scene_id != scene_id ||
                    script.scene_id == tree.native_handle || script_root.tree_handle != tree.native_handle ||
                    !check_parent(tree, script_root, default, "script root parent") ||
                    !script_root.try_create_child("Script Space Child", pose, out var script_child) ||
                    !script_child.try_get_parent(out var script_parent, out var script_parent_status) ||
                    script_parent_status != script_status.success || !script_parent.is_valid ||
                    script_parent.handle.value != script_root.handle.value ||
                    script_parent.script_scene_id != scene_id ||
                    script_parent.tree_handle != tree.native_handle ||
                    !script_parent.try_get_name(out var script_parent_name) || script_parent_name != "Space Root" ||
                    !script_parent.try_get_world_position(out _) ||
                    !script_root.try_get_world_to_local_matrix(out _, out _)) {
                    return fail("script parent context propagation failed");
                }
                script.unbind();
                if (script_root.try_get_parent(out _, out var detached_parent_status) ||
                    detached_parent_status != script_status.invalid_node ||
                    script_child.try_get_world_matrix(out _, out var detached_world_status) ||
                    detached_world_status != script_status.invalid_node) {
                    return fail("detached script node queried nodes");
                }
                var new_scene_id = tree.native_handle ^ 0x520000000UL;
                script.bind(new_scene_id, root.handle);
                script.nodes = nodes;
                var reattached_root = script.node;
                if (script_root.is_alive() || script_root.try_get_parent(out _, out _) ||
                    !reattached_root.is_alive() || reattached_root.script_scene_id != new_scene_id ||
                    !reattached_root.try_get_parent(out _, out var reattached_parent_status) ||
                    reattached_parent_status != script_status.success) {
                    return fail("reattach revived old script node");
                }
                script.unbind();
            } finally {
                nodes.Dispose();
            }

            // An overflowing world matrix must fail as script_failure, never as a partial result.
            var overflow_parent_pose = transform_value.identity;
            overflow_parent_pose.scale = new vector_3(1e38f, 1e38f, 1e38f);
            var overflow_child_pose = transform_value.identity;
            overflow_child_pose.scale = new vector_3(1e38f, 1e38f, 1e38f);
            if (!tree.try_create_node(default, "Overflow Parent", overflow_parent_pose, out var overflow_parent) ||
                !tree.try_create_node(overflow_parent, "Overflow Child", overflow_child_pose, out var overflow_child) ||
                !overflow_parent.try_get_world_matrix(out _, out var overflow_parent_status) ||
                overflow_parent_status != script_status.success ||
                overflow_child.try_get_world_matrix(out var overflow_world, out var overflow_status) ||
                overflow_status != script_status.script_failure || overflow_world != matrix_4x4.zero ||
                overflow_child.try_get_world_to_local_matrix(out var overflow_inverse,
                                                            out var overflow_inverse_status) ||
                overflow_inverse_status != script_status.script_failure || overflow_inverse != matrix_4x4.zero) {
                return fail("overflow world query failure contract failed");
            }

            // Fixed-seed hierarchy: native world must match an independent managed parent-chain product.
            var random = new Random(20261217);
            var random_nodes = new List<node_id>();
            for (var chain_index = 0; chain_index < 9; ++chain_index) {
                var parent = chain_index == 0 ? default : random_nodes[chain_index - 1];
                if (!tree.try_create_node(parent, "Random Chain " + chain_index,
                                          random_pose(random), out var chain_node)) {
                    return fail("random chain setup failed");
                }
                random_nodes.Add(chain_node);
            }
            for (var random_index = 0; random_index < 28; ++random_index) {
                var parent = random.Next(5) == 0 ? default : random_nodes[random.Next(random_nodes.Count)];
                if (!tree.try_create_node(parent, "Random Node " + random_index,
                                          random_pose(random), out var random_node)) {
                    return fail("random tree setup failed");
                }
                random_nodes.Add(random_node);
            }
            for (var query_index = 0; query_index < 10000; ++query_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!node.try_get_world_matrix(out var native_world, out var native_status) ||
                    native_status != script_status.success) {
                    return fail($"random world query failed {query_index}");
                }
                var independent = matrix_4x4.identity;
                var current = node;
                var depth = 0;
                while (current.is_valid) {
                    if (!current.try_get_local_matrix(out var local, out var local_status) ||
                        local_status != script_status.success ||
                        !current.try_get_parent(out var parent, out var parent_status) ||
                        parent_status != script_status.success) {
                        return fail($"random parent-chain query failed {query_index}");
                    }
                    independent = independent * local;
                    current = parent;
                    if (++depth > 512) {
                        return fail("random parent chain cycle");
                    }
                }
                if (!close(native_world, independent)) {
                    return fail($"random world mismatch {query_index}");
                }
                if (!node.try_get_world_position(out var position, out var position_status) ||
                    position_status != script_status.success ||
                    !close(position, native_world.m30, native_world.m31, native_world.m32)) {
                    return fail($"random world position mismatch {query_index}");
                }
                if (query_index % 25 == 0) {
                    if (tree.query_node_space(node, out var random_space_world, out _) != script_status.success ||
                        !close(native_world, from_sn(random_space_world))) {
                        return fail($"random node_bounds mismatch {query_index}");
                    }
                    if (!node.try_get_world_to_local_matrix(out var inverse, out var random_inverse_status) ||
                        random_inverse_status != script_status.success ||
                        !close(inverse * native_world, matrix_4x4.identity)) {
                        return fail($"random world-to-local mismatch {query_index}");
                    }
                }
            }

            // Active tree destruction must fail without invalidating nodes.
            if (tree.destroy()) {
                return fail("active tree destruction unexpectedly succeeded");
            }
            if (!root.is_alive() || !check_parent(tree, child, root, "active tree destroy failure") ||
                !child.try_get_world_matrix(out _, out var still_active_status) ||
                still_active_status != script_status.success) {
                return fail("active tree destroy failure invalidated queries");
            }
            // An inactive tree can be destroyed; its nodes then reject every new query.
            if (!foreign.try_get_parent(out _, out _) || !foreign.try_get_world_matrix(out _, out _)) {
                return fail("inactive tree queries failed before destruction");
            }
            if (!tree_b.destroy() || foreign.is_alive() ||
                foreign.try_get_parent(out _, out var foreign_destroyed_parent_status) ||
                foreign_destroyed_parent_status != script_status.invalid_argument ||
                foreign.try_get_world_matrix(out _, out var foreign_destroyed_world_status) ||
                foreign_destroyed_world_status != script_status.invalid_argument) {
                return fail("destroyed tree query contract failed");
            }
            host_logger.write("Game: node space selftest passed");
            return script_status.success;
        }
    }
}
