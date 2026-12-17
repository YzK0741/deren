using deren.scripting;
using deren.runtime;
using System;
using System.Collections.Generic;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    // Real-host self check for Phase 6B-2C.2: logical rotation reads/writes.
    internal static unsafe class node_rotation_selftest {
        internal static bool requested;
        private static bool checked_once;
        private static scene_tree? main_tree;
        private static scene_tree? other_tree;
        private static node_id foreign;

        private sealed class context_script : script_base {
            internal node_id node => self;
            internal void bind(ulong tree, node_handle handle) { attach(tree, handle); }
            internal void unbind() { detach(); }
        }

        internal static script_status initialize(managed_api* scripts) {
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            main_tree = created;
            if (!scene_tree.try_create(out var other) || other == null ||
                !other.try_create_node(default, "Rotation Other", transform_value.identity, out foreign)) {
                return script_status.script_failure;
            }
            other_tree = other;
            scripts->update = &update;
            scripts->stop = &stop;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status update(frame_info* frame) {
            if (checked_once) { return script_status.success; }
            checked_once = true;
            return run();
        }

        [UnmanagedCallersOnly]
        private static script_status stop() => script_status.success;

        private static script_status fail(string message) {
            host_logger.write("Game: node rotation selftest: " + message);
            return script_status.script_failure;
        }

        private static bool same_bits(float a, float b) =>
            BitConverter.SingleToInt32Bits(a) == BitConverter.SingleToInt32Bits(b);

        private static bool same_position_scale(transform_value a, transform_value b) =>
            same_bits(a.position.x, b.position.x) && same_bits(a.position.y, b.position.y) &&
            same_bits(a.position.z, b.position.z) && same_bits(a.scale.x, b.scale.x) &&
            same_bits(a.scale.y, b.scale.y) && same_bits(a.scale.z, b.scale.z);

        private static bool close_matrix(matrix_4x4 native, Matrix4x4 managed, float tolerance = 1e-4f) {
            var managed_matrix = new matrix_4x4(
                managed.M11, managed.M12, managed.M13, managed.M14,
                managed.M21, managed.M22, managed.M23, managed.M24,
                managed.M31, managed.M32, managed.M33, managed.M34,
                managed.M41, managed.M42, managed.M43, managed.M44);
            for (var row = 0; row < 4; ++row) {
                var magnitude = 0.0f;
                for (var column = 0; column < 4; ++column) {
                    magnitude = MathF.Max(magnitude, MathF.Max(MathF.Abs(native[row, column]),
                                                                MathF.Abs(managed_matrix[row, column])));
                }
                magnitude = MathF.Max(magnitude, 1e-30f);
                for (var column = 0; column < 4; ++column) {
                    if (MathF.Abs(native[row, column] - managed_matrix[row, column]) > tolerance * magnitude) {
                        return false;
                    }
                }
            }
            return true;
        }

        private static bool same_pose(transform_value a, transform_value b) =>
            same_position_scale(a, b) &&
            same_bits(a.rotation_degrees.x, b.rotation_degrees.x) &&
            same_bits(a.rotation_degrees.y, b.rotation_degrees.y) &&
            same_bits(a.rotation_degrees.z, b.rotation_degrees.z);

        private static bool same_matrix(matrix_4x4 a, matrix_4x4 b) {
            for (var row = 0; row < 4; ++row) {
                for (var column = 0; column < 4; ++column) {
                    if (!same_bits(a[row, column], b[row, column])) { return false; }
                }
            }
            return true;
        }

        private static bool same_linear(matrix_4x4 a, matrix_4x4 b) =>
            same_bits(a.m00, b.m00) && same_bits(a.m01, b.m01) && same_bits(a.m02, b.m02) &&
            same_bits(a.m10, b.m10) && same_bits(a.m11, b.m11) && same_bits(a.m12, b.m12) &&
            same_bits(a.m20, b.m20) && same_bits(a.m21, b.m21) && same_bits(a.m22, b.m22);

        private static bool same_translation(matrix_4x4 a, matrix_4x4 b) =>
            same_bits(a.m30, b.m30) && same_bits(a.m31, b.m31) && same_bits(a.m32, b.m32) &&
            same_bits(a.m33, b.m33) && same_bits(a.m03, b.m03) && same_bits(a.m13, b.m13) &&
            same_bits(a.m23, b.m23);

        private static void normalized_components(quaternion q, out double x, out double y, out double z, out double w) {
            x = q.x; y = q.y; z = q.z; w = q.w;
            var length = Math.Sqrt(x * x + y * y + z * z + w * w);
            if (length > 0.0 && double.IsFinite(length)) {
                x /= length; y /= length; z /= length; w /= length;
            } else {
                x = 0; y = 0; z = 0; w = 1;
            }
        }

        private static double angle_degrees(quaternion a, quaternion b) {
            normalized_components(a, out var ax, out var ay, out var az, out var aw);
            normalized_components(b, out var bx, out var by, out var bz, out var bw);
            var dw = aw * bw + ax * bx + ay * by + az * bz;
            var dx = aw * bx - ax * bw - ay * bz + az * by;
            var dy = aw * by + ax * bz - ay * bw - az * bx;
            var dz = aw * bz - ax * by + ay * bx - az * bw;
            return 2.0 * Math.Atan2(Math.Sqrt(dx * dx + dy * dy + dz * dz), Math.Abs(dw)) * 180.0 / Math.PI;
        }

        private static bool rotation_close(quaternion actual, quaternion expected, double tolerance) =>
            double.IsFinite(angle_degrees(actual, expected)) && angle_degrees(actual, expected) <= tolerance;

        private static bool vector_close(vector_3 a, vector_3 b, float tolerance = 1e-4f) =>
            MathF.Abs(a.x - b.x) <= tolerance && MathF.Abs(a.y - b.y) <= tolerance &&
            MathF.Abs(a.z - b.z) <= tolerance;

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

        private static quaternion random_rotation(Random random) {
            var x = (float)(random.NextDouble() * 360.0 - 180.0);
            var y = (float)(random.NextDouble() * 360.0 - 180.0);
            var z = (float)(random.NextDouble() * 360.0 - 180.0);
            return quaternion.euler(x, y, z);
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
            if (tree == null) { return fail("tree setup failed"); }
            double euler_max_error = 0.0;
            double euler_sum_error = 0.0;

            // Basic local/world setters, q/-q no-op, non-unit/default and invalid inputs.
            if (!tree.try_create_node(default, "Rotation Root", transform_value.identity, out var root)) {
                return fail("root create failed");
            }
            var q = quaternion.euler(10f, 20f, 30f);
            var basic_set_status = script_status.success;
            var basic_local_status = script_status.success;
            var basic_world_status = script_status.success;
            var root_local = default(quaternion);
            var root_world = default(quaternion);
            if (!root.try_set_local_rotation(q, out basic_set_status) ||
                !root.try_get_local_rotation(out root_local, out basic_local_status) ||
                !rotation_close(root_local, q, 0.001) ||
                !root.try_get_world_rotation(out root_world, out basic_world_status) ||
                !rotation_close(root_world, q, 0.001)) {
                return fail($"basic local/world rotation failed set={basic_set_status} local={basic_local_status} world={basic_world_status} local_angle={angle_degrees(root_local, q)} expected=({q.x},{q.y},{q.z},{q.w}) actual=({root_local.x},{root_local.y},{root_local.z},{root_local.w})");
            }
            if (!capture(root, out var before_local, out _, out var before_pose) ||
                !root.try_set_local_rotation(quaternion.identity) ||
                !root.try_get_local_rotation(out var identity_local) ||
                !rotation_close(identity_local, quaternion.identity, 0.001) ||
                !root.try_set_local_rotation(new quaternion(0f, 0f, 0f, 2f)) ||
                !root.try_get_local_rotation(out var unit_local) ||
                !rotation_close(unit_local, quaternion.identity, 0.001) ||
                !root.try_set_local_rotation(default) ||
                !root.try_get_local_rotation(out var default_local) ||
                !rotation_close(default_local, quaternion.identity, 0.001) ||
                !root.try_set_local_rotation(new quaternion(0f, 1e30f, 0f, 0f)) ||
                !root.try_get_local_rotation(out var huge_local) ||
                !rotation_close(huge_local, quaternion.euler(0f, 180f, 0f), 0.001) ||
                !root.try_set_local_rotation(new quaternion(0f, 1e-30f, 0f, 0f)) ||
                !root.try_get_local_rotation(out var tiny_local) ||
                !rotation_close(tiny_local, quaternion.euler(0f, 180f, 0f), 0.001) ||
                !root.try_set_local_rotation(q) ||
                !root.try_get_local_rotation(out var noop_before) ||
                !root.try_get_transform(out var noop_pose_before) ||
                !root.try_set_local_rotation(new quaternion(-noop_before.x, -noop_before.y, -noop_before.z, -noop_before.w)) ||
                !root.try_get_transform(out var noop_pose_after) ||
                !same_bits(noop_pose_before.rotation_degrees.x, noop_pose_after.rotation_degrees.x) ||
                !same_bits(noop_pose_before.rotation_degrees.y, noop_pose_after.rotation_degrees.y) ||
                !same_bits(noop_pose_before.rotation_degrees.z, noop_pose_after.rotation_degrees.z) ||
                !same_position_scale(noop_pose_before, noop_pose_after)) {
                return fail("rotation normalization or q/-q no-op contract failed");
            }
            if (!capture(root, out var invalid_local_before, out _, out var invalid_pose_before)) {
                return fail("invalid capture failed");
            }
            if (root.try_set_local_rotation(new quaternion(float.NaN, 0f, 0f, 1f), out var nan_status) ||
                nan_status != script_status.invalid_argument ||
                root.try_set_world_rotation(new quaternion(0f, float.PositiveInfinity, 0f, 1f), out var inf_status) ||
                inf_status != script_status.invalid_argument ||
                !capture(root, out var invalid_local_after, out _, out var invalid_pose_after) ||
                !same_linear(invalid_local_before, invalid_local_after) ||
                !same_position_scale(invalid_pose_before, invalid_pose_after)) {
                return fail("invalid quaternion input atomicity failed");
            }
            if (!rotation_close(quaternion.angle_axis(1000000000f, vector_3.up),
                                quaternion.angle_axis(-80f, vector_3.up), 0.001)) {
                return fail("large angle_axis reduction failed");
            }

            // Non-commutative composition and scale-independent logical world rotation.
            var parent_pose = transform_value.identity;
            parent_pose.rotation_degrees = new vector_3(0f, 90f, 0f);
            parent_pose.scale = new vector_3(2f, 1f, 3f);
            if (!tree.try_create_node(default, "Rotation Parent", parent_pose, out var parent) ||
                !tree.try_create_node(parent, "Rotation Child", new transform_value {
                    scale = new vector_3(0.5f, 1.5f, 0.7f), rotation_degrees = new vector_3(30f, 0f, 0f) },
                    out var child) ||
                !parent.try_set_local_rotation(quaternion.euler(0f, 90f, 0f)) ||
                !child.try_set_local_rotation(quaternion.euler(30f, 0f, 0f)) ||
                !child.try_get_world_rotation(out var child_world) ||
                !parent.try_get_world_rotation(out var parent_world)) {
                return fail("non-commutative setup failed");
            }
            var expected_world = parent_world * quaternion.euler(30f, 0f, 0f);
            if (!rotation_close(child_world, expected_world, 0.005) ||
                !vector_close(child_world * vector_3.forward,
                              parent_world * (quaternion.euler(30f, 0f, 0f) * vector_3.forward))) {
                return fail("non-commutative world rotation failed");
            }
            var scale_world_rotations = new List<quaternion>();
            foreach (var scale in new[] { new vector_3(1f, 1f, 1f), new vector_3(2f, 1f, 3f),
                                           new vector_3(-2f, 1f, 3f), new vector_3(-2f, -1f, 3f) }) {
                var scaled_pose = transform_value.identity;
                scaled_pose.rotation_degrees = new vector_3(0f, 90f, 0f);
                scaled_pose.scale = scale;
                if (!tree.try_create_node(default, "Scale Rotation Parent " + scale.x, scaled_pose, out var scaled_parent) ||
                    !tree.try_create_node(scaled_parent, "Scale Rotation Child " + scale.x,
                                          new transform_value {
                                              scale = new vector_3(1f, 1f, 1f),
                                              rotation_degrees = new vector_3(20f, 10f, 0f) },
                                          out var scaled_child) ||
                    !scaled_parent.try_set_local_rotation(quaternion.euler(0f, 90f, 0f)) ||
                    !scaled_child.try_set_local_rotation(quaternion.euler(20f, 10f, 0f)) ||
                    !scaled_child.try_get_world_rotation(out var scaled_world)) {
                    return fail("scale-independent world rotation failed");
                }
                if (!rotation_close(scaled_world, quaternion.euler(0f, 90f, 0f) * quaternion.euler(20f, 10f, 0f), 0.005)) {
                    return fail("scale-independent world rotation mismatch");
                }
                scale_world_rotations.Add(scaled_world);
            }
            for (var index = 1; index < scale_world_rotations.Count; ++index) {
                if (!rotation_close(scale_world_rotations[0], scale_world_rotations[index], 0.005)) {
                    return fail("parent scale changed logical world rotation");
                }
            }

            // World setter: preserve position/scale and read back the requested quaternion.
            if (!capture(child, out var child_local_before, out _, out var child_pose_before) ||
                !child.try_set_world_rotation(quaternion.euler(0f, 30f, 40f), out var world_set_status) ||
                world_set_status != script_status.success ||
                !child.try_get_world_rotation(out var child_world_after) ||
                !rotation_close(child_world_after, quaternion.euler(0f, 30f, 40f), 0.005) ||
                !capture(child, out var child_local_after, out _, out var child_pose_after) ||
                !same_position_scale(child_pose_before, child_pose_after) ||
                !same_translation(child_local_before, child_local_after) ||
                !child.try_get_local_rotation(out var child_local_rotation)) {
                return fail("world rotation setter failed");
            }
            var expected_local = quaternion.inverse(parent_world) * quaternion.euler(0f, 30f, 40f);
            if (!rotation_close(child_local_rotation, expected_local, 0.001)) {
                return fail("world setter local inverse failed");
            }
            // Negative-scale placement preserves position and signed scale while rotating.
            var negative_pose = transform_value.identity;
            negative_pose.position = new vector_3(2f, -3f, 1f);
            negative_pose.scale = new vector_3(-2f, 1f, 3f);
            negative_pose.rotation_degrees = new vector_3(15f, 25f, -10f);
            if (!tree.try_create_node(default, "Negative Scale Rotation", negative_pose, out var negative_node) ||
                !capture(negative_node, out var negative_before_local, out _, out var negative_before_pose) ||
                !negative_node.try_set_local_rotation(quaternion.euler(50f, -20f, 35f)) ||
                !capture(negative_node, out var negative_after_local, out _, out var negative_after_pose) ||
                !same_position_scale(negative_before_pose, negative_after_pose) ||
                !same_translation(negative_before_local, negative_after_local) ||
                !negative_node.try_get_local_rotation(out var negative_local_rotation) ||
                !rotation_close(negative_local_rotation, quaternion.euler(50f, -20f, 35f), 0.001)) {
                return fail("negative-scale rotation preservation failed");
            }

            // Euler singularities and 5,000 near-pole round trips.
            var singular_pitches = new[] { 0f, 45f, 89f, 89.9f, 89.99f, 89.999f, 90f, 90.001f,
                                           90.01f, 91f, 180f, 270f, 360f };
            foreach (var pitch in singular_pitches) {
                foreach (var sign in new[] { 1f, -1f }) {
                    var target = quaternion.euler(sign * pitch, 35f, 70f);
                    if (!root.try_set_local_rotation(target) || !root.try_get_local_rotation(out var actual) ||
                        !rotation_close(actual, target, 0.001)) {
                        return fail("Euler singularity round trip failed at " + (sign * pitch));
                    }
                }
            }
            var singular_random = new Random(20261218);
            for (var index = 0; index < 5000; ++index) {
                var pitch = (singular_random.Next(2) == 0 ? 1f : -1f) *
                            (89.9f + (float)singular_random.NextDouble() * 0.2f);
                var yaw = (float)(singular_random.NextDouble() * 360.0 - 180.0);
                var roll = (float)(singular_random.NextDouble() * 360.0 - 180.0);
                var target = quaternion.euler(pitch, yaw, roll);
                if (!root.try_set_local_rotation(target) || !root.try_get_local_rotation(out var actual)) {
                    return fail("near-pole random Euler round trip read failed " + index);
                }
                var singular_error = angle_degrees(actual, target);
                euler_max_error = Math.Max(euler_max_error, singular_error);
                euler_sum_error += singular_error;
                if (!rotation_close(actual, target, 0.001)) {
                    return fail("near-pole random Euler round trip failed " + index);
                }
            }

            // R2 review regression: large degree values must be reduced in double before the
            // matrix/quaternion conversions so logical and geometric orientations agree.
            var large_euler_values = new[] { 360f, -360f, 3600f, -3600f, 100000f, -100000f,
                                             1000000f, -1000000f, 1000000000f, -1000000000f };
            foreach (var large_value in large_euler_values) {
                var large_euler_variants = new[] {
                    new vector_3(large_value, 0f, 0f), new vector_3(0f, large_value, 0f),
                    new vector_3(0f, 0f, large_value),
                    new vector_3(large_value, -large_value, large_value * 0.5f)
                };
                var large_scales = new[] {
                    new vector_3(1f, 1f, 1f), new vector_3(2f, 0.5f, 1.5f),
                    new vector_3(-2f, -1f, 3f), new vector_3(0.00001f, 0.00002f, 0.00003f)
                };
                for (var variant_index = 0; variant_index < large_euler_variants.Length; ++variant_index) {
                    for (var scale_index = 0; scale_index < large_scales.Length; ++scale_index) {
                        var large_pose = transform_value.identity;
                        large_pose.rotation_degrees = large_euler_variants[variant_index];
                        large_pose.position = new vector_3(1.5f, -2.25f, 3.75f);
                        large_pose.scale = large_scales[scale_index];
                        var large_target = quaternion.euler(large_euler_variants[variant_index]);
                        if (!tree.try_create_node(default,
                                                  "Large Euler " + large_value + " " + variant_index + " " + scale_index,
                                                  large_pose, out var large_node) ||
                            !large_node.try_get_local_rotation(out var large_local) ||
                            !rotation_close(large_local, large_target, 0.001) ||
                            !large_node.try_get_world_rotation(out var large_world) ||
                            !rotation_close(large_world, large_target, 0.005) ||
                            !large_node.try_get_local_matrix(out var large_matrix) ||
                            !close_matrix(large_matrix, scene_math.local_matrix(large_pose))) {
                            return fail("large Euler matrix/quaternion consistency failed " + large_value);
                        }
                        if (scale_index == 0 &&
                            (!large_matrix.try_decompose(out _, out var large_matrix_rotation, out _) ||
                             !rotation_close(large_matrix_rotation, large_local, 0.005))) {
                            return fail("large Euler decomposed matrix orientation failed " + large_value);
                        }
                        if (!large_node.try_set_local_rotation(large_target) ||
                            !large_node.try_get_local_rotation(out var large_local_after) ||
                            !rotation_close(large_local_after, large_target, 0.001) ||
                            !large_node.try_set_world_rotation(large_target) ||
                            !large_node.try_get_world_rotation(out var large_world_after) ||
                            !rotation_close(large_world_after, large_target, 0.005)) {
                            return fail("large Euler setter/readback consistency failed " + large_value);
                        }
                    }
                }
            }

            // R1 final cleanup: Managed Runtime matrix paths share scene_math.local_matrix and
            // scene_math.rotation with cameras, lights and triggers.
            var runtime_pose = transform_value.identity;
            runtime_pose.position = new vector_3(3f, -4f, 5f);
            runtime_pose.rotation_degrees = new vector_3(1000000000f, -3600f, 360f);
            runtime_pose.scale = new vector_3(2f, 0.5f, -1.5f);
            if (!tree.try_create_node(default, "Runtime Matrix Node", runtime_pose, out var runtime_node) ||
                !runtime_node.try_get_local_matrix(out var runtime_node_matrix) ||
                !close_matrix(runtime_node_matrix, scene_math.local_matrix(runtime_pose))) {
                return fail("managed runtime local matrix differs from native");
            }
            var runtime_rotation_pose = transform_value.identity;
            runtime_rotation_pose.rotation_degrees = runtime_pose.rotation_degrees;
            if (!tree.try_create_node(default, "Runtime Rotation Node", runtime_rotation_pose, out var runtime_rotation_node) ||
                !runtime_rotation_node.try_get_local_matrix(out var runtime_rotation_matrix) ||
                !close_matrix(runtime_rotation_matrix, scene_math.rotation(runtime_pose.rotation_degrees))) {
                return fail("managed runtime rotation differs from native");
            }
            var runtime_camera_document = new scene_document();
            var runtime_camera_node = new document_node {
                local = runtime_pose, camera = true, main_camera = true, camera_fov = 45f, visible = true
            };
            runtime_camera_document.add_root(runtime_camera_node);
            if (!scene_cameras.try_pose(runtime_camera_document, runtime_camera_node, out var runtime_orbit) ||
                !float.IsFinite(runtime_orbit.target.x) || !float.IsFinite(runtime_orbit.target.y) ||
                !float.IsFinite(runtime_orbit.target.z) || !float.IsFinite(runtime_orbit.yaw_degrees) ||
                !float.IsFinite(runtime_orbit.pitch_degrees)) {
                return fail("managed runtime camera matrix path failed");
            }
            var runtime_light_document = new scene_document();
            var runtime_light_node = new document_node {
                local = runtime_pose, light = point_light_component.default_light, visible = true
            };
            runtime_light_document.add_root(runtime_light_node);
            var runtime_lights = scene_lights.collect(runtime_light_document);
            var runtime_matrix = scene_math.local_matrix(runtime_pose);
            if (runtime_lights.Length != 1 ||
                !vector_close(runtime_lights[0].position,
                              new vector_3(runtime_matrix.M41, runtime_matrix.M42, runtime_matrix.M43))) {
                return fail("managed runtime light matrix path failed");
            }
            if (!scene_triggers.contains(Matrix4x4.Identity, Vector3.Zero) ||
                scene_triggers.contains(Matrix4x4.Identity, new Vector3(1f, 0f, 0f))) {
                return fail("managed runtime trigger containment path failed");
            }

            // Own matrix shear: all rotation reads/writes refuse atomically.
            var shear_source_pose = transform_value.identity;
            var shear_child_pose = transform_value.identity;
            shear_child_pose.rotation_degrees = new vector_3(0f, 0f, 45f);
            shear_child_pose.position = new vector_3(1f, 2f, 3f);
            var shear_target_pose = transform_value.identity;
            shear_target_pose.scale = new vector_3(2f, 1f, 1f);
            if (!tree.try_create_node(default, "Rotation Shear Source", shear_source_pose, out var shear_source) ||
                !tree.try_create_node(shear_source, "Rotation Shear Child", shear_child_pose, out var shear_child) ||
                !tree.try_create_node(default, "Rotation Shear Target", shear_target_pose, out var shear_target) ||
                !shear_child.try_reparent(shear_target, true, out var shear_reparent_status) ||
                shear_reparent_status != script_status.success ||
                !capture(shear_child, out var shear_local_before, out var shear_world_before,
                         out var shear_pose_before) ||
                shear_local_before.try_decompose(out _, out _, out _) ||
                shear_child.try_get_local_rotation(out _, out var shear_local_status) ||
                shear_local_status != script_status.invalid_argument ||
                shear_child.try_set_local_rotation(quaternion.identity, out var shear_set_local_status) ||
                shear_set_local_status != script_status.invalid_argument ||
                shear_child.try_get_world_rotation(out _, out var shear_world_status) ||
                shear_world_status != script_status.invalid_argument ||
                shear_child.try_set_world_rotation(quaternion.identity, out var shear_set_world_status) ||
                shear_set_world_status != script_status.invalid_argument ||
                !capture(shear_child, out var shear_local_after, out var shear_world_after,
                         out var shear_pose_after) ||
                !same_pose(shear_pose_before, shear_pose_after) ||
                !same_matrix(shear_local_before, shear_local_after) ||
                !same_matrix(shear_world_before, shear_world_after)) {
                return fail("own local shear rotation rejection failed");
            }

            // R1 review regression: the same shear with a tiny 1e-5 Y scale must not be
            // accepted by the old max(1.0, ...) linear tolerance.
            var small_shear_variants = new[] {
                (parent: new vector_3(2f, 1f, 1f), rotation: new vector_3(0f, 0f, 45f),
                 scale: new vector_3(1f, 0.00001f, 1f)),
                (parent: new vector_3(1f, 2f, 1f), rotation: new vector_3(0f, 0f, 45f),
                 scale: new vector_3(0.00001f, 1f, 1f)),
                (parent: new vector_3(1f, 2f, 1f), rotation: new vector_3(45f, 0f, 0f),
                 scale: new vector_3(1f, 1f, 0.00001f))
            };
            for (var variant_index = 0; variant_index < small_shear_variants.Length; ++variant_index) {
                var variant = small_shear_variants[variant_index];
                var variant_parent_pose = transform_value.identity;
                variant_parent_pose.scale = variant.parent;
                var variant_child_pose = transform_value.identity;
                variant_child_pose.rotation_degrees = variant.rotation;
                variant_child_pose.scale = variant.scale;
                var variant_get_local = script_status.success;
                var variant_set_local = script_status.success;
                var variant_get_world = script_status.success;
                var variant_set_world = script_status.success;
                if (!tree.try_create_node(default, "Small Shear Parent " + variant_index, variant_parent_pose,
                                          out var variant_parent) ||
                    !tree.try_create_node(default, "Small Shear Child " + variant_index, variant_child_pose,
                                          out var variant_child) ||
                    !variant_child.try_reparent(variant_parent, true, out var variant_reparent_status) ||
                    variant_reparent_status != script_status.success ||
                    !capture(variant_child, out var variant_local_before, out var variant_world_before,
                             out var variant_pose_before) ||
                    variant_child.try_get_local_rotation(out _, out variant_get_local) ||
                    variant_get_local != script_status.invalid_argument ||
                    variant_child.try_set_local_rotation(quaternion.identity, out variant_set_local) ||
                    variant_set_local != script_status.invalid_argument ||
                    variant_child.try_get_world_rotation(out _, out variant_get_world) ||
                    variant_get_world != script_status.invalid_argument ||
                    variant_child.try_set_world_rotation(quaternion.identity, out variant_set_world) ||
                    variant_set_world != script_status.invalid_argument ||
                    !capture(variant_child, out var variant_local_after, out var variant_world_after,
                             out var variant_pose_after) ||
                    !same_pose(variant_pose_before, variant_pose_after) ||
                    !same_matrix(variant_local_before, variant_local_after) ||
                    !same_matrix(variant_world_before, variant_world_after)) {
                    return fail($"small-scale local shear rejection failed {variant_index} local={variant_get_local}/{variant_set_local} world={variant_get_world}/{variant_set_world}");
                }
            }

            // Legal tiny-scale pure TRS remains writable/readable.
            var tiny_rotation_pose = transform_value.identity;
            tiny_rotation_pose.rotation_degrees = new vector_3(20f, 30f, 40f);
            tiny_rotation_pose.scale = new vector_3(0.00001f, 0.00002f, 0.00003f);
            if (!tree.try_create_node(default, "Tiny Rotation TRS", tiny_rotation_pose, out var tiny_rotation_node) ||
                !tiny_rotation_node.try_set_local_rotation(quaternion.euler(15f, 25f, 35f)) ||
                !tiny_rotation_node.try_get_local_rotation(out var tiny_rotation_local) ||
                !rotation_close(tiny_rotation_local, quaternion.euler(15f, 25f, 35f), 0.001) ||
                !tiny_rotation_node.try_get_world_rotation(out var tiny_rotation_world) ||
                !rotation_close(tiny_rotation_world, quaternion.euler(15f, 25f, 35f), 0.005)) {
                return fail("legal tiny TRS rotation failed");
            }

            // A shear ancestor rejects World Rotation but the child's own Local Rotation remains usable.
            var ancestor_shear_child_pose = transform_value.identity;
            ancestor_shear_child_pose.rotation_degrees = new vector_3(10f, 20f, 30f);
            if (!tree.try_create_node(shear_child, "Ancestor Shear Child", ancestor_shear_child_pose,
                                      out var ancestor_shear_child) ||
                !ancestor_shear_child.try_get_local_rotation(out _) ||
                !ancestor_shear_child.try_set_local_rotation(quaternion.euler(5f, 10f, 15f)) ||
                ancestor_shear_child.try_get_world_rotation(out _, out var ancestor_get_world) ||
                ancestor_get_world != script_status.invalid_argument ||
                ancestor_shear_child.try_set_world_rotation(quaternion.identity, out var ancestor_set_world) ||
                ancestor_set_world != script_status.invalid_argument) {
                return fail("ancestor local shear rotation contract failed");
            }

            // Imported internal nodes are readable but read-only for rotation.
            if (!asset_manager.try_load("damaged-helmet", out var asset) || !asset.is_valid) {
                return fail("asset load failed");
            }
            try {
                var asset_local_status = script_status.success;
                var asset_world_status = script_status.success;
                var asset_set_local_status = script_status.success;
                var asset_set_world_status = script_status.success;
                if (!tree.try_bind_asset(default, asset, transform_value.identity, out var asset_root) ||
                    !asset_root.try_get_child_count(out var asset_child_count) || asset_child_count == 0 ||
                    !asset_root.try_get_child(0, out var asset_child) ||
                    !asset_child.try_get_local_matrix(out var asset_local_before, out _) ||
                    !asset_child.try_get_local_rotation(out var asset_local_rotation, out asset_local_status) ||
                    !asset_child.try_get_world_rotation(out var asset_world_rotation, out asset_world_status) ||
                    !double.IsFinite(angle_degrees(asset_local_rotation, quaternion.identity)) ||
                    !double.IsFinite(angle_degrees(asset_world_rotation, quaternion.identity)) ||
                    asset_child.try_set_local_rotation(quaternion.identity, out asset_set_local_status) ||
                    asset_set_local_status != script_status.invalid_node ||
                    asset_child.try_set_world_rotation(quaternion.identity, out asset_set_world_status) ||
                    asset_set_world_status != script_status.invalid_node ||
                    !asset_child.try_get_local_matrix(out var asset_local_after, out _) ||
                    !same_linear(asset_local_before, asset_local_after)) {
                    return fail($"read-only imported rotation contract failed local_status={asset_local_status} world_status={asset_world_status} local_set={asset_set_local_status} world_set={asset_set_world_status}");
                }
            } finally {
                asset_manager.release(asset);
            }

            // Script detach/reattach and destroyed tree lifecycle.
            var nodes = new scene_nodes(tree, new[] { root });
            try {
                var script = new context_script();
                var scene_id = tree.native_handle ^ 0x630000000UL;
                script.bind(scene_id, root.handle);
                script.nodes = nodes;
                var script_root = script.node;
                if (!script_root.try_set_local_rotation(quaternion.euler(5f, 10f, 15f)) ||
                    !script_root.try_get_local_rotation(out _) ||
                    !script_root.try_set_world_rotation(quaternion.euler(10f, 20f, 30f)) ||
                    !script_root.try_get_world_rotation(out _)) {
                    return fail("script context rotation failed");
                }
                script.unbind();
                if (script_root.try_get_local_rotation(out _, out var detached_local_status) ||
                    detached_local_status != script_status.invalid_node ||
                    script_root.try_set_world_rotation(quaternion.identity, out var detached_world_status) ||
                    detached_world_status != script_status.invalid_node) {
                    return fail("detached script rotation accepted");
                }
                script.bind(scene_id + 1, root.handle);
                script.nodes = nodes;
                var reattached = script.node;
                if (script_root.is_alive() || !reattached.is_alive() ||
                    !reattached.try_get_local_rotation(out _)) {
                    return fail("reattached script rotation failed");
                }
                script.unbind();
            } finally {
                nodes.Dispose();
            }
            if (!other_tree!.destroy() ||
                foreign.try_get_world_rotation(out _, out var destroyed_status) ||
                destroyed_status != script_status.invalid_argument) {
                return fail("destroyed tree rotation contract failed");
            }

            // Random hierarchy: 10,000 local writes, 10,000 world writes, 5,000 chain
            // recompositions, 5,000 non-uniform/negative scale combos, 1,000 failure atomics.
            var random = new Random(20261217);
            var random_nodes = new List<node_id>();
            double chain_max_error = 0.0;
            double chain_sum_error = 0.0;
            double local_max_error = 0.0;
            double local_sum_error = 0.0;
            double world_max_error = 0.0;
            double world_sum_error = 0.0;
            for (var chain_index = 0; chain_index < 9; ++chain_index) {
                var random_parent = chain_index == 0 ? default : random_nodes[chain_index - 1];
                if (!tree.try_create_node(random_parent, "Rotation Random Chain " + chain_index,
                                          random_pose(random), out var chain_node)) {
                    return fail("random chain setup failed");
                }
                random_nodes.Add(chain_node);
            }
            for (var random_index = 0; random_index < 24; ++random_index) {
                var random_parent = random.Next(5) == 0 ? default : random_nodes[random.Next(random_nodes.Count)];
                if (!tree.try_create_node(random_parent, "Rotation Random " + random_index,
                                          random_pose(random), out var random_node)) {
                    return fail("random tree setup failed");
                }
                random_nodes.Add(random_node);
            }
            for (var query_index = 0; query_index < 5000; ++query_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!node.try_get_world_rotation(out var actual_world)) {
                    return fail("random world rotation read failed " + query_index);
                }
                var expected = quaternion.identity;
                var current = node;
                var depth = 0;
                while (current.is_valid) {
                    if (!current.try_get_local_rotation(out var local) ||
                        !current.try_get_parent(out var chain_parent, out _)) {
                        return fail("random rotation chain read failed " + query_index);
                    }
                    expected = local * expected;
                    current = chain_parent;
                    if (++depth > 512) { return fail("random rotation chain cycle"); }
                }
                var chain_error = angle_degrees(actual_world, expected);
                chain_max_error = Math.Max(chain_max_error, chain_error);
                chain_sum_error += chain_error;
                if (!rotation_close(actual_world, expected, 0.005)) {
                    return fail("random chain world rotation mismatch " + query_index);
                }
            }
            for (var write_index = 0; write_index < 10000; ++write_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                var target = random_rotation(random);
                if (!capture(node, out var local_before, out _, out var pose_before) ||
                    !node.try_set_local_rotation(target, out var set_status) ||
                    set_status != script_status.success ||
                    !node.try_get_local_rotation(out var actual) ||
                    !capture(node, out var local_after, out _, out var pose_after) ||
                    !same_position_scale(pose_before, pose_after) ||
                    !same_translation(local_before, local_after)) {
                    return fail("random local rotation write failed " + write_index);
                }
                {
                    var local_error = angle_degrees(actual, target);
                    local_max_error = Math.Max(local_max_error, local_error);
                    local_sum_error += local_error;
                    if (!rotation_close(actual, target, 0.001)) {
                        return fail("random local rotation precision failed " + write_index);
                    }
                }
            }
            for (var write_index = 0; write_index < 10000; ++write_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                var target = random_rotation(random);
                if (!capture(node, out var local_before, out _, out var pose_before) ||
                    !node.try_set_world_rotation(target, out var set_status) ||
                    set_status != script_status.success ||
                    !node.try_get_world_rotation(out var actual) ||
                    !capture(node, out var local_after, out _, out var pose_after) ||
                    !same_position_scale(pose_before, pose_after) ||
                    !same_translation(local_before, local_after)) {
                    return fail("random world rotation write failed " + write_index);
                }
                {
                    var world_error = angle_degrees(actual, target);
                    world_max_error = Math.Max(world_max_error, world_error);
                    world_sum_error += world_error;
                    if (!rotation_close(actual, target, 0.005)) {
                        return fail("random world rotation precision failed " + write_index);
                    }
                }
            }
            var scale_variants = new[] {
                new vector_3(2f, 0.5f, -1.5f), new vector_3(-2f, 3f, 1f),
                new vector_3(0.25f, -1.5f, 2.5f), new vector_3(-0.5f, -2f, 1.25f)
            };
            for (var combo_index = 0; combo_index < 5000; ++combo_index) {
                var pose_variant = transform_value.identity;
                pose_variant.scale = scale_variants[combo_index % scale_variants.Length];
                pose_variant.rotation_degrees = new vector_3(10f + combo_index % 50, -20f, 30f);
                if (!tree.try_create_node(default, "Rotation Scale Combo " + combo_index, pose_variant,
                                          out var combo_node) ||
                    !combo_node.try_set_local_rotation(random_rotation(random)) ||
                    !combo_node.try_get_local_rotation(out var combo_local) ||
                    !combo_node.try_set_world_rotation(random_rotation(random)) ||
                    !combo_node.try_get_world_rotation(out var combo_world)) {
                    return fail("non-uniform/negative scale rotation combo failed " + combo_index);
                }
            }
            host_logger.write($"Game: node rotation errors local_max={local_max_error:F6} local_avg={local_sum_error / 10000.0:F6} world_max={world_max_error:F6} world_avg={world_sum_error / 10000.0:F6} chain_max={chain_max_error:F6} chain_avg={chain_sum_error / 5000.0:F6} euler_max={euler_max_error:F6} euler_avg={euler_sum_error / 5000.0:F6}");
            for (var fail_index = 0; fail_index < 1000; ++fail_index) {
                var node = random_nodes[random.Next(random_nodes.Count)];
                if (!capture(node, out var local_before, out _, out var pose_before)) {
                    return fail("rotation atomic capture failed");
                }
                quaternion invalid = fail_index % 3 == 0
                    ? new quaternion(float.NaN, 0f, 0f, 1f)
                    : fail_index % 3 == 1
                        ? new quaternion(0f, float.PositiveInfinity, 0f, 1f)
                        : new quaternion(0f, 0f, float.NegativeInfinity, 1f);
                var world_write = fail_index % 2 == 0;
                if (world_write) {
                    if (node.try_set_world_rotation(invalid, out var status) ||
                        status != script_status.invalid_argument) {
                        return fail("invalid world rotation accepted " + fail_index);
                    }
                } else {
                    if (node.try_set_local_rotation(invalid, out var status) ||
                        status != script_status.invalid_argument) {
                        return fail("invalid local rotation accepted " + fail_index);
                    }
                }
                if (!capture(node, out var local_after, out _, out var pose_after) ||
                    !same_linear(local_before, local_after) ||
                    !same_position_scale(pose_before, pose_after)) {
                    return fail("invalid rotation atomicity failed " + fail_index);
                }
            }

            // 100,000 repeated local rotations: measure final drift and non-rotation fields.
            var drift_pose = transform_value.identity;
            drift_pose.position = new vector_3(2f, 3f, 4f);
            drift_pose.scale = new vector_3(1.5f, -0.75f, 2f);
            if (!tree.try_create_node(default, "Rotation Drift", drift_pose, out var drift_node) ||
                !capture(drift_node, out var drift_local_before, out _, out var drift_pose_before) ||
                !drift_node.try_set_local_rotation(quaternion.identity)) {
                return fail("drift setup failed");
            }
            var drift_delta = quaternion.euler(0f, 0.01f, 0f);
            for (var index = 0; index < 100000; ++index) {
                if (!drift_node.try_get_local_rotation(out var current) ||
                    !drift_node.try_set_local_rotation(drift_delta * current)) {
                    return fail("drift update failed " + index);
                }
            }
            if (!drift_node.try_get_local_rotation(out var drift_final) ||
                !capture(drift_node, out var drift_local_after, out _, out var drift_pose_after)) {
                return fail("drift final read failed");
            }
            var drift_error = angle_degrees(drift_final, quaternion.euler(0f, 1000f, 0f));
            var drift_length_error = Math.Abs(Math.Sqrt((double)drift_final.x * drift_final.x +
                                                        (double)drift_final.y * drift_final.y +
                                                        (double)drift_final.z * drift_final.z +
                                                        (double)drift_final.w * drift_final.w) - 1.0);
            host_logger.write($"Game: node rotation drift angle_degrees={drift_error:F6} length_error={drift_length_error:F9}");
            // Drift is a measurement, not a per-write 0.001/0.005 degree acceptance target:
            // 100,000 Euler round trips are allowed a coarse regression guard of 1 degree here.
            if (drift_error > 1.0 || drift_length_error > 1e-5 ||
                !same_position_scale(drift_pose_before, drift_pose_after) ||
                !same_translation(drift_local_before, drift_local_after)) {
                return fail("incremental rotation drift contract failed");
            }

            if (tree.destroy()) { return fail("active rotation tree destroy unexpectedly succeeded"); }
            if (!root.is_alive() || !root.try_set_local_rotation(quaternion.identity)) {
                return fail("active destroy failure invalidated rotation");
            }
            host_logger.write("Game: node rotation selftest passed");
            return script_status.success;
        }
    }
}
