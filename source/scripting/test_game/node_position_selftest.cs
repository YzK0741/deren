using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;

namespace deren {
    // Real-host self check for Phase 6B-2C.1 (position reads/writes only).
    internal static unsafe class node_position_selftest {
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
                !created_b.try_create_node(default, "Position Other", transform_value.identity, out foreign)) {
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
            host_logger.write("Game: node position selftest: " + message);
            return script_status.script_failure;
        }

        private static bool same_bits(float a, float b) =>
            BitConverter.SingleToInt32Bits(a) == BitConverter.SingleToInt32Bits(b);

        private static bool same_linear(matrix_4x4 a, matrix_4x4 b) =>
            same_bits(a.m00, b.m00) && same_bits(a.m01, b.m01) && same_bits(a.m02, b.m02) &&
            same_bits(a.m10, b.m10) && same_bits(a.m11, b.m11) && same_bits(a.m12, b.m12) &&
            same_bits(a.m20, b.m20) && same_bits(a.m21, b.m21) && same_bits(a.m22, b.m22);

        private static bool same_rotation_scale(transform_value a, transform_value b) =>
            same_bits(a.rotation_degrees.x, b.rotation_degrees.x) &&
            same_bits(a.rotation_degrees.y, b.rotation_degrees.y) &&
            same_bits(a.rotation_degrees.z, b.rotation_degrees.z) &&
            same_bits(a.scale.x, b.scale.x) && same_bits(a.scale.y, b.scale.y) &&
            same_bits(a.scale.z, b.scale.z);

        private const float world_absolute_floor = 1e-4f;
        // Per-coordinate readback budget: max(1e-4, 32 ULP(expected)); readback passes through
        // the float world matrix, so tests use the same observation budget as the final contract.
        private const float world_ulp_factor = 32f;

        private static bool close_component(float actual, float expected) {
            if (!float.IsFinite(expected)) {
                return false;
            }
            var magnitude = MathF.Abs(expected);
            var previous = MathF.BitDecrement(magnitude);
            var ulp = (double)magnitude - previous;
            if (!double.IsFinite(ulp) || ulp <= 0.0) {
                ulp = float.Epsilon;
            }
            var tolerance = (float)Math.Max(world_absolute_floor, world_ulp_factor * ulp);
            return float.IsFinite(tolerance) && float.IsFinite(actual) &&
                   MathF.Abs(actual - expected) <= tolerance;
        }

        private static bool close(vector_3 actual, vector_3 expected) {
            return close_component(actual.x, expected.x) &&
                   close_component(actual.y, expected.y) &&
                   close_component(actual.z, expected.z);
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

        private static bool capture(node_id node, out matrix_4x4 local, out matrix_4x4 world,
                                    out transform_value pose) {
            local = default;
            world = default;
            pose = default;
            return node.try_get_local_matrix(out local, out _) &&
                   node.try_get_world_matrix(out world, out _) &&
                   node.try_get_transform(out pose, out _);
        }

        private static script_status run() {
            var tree = main_tree;
            if (tree == null) {
                return fail("tree setup failed");
            }
            var pose = transform_value.identity;
            pose.position = new vector_3(1f, 2f, 3f);
            if (!tree.try_create_node(default, "Position Root", pose, out var root) ||
                !tree.try_create_node(root, "Position Child", transform_value.identity, out var child)) {
                return fail("node creation failed");
            }
            if (!root.try_get_local_position(out var root_local) || !close(root_local, new vector_3(1f, 2f, 3f)) ||
                !root.try_set_local_position(new vector_3(4f, -5f, 6f)) ||
                !root.try_get_local_position(out root_local) || !close(root_local, new vector_3(4f, -5f, 6f))) {
                return fail("local position root read/write failed");
            }
            if (!root.try_set_world_position(new vector_3(-1f, 2.5f, 4f)) ||
                !root.try_get_world_position(out var root_world) ||
                !close(root_world, new vector_3(-1f, 2.5f, 4f)) ||
                !root.try_get_local_position(out root_local) ||
                !close(root_local, new vector_3(-1f, 2.5f, 4f))) {
                return fail("world position root write failed");
            }
            if (!child.try_set_world_position(new vector_3(10f, 0f, 5f)) ||
                !child.try_get_world_position(out var child_world) ||
                !close(child_world, new vector_3(10f, 0f, 5f)) ||
                !child.try_get_parent(out var child_parent, out _) ||
                !child_parent.try_get_world_matrix(out var parent_world) ||
                !child.try_get_local_matrix(out var child_local_matrix) ||
                !child.try_get_world_matrix(out var child_matrix) ||
                !close(child_matrix, child_local_matrix * parent_world) ||
                !child.try_get_local_position(out var child_local) ||
                !close(child_local, new vector_3(11f, -2.5f, 1f))) {
                return fail("world position child solve failed");
            }

            var default_node = default(node_id);
            var invalid_target = new vector_3(float.NaN, 0f, 0f);
            if (default_node.try_set_local_position(new vector_3(1f, 2f, 3f), out var default_local_status) ||
                default_local_status != script_status.invalid_node ||
                default_node.try_set_world_position(new vector_3(1f, 2f, 3f), out var default_world_status) ||
                default_world_status != script_status.invalid_node ||
                root.try_set_local_position(invalid_target, out var bad_local_status) ||
                bad_local_status != script_status.invalid_argument ||
                root.try_set_world_position(invalid_target, out var bad_world_status) ||
                bad_world_status != script_status.invalid_argument ||
                default_node.try_get_local_position(out _, out var default_get_status) ||
                default_get_status != script_status.invalid_node) {
                return fail("default/invalid position argument contract failed");
            }

            // Bitwise preservation and failure atomicity while changing only translation.
            if (!capture(root, out var before_local, out var before_world, out var before_pose) ||
                !root.try_set_local_position(new vector_3(7f, 8f, 9f)) ||
                !capture(root, out var after_local, out var after_world, out var after_pose) ||
                !same_linear(before_local, after_local) || !same_rotation_scale(before_pose, after_pose) ||
                !same_linear(before_world, after_world)) {
                return fail("local position changed linear/rotation/scale");
            }
            if (root.try_set_world_position(new vector_3(float.PositiveInfinity, 0f, 0f), out var inf_status) ||
                inf_status != script_status.invalid_argument) {
                return fail("infinite target accepted");
            }
            if (!root.try_get_local_matrix(out var unchanged_local) ||
                !same_linear(after_local, unchanged_local) ||
                !root.try_get_transform(out var unchanged_pose) ||
                !same_rotation_scale(after_pose, unchanged_pose)) {
                return fail("failed write mutated node");
            }

            // Parent rotation, nonuniform scale, negative scale, and multi-level composition.
            var parent_pose = transform_value.identity;
            parent_pose.rotation_degrees = new vector_3(20f, -35f, 47f);
            parent_pose.scale = new vector_3(2f, 0.5f, -1.5f);
            parent_pose.position = new vector_3(3f, -2f, 1f);
            if (!tree.try_create_node(default, "Position Parent A", parent_pose, out var parent_a) ||
                !tree.try_create_node(parent_a, "Position Child A", new transform_value {
                    scale = new vector_3(0.8f, 1.2f, 0.7f), rotation_degrees = new vector_3(-10f, 25f, 15f),
                    position = new vector_3(1f, 2f, 3f) }, out var child_a) ||
                !tree.try_create_node(child_a, "Position Grandchild A", transform_value.identity, out var grand_a)) {
                return fail("hierarchy setup failed");
            }
            var targets = new[] {
                new vector_3(5f, -4f, 2f), new vector_3(-2f, 7f, 1f), new vector_3(0f, 0f, 0f),
                new vector_3(100f, 0f, -50f)
            };
            foreach (var target in targets) {
                var node = grand_a;
                var read_world = default(vector_3);
                var read_world_status = script_status.success;
                var set_world_status = script_status.success;
                if (!capture(node, out var local_before, out var world_before, out var pose_before) ||
                    !node.try_set_world_position(target, out set_world_status) ||
                    !capture(node, out var local_after, out var world_after, out var pose_after) ||
                    !same_linear(local_before, local_after) || !same_rotation_scale(pose_before, pose_after) ||
                    !same_linear(world_before, world_after) ||
                    !node.try_get_world_position(out read_world, out read_world_status) ||
                    !close(read_world, target) ||
                    !node.try_get_local_position(out var read_local) ||
                    !close(read_local, local_after.m30, local_after.m31, local_after.m32)) {
                    return fail($"hierarchy world position solve failed target=({target.x},{target.y},{target.z}) read=({read_world.x},{read_world.y},{read_world.z}) read_status={read_world_status} set_status={set_world_status}");
                }
            }

            // Large world coordinate: the affine double solve must not use a full 4x4 float inverse.
            var large_parent_pose = transform_value.identity;
            large_parent_pose.position = new vector_3(1_000_000f, -1_000_000f, 500_000f);
            large_parent_pose.rotation_degrees = new vector_3(15f, -20f, 10f);
            large_parent_pose.scale = new vector_3(1.5f, 0.75f, 2f);
            if (!tree.try_create_node(default, "Large Parent", large_parent_pose, out var large_parent) ||
                !tree.try_create_node(large_parent, "Large Child", transform_value.identity, out var large_child)) {
                return fail("large coordinate setup failed");
            }
            var large_target = new vector_3(1_000_002.5f, -999_999.25f, 500_001.5f);
            if (!large_child.try_set_world_position(large_target) ||
                !large_child.try_get_world_position(out var large_read) ||
                !close(large_read, large_target)) {
                return fail("large world coordinate solve failed");
            }

            // R1 regression: at a 1e8 parent, target x=1 is not representable by the stored float
            // local position; the final reconstructed-world-position contract must reject it.
            var far_parent_pose = transform_value.identity;
            far_parent_pose.position = new vector_3(100_000_000f, 0f, 0f);
            if (!tree.try_create_node(default, "Far Parent", far_parent_pose, out var far_parent) ||
                !tree.try_create_node(far_parent, "Far Child", transform_value.identity, out var far_child) ||
                !capture(far_child, out var far_local_before, out _, out var far_pose_before) ||
                far_child.try_set_world_position(new vector_3(1f, 0f, 0f), out var far_status) ||
                far_status != script_status.invalid_argument ||
                !capture(far_child, out var far_local_after, out _, out var far_pose_after) ||
                !same_linear(far_local_before, far_local_after) ||
                !same_rotation_scale(far_pose_before, far_pose_after)) {
                return fail("1e8 parent / target 1 must fail atomically");
            }

            // R1 final consistency: the getter composes candidate local first and only then
            // multiplies the ancestors, so a separately computed parent world is not enough.
            var cancel_grand_pose = transform_value.identity;
            cancel_grand_pose.position = new vector_3(100_000_000f, 0f, 0f);
            var cancel_parent_pose = transform_value.identity;
            cancel_parent_pose.position = new vector_3(-100_000_000f, 0f, 0f);
            if (!tree.try_create_node(default, "Cancel Grandparent", cancel_grand_pose, out var cancel_grand) ||
                !tree.try_create_node(cancel_grand, "Cancel Parent", cancel_parent_pose, out var cancel_parent) ||
                !tree.try_create_node(cancel_parent, "Cancel Child", transform_value.identity, out var cancel_child) ||
                !cancel_child.try_get_world_position(out var cancel_world_before) ||
                !close(cancel_world_before, vector_3.zero) ||
                !capture(cancel_child, out var cancel_local_before, out _, out var cancel_pose_before) ||
                cancel_child.try_set_world_position(new vector_3(1f, 0f, 0f), out var cancel_status) ||
                cancel_status != script_status.invalid_argument ||
                !capture(cancel_child, out var cancel_local_after, out _, out var cancel_pose_after) ||
                !same_linear(cancel_local_before, cancel_local_after) ||
                !same_rotation_scale(cancel_pose_before, cancel_pose_after) ||
                !cancel_child.try_get_world_position(out var cancel_world_after) ||
                !close(cancel_world_after, vector_3.zero)) {
                return fail("multi-level 1e8 cancellation consistency failed");
            }

            // Large cancellation with rotations and non-uniform scales: either the actual getter
            // world matrix meets the precision contract, or the write must fail atomically.
            for (var combo_index = 0; combo_index < 4; ++combo_index) {
                var combo_grand_pose = transform_value.identity;
                combo_grand_pose.position = new vector_3(100_000_000f, -100_000_000f, 50_000_000f);
                combo_grand_pose.rotation_degrees = new vector_3(10f + combo_index, 20f, -30f);
                combo_grand_pose.scale = new vector_3(2f, 0.5f, 1.5f);
                var combo_parent_pose = transform_value.identity;
                combo_parent_pose.position = new vector_3(-100_000_000f, 100_000_000f, -50_000_000f);
                combo_parent_pose.rotation_degrees = new vector_3(-15f, 5f + combo_index, 25f);
                combo_parent_pose.scale = new vector_3(0.5f, 1.5f, 2f);
                if (!tree.try_create_node(default, "Combo Grandparent " + combo_index, combo_grand_pose,
                                          out var combo_grand) ||
                    !tree.try_create_node(combo_grand, "Combo Parent " + combo_index, combo_parent_pose,
                                          out var combo_parent) ||
                    !tree.try_create_node(combo_parent, "Combo Child " + combo_index, transform_value.identity,
                                          out var combo_child)) {
                    return fail("cancellation combo setup failed");
                }
                var combo_targets = new[] {
                    new vector_3(1f, 0f, 0f), new vector_3(0f, 0f, 0f), new vector_3(10f, -20f, 30f)
                };
                foreach (var combo_target in combo_targets) {
                    if (!capture(combo_child, out var combo_local_before, out _, out var combo_pose_before)) {
                        return fail("cancellation combo capture failed");
                    }
                    if (combo_child.try_set_world_position(combo_target, out var combo_status)) {
                        if (!capture(combo_child, out var combo_local_after, out _, out var combo_pose_after) ||
                            !same_linear(combo_local_before, combo_local_after) ||
                            !same_rotation_scale(combo_pose_before, combo_pose_after) ||
                            !combo_child.try_get_world_position(out var combo_world_after) ||
                            !close(combo_world_after, combo_target)) {
                            return fail("cancellation combo accepted target did not read back");
                        }
                    } else if (combo_status != script_status.invalid_argument ||
                               !capture(combo_child, out var combo_rejected_local, out _, out var combo_rejected_pose) ||
                               !same_linear(combo_local_before, combo_rejected_local) ||
                               !same_rotation_scale(combo_pose_before, combo_rejected_pose)) {
                        return fail("cancellation combo rejection was not atomic");
                    }
                }
            }

            // R2 ULP extremes. At the largest finite magnitude, the ULP step must be measured
            // toward zero; nextafter(MaxValue, infinity) is infinity and must never become tolerance.
            if (close(new vector_3(float.PositiveInfinity, 0f, 0f), new vector_3(float.MaxValue, 0f, 0f)) ||
                close(new vector_3(float.NaN, 0f, 0f), new vector_3(float.Epsilon, 0f, 0f)) ||
                !close(new vector_3(float.MaxValue, 0f, 0f), new vector_3(float.MaxValue, 0f, 0f)) ||
                !close(new vector_3(float.Epsilon, 0f, 0f), new vector_3(float.Epsilon, 0f, 0f))) {
                return fail("C# ULP helper finite-extreme contract failed");
            }
            var extreme_pose = transform_value.identity;
            if (!tree.try_create_node(default, "Extreme Root", extreme_pose, out var extreme_root) ||
                !extreme_root.try_set_world_position(new vector_3(float.MaxValue, 0f, 0f)) ||
                !extreme_root.try_get_world_position(out var extreme_max) ||
                !close(extreme_max, new vector_3(float.MaxValue, 0f, 0f)) ||
                !extreme_root.try_set_world_position(new vector_3(-float.MaxValue, 0f, 0f)) ||
                !extreme_root.try_get_world_position(out var extreme_min) ||
                !close(extreme_min, new vector_3(-float.MaxValue, 0f, 0f)) ||
                !extreme_root.try_set_world_position(new vector_3(float.Epsilon, 0f, 0f)) ||
                !extreme_root.try_get_world_position(out var extreme_tiny) ||
                !close(extreme_tiny, new vector_3(float.Epsilon, 0f, 0f)) ||
                !extreme_root.try_set_world_position(new vector_3(-float.Epsilon, 0f, 0f)) ||
                !extreme_root.try_get_world_position(out var extreme_negative_tiny) ||
                !close(extreme_negative_tiny, new vector_3(-float.Epsilon, 0f, 0f))) {
                return fail("representable extreme world positions failed");
            }
            var extreme_parent_pose = transform_value.identity;
            extreme_parent_pose.scale = new vector_3(25f, 1f, 1f);
            if (!tree.try_create_node(default, "Extreme Scale Parent", extreme_parent_pose, out var extreme_parent) ||
                !tree.try_create_node(extreme_parent, "Extreme Scale Child", transform_value.identity,
                                      out var extreme_child) ||
                !capture(extreme_child, out var extreme_child_before, out _, out var extreme_child_pose_before)) {
                return fail("extreme scale setup failed");
            }
            var extreme_scale_target = new vector_3(float.MaxValue, 0f, 0f);
            var extreme_scale_status = script_status.success;
            if (extreme_child.try_set_world_position(extreme_scale_target, out extreme_scale_status)) {
                if (!extreme_child.try_get_world_position(out var extreme_scale_read) ||
                    !close(extreme_scale_read, extreme_scale_target)) {
                    return fail("extreme scale accepted value did not read back");
                }
            } else if (extreme_scale_status != script_status.invalid_argument ||
                       !capture(extreme_child, out var extreme_child_after, out _, out var extreme_child_pose_after) ||
                       !same_linear(extreme_child_before, extreme_child_after) ||
                       !same_rotation_scale(extreme_child_pose_before, extreme_child_pose_after)) {
                return fail("extreme scale rejection was not atomic");
            }

            // R2: per-coordinate precision across 1e3..1e8. Each target uses a representable
            // offset on the tested axis; other axes remain exact zero.
            var scale_magnitudes = new[] { 1e3f, 1e4f, 1e5f, 1e6f, 1e7f, 1e8f };
            foreach (var magnitude in scale_magnitudes) {
                var magnitude_pose = transform_value.identity;
                magnitude_pose.position = new vector_3(magnitude, 0f, 0f);
                if (!tree.try_create_node(default, "Magnitude Parent " + magnitude, magnitude_pose,
                                          out var magnitude_parent) ||
                    !tree.try_create_node(magnitude_parent, "Magnitude Child " + magnitude,
                                          transform_value.identity, out var magnitude_child)) {
                    return fail("magnitude setup failed");
                }
                var delta = magnitude >= 1e8f ? 8f : 1f;
                var magnitude_target = new vector_3(magnitude + delta, 0f, 0f);
                if (!magnitude_child.try_set_world_position(magnitude_target) ||
                    !magnitude_child.try_get_world_position(out var magnitude_read) ||
                    !close(magnitude_read, magnitude_target)) {
                    return fail("normal large coordinate write failed at " + magnitude);
                }
            }

            // Different axis magnitudes: a small target on the y axis must not inherit a tolerance
            // from the huge x axis; the representable y target must pass after the atomic rejection.
            var axis_parent_pose = transform_value.identity;
            axis_parent_pose.position = new vector_3(100_000_000f, 100_000_000f, 0f);
            if (!tree.try_create_node(default, "Axis Parent", axis_parent_pose, out var axis_parent) ||
                !tree.try_create_node(axis_parent, "Axis Child", transform_value.identity, out var axis_child) ||
                !capture(axis_child, out var axis_local_before, out _, out var axis_pose_before) ||
                axis_child.try_set_world_position(new vector_3(100_000_008f, 1f, 0f), out var axis_status) ||
                axis_status != script_status.invalid_argument ||
                !capture(axis_child, out var axis_local_after, out _, out var axis_pose_after) ||
                !same_linear(axis_local_before, axis_local_after) ||
                !same_rotation_scale(axis_pose_before, axis_pose_after) ||
                !axis_child.try_set_world_position(new vector_3(100_000_008f, 100_000_008f, 0.5f)) ||
                !axis_child.try_get_world_position(out var axis_read) ||
                !close(axis_read, new vector_3(100_000_008f, 100_000_008f, 0.5f))) {
                return fail("axis-magnitude precision contract failed");
            }

            // Pathological mixed-axis parent: the solution needs a value outside float range.
            var pathological_pose = transform_value.identity;
            pathological_pose.scale = new vector_3(float.Epsilon, 1e35f, 1f);
            if (!tree.try_create_node(default, "Pathological Parent", pathological_pose, out var pathological_parent) ||
                !tree.try_create_node(pathological_parent, "Pathological Child", transform_value.identity,
                                      out var pathological_child) ||
                !capture(pathological_child, out var pathological_local_before, out _,
                         out var pathological_pose_before) ||
                pathological_child.try_set_world_position(new vector_3(1f, 1f, 1f), out var pathological_status) ||
                pathological_status != script_status.invalid_argument ||
                !capture(pathological_child, out var pathological_local_after, out _,
                         out var pathological_pose_after) ||
                !same_linear(pathological_local_before, pathological_local_after) ||
                !same_rotation_scale(pathological_pose_before, pathological_pose_after)) {
                return fail("pathological parent contract failed");
            }

            // Legal tiny parent scale remains usable; unrepresentable local position fails atomically.
            var tiny_pose = transform_value.identity;
            tiny_pose.scale = new vector_3(1e-20f, 1e-20f, 1e-20f);
            if (!tree.try_create_node(default, "Tiny Parent", tiny_pose, out var tiny_parent) ||
                !tree.try_create_node(tiny_parent, "Tiny Child", transform_value.identity, out var tiny_child) ||
                !tiny_child.try_set_world_position(new vector_3(1f, 2f, 3f)) ||
                !tiny_child.try_get_world_position(out var tiny_read) ||
                !close(tiny_read, new vector_3(1f, 2f, 3f))) {
                return fail("tiny legal parent scale position solve failed");
            }
            var tiny30_pose = transform_value.identity;
            tiny30_pose.scale = new vector_3(1e-30f, 1e-30f, 1e-30f);
            if (!tree.try_create_node(default, "Tiny30 Parent", tiny30_pose, out var tiny30_parent) ||
                !tree.try_create_node(tiny30_parent, "Tiny30 Child", transform_value.identity, out var tiny30_child) ||
                !tiny30_child.try_set_world_position(new vector_3(1f, 2f, 3f)) ||
                !tiny30_child.try_get_world_position(out var tiny30_read) ||
                !close(tiny30_read, new vector_3(1f, 2f, 3f))) {
                return fail("tiny30 legal parent scale position solve failed");
            }
            var unusable_pose = transform_value.identity;
            unusable_pose.scale = new vector_3(float.Epsilon, 1f, 1f);
            if (!tree.try_create_node(default, "Unusable Parent", unusable_pose, out var unusable_parent) ||
                !tree.try_create_node(unusable_parent, "Unusable Child", transform_value.identity, out var unusable_child) ||
                !capture(unusable_child, out var unusable_local_before, out _, out var unusable_pose_before) ||
                unusable_child.try_set_world_position(new vector_3(1f, 2f, 3f), out var unusable_status) ||
                unusable_status != script_status.invalid_argument ||
                !capture(unusable_child, out var unusable_local_after, out _, out var unusable_pose_after) ||
                !same_linear(unusable_local_before, unusable_local_after) ||
                !same_rotation_scale(unusable_pose_before, unusable_pose_after)) {
                return fail("unusable parent inverse contract failed");
            }

            // Reparent keep-world can leave shear in a local matrix; position writes must preserve it.
            var shear_parent_pose = transform_value.identity;
            shear_parent_pose.scale = new vector_3(2f, 1f, 1f);
            var shear_child_pose = transform_value.identity;
            shear_child_pose.rotation_degrees = new vector_3(0f, 0f, 45f);
            shear_child_pose.position = new vector_3(1f, 2f, 3f);
            if (!tree.try_create_node(default, "Shear Source", transform_value.identity, out var shear_source) ||
                !tree.try_create_node(shear_source, "Shear Moved Child", shear_child_pose, out var shear_moved) ||
                !tree.try_create_node(default, "Shear Target Parent", shear_parent_pose, out var shear_target) ||
                !shear_moved.try_reparent(shear_target, true, out var shear_reparent_status) ||
                shear_reparent_status != script_status.success ||
                !shear_moved.try_get_local_matrix(out var shear_local_before, out _) ||
                shear_local_before.try_decompose(out _, out _, out _) ||
                !shear_moved.try_set_local_position(new vector_3(4f, -2f, 1f)) ||
                !shear_moved.try_get_local_matrix(out var shear_local_after, out _) ||
                !same_linear(shear_local_before, shear_local_after) ||
                !shear_moved.try_set_world_position(new vector_3(8f, -3f, 5f)) ||
                !shear_moved.try_get_world_position(out var shear_world) ||
                !close(shear_world, new vector_3(8f, -3f, 5f)) ||
                !shear_moved.try_get_local_matrix(out var shear_local_final, out _) ||
                !same_linear(shear_local_after, shear_local_final)) {
                return fail("local shear position write preservation failed");
            }

            // Imported internal nodes are read-only for position writes; reads still work.
            if (!asset_manager.try_load("damaged-helmet", out var asset) || !asset.is_valid) {
                return fail("asset load failed");
            }
            try {
                if (!tree.try_bind_asset(default, asset, transform_value.identity, out var asset_root) ||
                    !asset_root.try_get_child_count(out var asset_child_count) || asset_child_count == 0 ||
                    !asset_root.try_get_child(0, out var asset_child) ||
                    !asset_child.try_get_local_matrix(out var asset_child_before, out _) ||
                    !asset_child.try_get_local_position(out _) ||
                    asset_child.try_set_local_position(new vector_3(1f, 2f, 3f), out var asset_local_status) ||
                    asset_local_status != script_status.invalid_node ||
                    asset_child.try_set_world_position(new vector_3(1f, 2f, 3f), out var asset_world_status) ||
                    asset_world_status != script_status.invalid_node ||
                    !asset_child.try_get_local_matrix(out var asset_child_after, out _) ||
                    !close(asset_child_before, asset_child_after)) {
                    return fail("read-only imported child position contract failed");
                }
            } finally {
                asset_manager.release(asset);
            }

            // Script context detach/reattach and destroyed-tree invalidation.
            var nodes = new scene_nodes(tree, new[] { root });
            try {
                var script = new context_script();
                var scene_id = tree.native_handle ^ 0x620000000UL;
                script.bind(scene_id, root.handle);
                script.nodes = nodes;
                var script_root = script.node;
                if (script_root.script_scene_id != scene_id ||
                    script_root.script_scene_id == tree.native_handle ||
                    !script_root.try_get_local_position(out _) ||
                    !script_root.try_set_local_position(new vector_3(3f, 4f, 5f)) ||
                    !script_root.is_alive()) {
                    return fail("script position write failed");
                }
                script.unbind();
                if (script_root.try_set_local_position(new vector_3(6f, 7f, 8f), out var detached_local_status) ||
                    detached_local_status != script_status.invalid_node ||
                    script_root.try_set_world_position(new vector_3(6f, 7f, 8f), out var detached_world_status) ||
                    detached_world_status != script_status.invalid_node) {
                    return fail("detached script position write accepted");
                }
                script.bind(scene_id + 1, root.handle);
                script.nodes = nodes;
                var reattached = script.node;
                if (script_root.is_alive() || !reattached.is_alive() ||
                    !reattached.try_set_local_position(new vector_3(2f, 2f, 2f))) {
                    return fail("reattached script position write failed");
                }
                script.unbind();
            } finally {
                nodes.Dispose();
            }
            if (!other_tree!.destroy() ||
                foreign.try_set_local_position(new vector_3(1f, 1f, 1f), out var destroyed_local_status) ||
                destroyed_local_status != script_status.invalid_argument ||
                foreign.try_set_world_position(new vector_3(1f, 1f, 1f), out var destroyed_world_status) ||
                destroyed_world_status != script_status.invalid_argument) {
                return fail("destroyed tree position write contract failed");
            }

            // Fixed-seed random hierarchy: 10,000 world writes, 10,000 local writes and 5,000
            // parent-chain world recompositions, preserving linear parts bit-for-bit.
            var random = new Random(20261217);
            var random_nodes = new List<node_id>();
            for (var chain_index = 0; chain_index < 9; ++chain_index) {
                var parent = chain_index == 0 ? default : random_nodes[chain_index - 1];
                if (!tree.try_create_node(parent, "Position Random Chain " + chain_index,
                                          random_pose(random), out var chain_node)) {
                    return fail("random chain setup failed");
                }
                random_nodes.Add(chain_node);
            }
            for (var random_index = 0; random_index < 24; ++random_index) {
                var parent = random.Next(5) == 0 ? default : random_nodes[random.Next(random_nodes.Count)];
                if (!tree.try_create_node(parent, "Position Random " + random_index,
                                          random_pose(random), out var random_node)) {
                    return fail("random tree setup failed");
                }
                random_nodes.Add(random_node);
            }
            for (var write_index = 0; write_index < 10000; ++write_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!capture(node, out var local_before, out var world_before, out var pose_before) ||
                    !node.try_get_world_position(out var current_world)) {
                    return fail($"random world capture failed {write_index}");
                }
                var target = current_world + new vector_3(
                    (float)(random.NextDouble() * 2.0 - 1.0),
                    (float)(random.NextDouble() * 2.0 - 1.0),
                    (float)(random.NextDouble() * 2.0 - 1.0));
                if (!node.try_set_world_position(target) ||
                    !capture(node, out var local_after, out var world_after, out var pose_after) ||
                    !same_linear(local_before, local_after) || !same_rotation_scale(pose_before, pose_after) ||
                    !same_linear(world_before, world_after) ||
                    !close(pose_after.position, local_after.m30, local_after.m31, local_after.m32) ||
                    !node.try_get_world_position(out var read_world) || !close(read_world, target)) {
                    return fail($"random world write failed {write_index}");
                }
            }
            for (var write_index = 0; write_index < 10000; ++write_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!capture(node, out var local_before, out var world_before, out var pose_before) ||
                    !node.try_get_local_position(out var current_local)) {
                    return fail($"random local capture failed {write_index}");
                }
                var target = current_local + new vector_3(
                    (float)(random.NextDouble() * 2.0 - 1.0),
                    (float)(random.NextDouble() * 2.0 - 1.0),
                    (float)(random.NextDouble() * 2.0 - 1.0));
                if (!node.try_set_local_position(target) ||
                    !capture(node, out var local_after, out var world_after, out var pose_after) ||
                    !same_linear(local_before, local_after) || !same_rotation_scale(pose_before, pose_after) ||
                    !close(pose_after.position, target) ||
                    !node.try_get_local_position(out var read_local) || !close(read_local, target)) {
                    return fail($"random local write failed {write_index}");
                }
                if (write_index % 2 == 0) {
                    if (!node.try_get_parent(out var parent, out _)) {
                        return fail($"random parent query failed {write_index}");
                    }
                    var expected_world = local_after;
                    if (parent.is_valid) {
                        if (!parent.try_get_world_matrix(out var random_parent_world)) {
                            return fail($"random parent world failed {write_index}");
                        }
                        expected_world = local_after * random_parent_world;
                    }
                    if (!close(world_after, expected_world)) {
                        return fail($"random parent-chain recomposition failed {write_index}");
                    }
                }
            }
            for (var fail_index = 0; fail_index < 1000; ++fail_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!capture(node, out var local_before, out _, out var pose_before)) {
                    return fail($"atomicity capture failed {fail_index}");
                }
                vector_3 invalid;
                switch (fail_index % 3) {
                    case 0: invalid = new vector_3(float.NaN, 0f, 0f); break;
                    case 1: invalid = new vector_3(0f, float.PositiveInfinity, 0f); break;
                    default: invalid = new vector_3(0f, 0f, float.NegativeInfinity); break;
                }
                var set_world = fail_index % 2 == 0;
                var accepted = set_world
                    ? node.try_set_world_position(invalid, out var atomic_world_status) ||
                      atomic_world_status != script_status.invalid_argument
                    : node.try_set_local_position(invalid, out var atomic_local_status) ||
                      atomic_local_status != script_status.invalid_argument;
                if (accepted ||
                    !capture(node, out var local_after, out _, out var pose_after) ||
                    !same_linear(local_before, local_after) || !same_rotation_scale(pose_before, pose_after)) {
                    return fail($"invalid input atomicity failed {fail_index}");
                }
            }
            if (tree.destroy()) {
                return fail("active tree destroy unexpectedly succeeded");
            }
            if (!root.is_alive() || !root.try_set_local_position(new vector_3(1f, 1f, 1f))) {
                return fail("active tree destroy failure invalidated position write");
            }
            host_logger.write("Game: node position selftest passed");
            return script_status.success;
        }

        private static bool close(vector_3 actual, float x, float y, float z) =>
            close(actual, new vector_3(x, y, z));
    }
}
