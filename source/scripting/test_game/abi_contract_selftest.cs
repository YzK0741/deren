using deren.scripting;
using deren.runtime;
using System;
using System.Runtime.InteropServices;

namespace deren {
    // `--abi-contract-selftest <absent|legacy|full>`: checks the unified module resolver directly and
    // then the optional node_bounds, asset_catalog and render_settings modules. The fake host
    // selects the module mode; this side only states what each mode must expose.
    internal static unsafe class abi_contract_selftest {
        internal static string? mode;
        private static bool checked_once;
        private static int fake_mode;
        private static byte* fake_table;
        private static nint* fake_node_transform_table;
        private static int fake_node_transform_mode;
        private static int fake_node_transform_calls;

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_parent(ulong tree, node_handle node, node_handle* parent) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            parent->value = (1UL << 32) | 7UL;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_local(ulong tree, node_handle node, float* matrix) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            matrix[0] = 2f;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_world(ulong tree, node_handle node, float* matrix) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            matrix[0] = 3f;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_position(ulong tree, node_handle node, float* position) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            position[0] = 4f;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_set_world(ulong tree, node_handle node, vector_3* position) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_get_local(ulong tree, node_handle node, vector_3* position) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            position[0] = new vector_3(5f, 6f, 7f);
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_set_local(ulong tree, node_handle node, vector_3* position) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_get_local_rotation(ulong tree, node_handle node, float* rotation) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            rotation[0] = 0f; rotation[1] = 0f; rotation[2] = 0f; rotation[3] = 1f;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_set_local_rotation(ulong tree, node_handle node, float* rotation) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_get_world_rotation(ulong tree, node_handle node, float* rotation) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            rotation[0] = 0f; rotation[1] = 0f; rotation[2] = 0f; rotation[3] = 1f;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_set_world_rotation(ulong tree, node_handle node, float* rotation) {
            ++fake_node_transform_calls;
            if (fake_node_transform_mode == 8) { return script_status.script_failure; }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_node_transform_get_module(uint module, void** table, uint* byte_size) {
            *table = null;
            *byte_size = 0;
            if (module != (uint)native_module.node_transform) {
                return script_status.module_unavailable;
            }
            switch (fake_node_transform_mode) {
                case 0:
                    return script_status.module_unavailable;
                case 1:
                    return script_status.success;
                case 2:
                    *table = fake_node_transform_table;
                    *byte_size = 7;
                    return script_status.success;
                case 3:
                    *table = fake_node_transform_table;
                    *byte_size = (uint)sizeof(nint);
                    return script_status.success;
                case 4:
                case 8:
                    *table = fake_node_transform_table;
                    *byte_size = 4u * (uint)sizeof(nint);
                    return script_status.success;
                case 5:
                    *table = fake_node_transform_table;
                    *byte_size = 6u * (uint)sizeof(nint);
                    return script_status.success;
                case 6:
                    *table = fake_node_transform_table;
                    *byte_size = 2u * (uint)sizeof(nint);
                    return script_status.success;
                case 7:
                    *table = fake_node_transform_table;
                    *byte_size = 3u * (uint)sizeof(nint);
                    return script_status.success;
                case 9:
                    *table = (byte*)fake_node_transform_table + 1;
                    *byte_size = 4u * (uint)sizeof(nint);
                    return script_status.success;
                case 10:
                    *table = fake_node_transform_table;
                    *byte_size = 8u * (uint)sizeof(nint);
                    return script_status.success;
                case 11:
                    *table = fake_node_transform_table;
                    *byte_size = 12u * (uint)sizeof(nint);
                    return script_status.success;
                default:
                    return script_status.invalid_argument;
            }
        }

        internal static script_status initialize(managed_api* scripts) {
            scripts->update = &update;
            scripts->stop = &stop;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status fake_get_module(uint module, void** table, uint* byte_size) {
            *table = null;
            *byte_size = 0;
            if (module == 999) {
                return script_status.module_unavailable;
            }
            switch (fake_mode) {
                case 0:
                    *table = fake_table;
                    *byte_size = 16;
                    return script_status.module_unavailable;
                case 1:
                    return script_status.success;
                case 2:
                    *table = fake_table;
                    *byte_size = 7;
                    return script_status.success;
                case 3:
                    *table = fake_table;
                    *byte_size = 16;
                    return script_status.success;
                default:
                    return script_status.invalid_argument;
            }
        }

        private static bool check_resolve(native_api* api, script_status expected, bool has_table, uint expected_size) {
            var status = native_module_resolver.resolve(api, native_module.scene, 8, out var table, out var size);
            return status == expected && (has_table ? table != null && size == expected_size
                                                    : table == null && size == 0);
        }

        private static bool check_layouts() {
            return Marshal.SizeOf<utf8_view>() == 2 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(utf8_view), "length").ToInt32() == IntPtr.Size &&
                   Marshal.SizeOf<node_handle>() == sizeof(ulong) &&
                   Marshal.SizeOf<vector_3>() == 12 &&
                   Marshal.SizeOf<transform_value>() == 36 &&
                   Marshal.OffsetOf(typeof(transform_value), "rotation_degrees").ToInt32() == 12 &&
                   Marshal.OffsetOf(typeof(transform_value), "scale").ToInt32() == 24 &&
                   Marshal.SizeOf<native_api>() == 8 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(native_api), "get_module").ToInt32() == IntPtr.Size &&
                   Marshal.OffsetOf(typeof(scene_api_layout), "set_transform").ToInt32() == IntPtr.Size &&
                   Marshal.OffsetOf(typeof(scene_api_layout), "destroy_roots").ToInt32() == 79 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(ui_api_layout), "wants_mouse").ToInt32() == 8 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(render_settings_api.render_settings_api_layout), "set_subtilis").ToInt32() ==
                   14 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(render_settings_api.render_settings_api_layout), "query_feature").ToInt32() ==
                   26 * IntPtr.Size &&
                   Marshal.OffsetOf(typeof(render_settings_api.render_settings_api_layout), "set_upscale_filter").ToInt32() ==
                   27 * IntPtr.Size;
        }

        private static script_status run() {
            if (!check_layouts()) {
                return script_status.script_failure;
            }
            var storage = stackalloc byte[32];
            fake_table = storage;
            if (!check_resolve((native_api*)null, script_status.module_unavailable, false, 0)) {
                return script_status.script_failure;
            }
            var empty = default(native_api);
            if (!check_resolve(&empty, script_status.module_unavailable, false, 0)) {
                return script_status.script_failure;
            }
            var fake = default(native_api);
            fake.get_module = &fake_get_module;
            fake_mode = 0;
            if (!check_resolve(&fake, script_status.module_unavailable, false, 0)) {
                return script_status.script_failure;
            }
            fake_mode = 1;
            if (!check_resolve(&fake, script_status.module_invalid, false, 0)) {
                return script_status.script_failure;
            }
            fake_mode = 2;
            if (!check_resolve(&fake, script_status.module_invalid, false, 0)) {
                return script_status.script_failure;
            }
            fake_mode = 3;
            if (!check_resolve(&fake, script_status.success, true, 16)) {
                return script_status.script_failure;
            }
            var core = managed_bootstrap.core;
            var unknown_status = native_module_resolver.resolve(&core, (native_module)999, 0, out var unknown_table,
                                                                out var unknown_size);
            if (unknown_status != script_status.module_unavailable || unknown_table != null || unknown_size != 0) {
                return script_status.script_failure;
            }
            // Re-initializing after a failed resolve must not leave pointers from the previous table.
            if (scene_api.initialize(&core) != script_status.success || !scene_api.is_ready()) {
                return script_status.script_failure;
            }
            fake_mode = 0;
            if (scene_api.initialize(&fake) != script_status.module_unavailable || scene_api.is_ready()) {
                return script_status.script_failure;
            }
            if (scene_api.initialize(&core) != script_status.success || !scene_api.is_ready()) {
                return script_status.script_failure;
            }
            if (collision_api.initialize(&core) != script_status.success || !collision_api.is_ready()) {
                return script_status.script_failure;
            }
            if (collision_api.initialize(&fake) != script_status.module_unavailable || collision_api.is_ready()) {
                return script_status.script_failure;
            }
            if (collision_api.initialize(&core) != script_status.success || !collision_api.is_ready()) {
                return script_status.script_failure;
            }
            if (!render_settings_api.is_ready()) {
                return script_status.script_failure;
            }
            if (!render_settings.post.set_bloom(0.5f, 0.2f, out var render_status) ||
                render_status != script_status.success ||
                !render_settings.subtilis.set(true, out render_status) ||
                render_status != script_status.success ||
                !render_settings.visibility_buffer.set(true, out render_status) ||
                render_status != script_status.success ||
                !render_settings.software_raster.set(true, out render_status) ||
                render_status != script_status.success ||
                !render_settings.ray_tracing.set_reflections(true, out render_status) ||
                render_status != script_status.success ||
                !render_settings.ray_tracing.set_reflection_samples(2, out render_status) ||
                render_status != script_status.success ||
                !render_settings.fsr.set(true, out render_status) ||
                render_status != script_status.success) {
                return script_status.script_failure;
            }
            if (!render_settings.visibility_buffer.try_get_status(out var visibility_status, out render_status) ||
                render_status != script_status.success || !visibility_status.requested || !visibility_status.available ||
                !render_settings.subtilis.try_get_status(out var subtilis_status, out render_status) ||
                render_status != script_status.success || !subtilis_status.requested || !subtilis_status.available ||
                !render_settings.software_raster.try_get_status(out var software_status, out render_status) ||
                render_status != script_status.success || !software_status.requested || !software_status.available ||
                !render_settings.ray_tracing.try_get_status(out var tracing_status, out render_status) ||
                render_status != script_status.success || !tracing_status.shadows.requested ||
                !tracing_status.shadows.available || !tracing_status.reflections.requested ||
                !tracing_status.reflections.available) {
                return script_status.script_failure;
            }
            // The optional render_settings table must fail cleanly when the fake native_api has no
            // module, while the old settings fall back to the legacy scene_api entries.
            fake_mode = 0;
            if (render_settings_api.initialize(&fake) != script_status.module_unavailable ||
                render_settings_api.is_ready() ||
                !render_settings_api.should_use_legacy_fallback ||
                render_settings_api.assign_subtilis(true) != script_status.module_unavailable) {
                return script_status.script_failure;
            }
            if (!render_settings.post.set_bloom(0.5f, 0.2f, out var fallback_status) ||
                fallback_status != script_status.success) {
                return script_status.script_failure;
            }
            // A malformed table is not "module absent": no legacy fallback may run for it.
            fake_mode = 3;
            if (render_settings_api.initialize(&fake) != script_status.module_invalid ||
                render_settings_api.is_ready() || render_settings_api.should_use_legacy_fallback ||
                render_settings_api.assign_subtilis(true) != script_status.module_invalid ||
                render_settings.post.set_bloom(0.5f, 0.2f, out var invalid_status) ||
                invalid_status != script_status.module_invalid) {
                return script_status.script_failure;
            }
            // Re-initialization and shutdown must clear both the table and the fallback permission.
            if (render_settings_api.initialize(&core) != script_status.success || !render_settings_api.is_ready()) {
                return script_status.script_failure;
            }
            render_settings_api.shutdown();
            if (render_settings_api.is_ready() || render_settings_api.should_use_legacy_fallback ||
                render_settings_api.assign_subtilis(true) != script_status.module_unavailable ||
                render_settings.post.set_bloom(0.5f, 0.2f, out var shutdown_status) ||
                shutdown_status != script_status.module_unavailable) {
                return script_status.script_failure;
            }
            if (render_settings_api.initialize(&core) != script_status.success || !render_settings_api.is_ready() ||
                render_settings_api.should_use_legacy_fallback) {
                return script_status.script_failure;
            }

            // Prefix-compatible node_transform table contract, on a synthetic fake native_api.
            var nt_entries = stackalloc nint[12];
            nt_entries[0] = (nint)(delegate* unmanaged<ulong, node_handle, node_handle*, script_status>)&fake_node_transform_parent;
            nt_entries[1] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_local;
            nt_entries[2] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_world;
            nt_entries[3] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_position;
            nt_entries[4] = (nint)(delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)&fake_node_transform_set_world;
            nt_entries[5] = (nint)(delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)&fake_node_transform_get_local;
            nt_entries[6] = (nint)(delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)&fake_node_transform_set_local;
            nt_entries[7] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_get_local_rotation;
            nt_entries[8] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_set_local_rotation;
            nt_entries[9] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_get_world_rotation;
            nt_entries[10] = (nint)(delegate* unmanaged<ulong, node_handle, float*, script_status>)&fake_node_transform_set_world_rotation;
            nt_entries[11] = 0;
            fake_node_transform_table = nt_entries;
            var nt_fake = default(native_api);
            nt_fake.get_module = &fake_node_transform_get_module;
            var nt_parent = default(node_handle);
            var nt_matrix = new matrix_4x4();
            var nt_position = new vector_3();
            var nt_rotation = stackalloc float[4];
            fake_node_transform_mode = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.module_unavailable ||
                node_transform_api.is_ready() || !node_transform_api.should_use_space_world_fallback ||
                !node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_parent(1, default, &nt_parent) != script_status.module_unavailable ||
                fake_node_transform_calls != 0) {
                host_logger.write("abi contract: node_transform absent table contract failed");
                return script_status.script_failure;
            }
            node_transform_api.shutdown();
            if (node_transform_api.is_ready() || node_transform_api.should_use_space_world_fallback ||
                node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_parent(1, default, &nt_parent) != script_status.module_unavailable) {
                host_logger.write("abi contract: node_transform shutdown contract failed");
                return script_status.script_failure;
            }
            foreach (var nt_invalid_mode in new[] { 1, 2, 9 }) {
                fake_node_transform_mode = nt_invalid_mode;
                if (node_transform_api.initialize(&nt_fake) != script_status.module_invalid ||
                    node_transform_api.is_ready() || node_transform_api.should_use_space_world_fallback ||
                    node_transform_api.should_use_space_world_position_fallback ||
                    node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) !=
                    script_status.module_invalid || fake_node_transform_calls != 0) {
                    host_logger.write($"abi contract: node_transform invalid table {nt_invalid_mode} failed");
                    return script_status.script_failure;
                }
            }
            nt_entries[0] = 0;
            fake_node_transform_mode = 3;
            if (node_transform_api.initialize(&nt_fake) != script_status.module_invalid ||
                node_transform_api.is_ready() || node_transform_api.should_use_space_world_fallback ||
                fake_node_transform_calls != 0) {
                host_logger.write("abi contract: node_transform null required entry failed");
                return script_status.script_failure;
            }
            nt_entries[0] = (nint)(delegate* unmanaged<ulong, node_handle, node_handle*, script_status>)&fake_node_transform_parent;
            fake_node_transform_mode = 4;
            fake_node_transform_calls = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                node_transform_api.should_use_space_world_fallback ||
                node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_parent(1, default, &nt_parent) != script_status.success ||
                node_transform_api.read_local_matrix(1, default, (float*)&nt_matrix) != script_status.success ||
                node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) != script_status.success ||
                node_transform_api.read_world_position(1, default, (float*)&nt_position) != script_status.success ||
                node_transform_api.write_world_position(1, default, &nt_position) != script_status.module_unavailable ||
                node_transform_api.read_local_position(1, default, &nt_position) != script_status.module_unavailable ||
                node_transform_api.write_local_position(1, default, &nt_position) != script_status.module_unavailable ||
                node_transform_api.read_local_rotation(1, default, nt_rotation) != script_status.module_unavailable ||
                node_transform_api.write_local_rotation(1, default, nt_rotation) != script_status.module_unavailable ||
                node_transform_api.read_world_rotation(1, default, nt_rotation) != script_status.module_unavailable ||
                node_transform_api.write_world_rotation(1, default, nt_rotation) != script_status.module_unavailable ||
                fake_node_transform_calls != 4) {
                host_logger.write("abi contract: node_transform minimum table failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 5;
            fake_node_transform_calls = 0;
            nt_position = new vector_3();
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                node_transform_api.should_use_space_world_fallback ||
                node_transform_api.write_world_position(1, default, &nt_position) != script_status.success ||
                node_transform_api.read_local_position(1, default, &nt_position) != script_status.success ||
                nt_position.x != 5f || nt_position.y != 6f || nt_position.z != 7f ||
                node_transform_api.write_local_position(1, default, &nt_position) != script_status.module_unavailable ||
                fake_node_transform_calls != 2) {
                host_logger.write("abi contract: node_transform six-entry prefix failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 6;
            fake_node_transform_calls = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                !node_transform_api.should_use_space_world_fallback ||
                !node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_parent(1, default, &nt_parent) != script_status.success ||
                node_transform_api.read_local_matrix(1, default, (float*)&nt_matrix) != script_status.success ||
                node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) !=
                script_status.module_unavailable ||
                node_transform_api.read_world_position(1, default, (float*)&nt_position) !=
                script_status.module_unavailable || fake_node_transform_calls != 2) {
                host_logger.write("abi contract: node_transform two-entry prefix failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 7;
            fake_node_transform_calls = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                node_transform_api.should_use_space_world_fallback ||
                !node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) != script_status.success ||
                node_transform_api.read_world_position(1, default, (float*)&nt_position) !=
                script_status.module_unavailable || fake_node_transform_calls != 1) {
                host_logger.write("abi contract: node_transform three-entry prefix failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 8;
            fake_node_transform_calls = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.success ||
                node_transform_api.should_use_space_world_fallback ||
                node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) != script_status.script_failure ||
                fake_node_transform_calls != 1) {
                host_logger.write("abi contract: node_transform native failure contract failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 10;
            fake_node_transform_calls = 0;
            nt_position = new vector_3();
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                node_transform_api.should_use_space_world_fallback ||
                node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.write_world_position(1, default, &nt_position) != script_status.success ||
                node_transform_api.read_local_position(1, default, &nt_position) != script_status.success ||
                nt_position.x != 5f || nt_position.y != 6f || nt_position.z != 7f ||
                node_transform_api.write_local_position(1, default, &nt_position) != script_status.success ||
                fake_node_transform_calls != 3) {
                host_logger.write("abi contract: node_transform full seven-entry extended table failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 11;
            fake_node_transform_calls = 0;
            if (node_transform_api.initialize(&nt_fake) != script_status.success || !node_transform_api.is_ready() ||
                node_transform_api.should_use_space_world_fallback ||
                node_transform_api.should_use_space_world_position_fallback ||
                node_transform_api.read_local_rotation(1, default, nt_rotation) != script_status.success ||
                node_transform_api.write_local_rotation(1, default, nt_rotation) != script_status.success ||
                node_transform_api.read_world_rotation(1, default, nt_rotation) != script_status.success ||
                node_transform_api.write_world_rotation(1, default, nt_rotation) != script_status.success ||
                fake_node_transform_calls != 4) {
                host_logger.write("abi contract: node_transform full eleven-entry extended table failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 4;
            if (node_transform_api.initialize(&nt_fake) != script_status.success) {
                return script_status.script_failure;
            }
            node_transform_api.shutdown();
            fake_node_transform_calls = 0;
            if (node_transform_api.read_parent(1, default, &nt_parent) != script_status.module_unavailable ||
                node_transform_api.read_world_matrix(1, default, (float*)&nt_matrix) !=
                script_status.module_unavailable || fake_node_transform_calls != 0) {
                host_logger.write("abi contract: node_transform post-shutdown call failed");
                return script_status.script_failure;
            }
            fake_node_transform_mode = 1;
            node_transform_api.initialize(&nt_fake);
            fake_node_transform_calls = 0;
            if (node_transform_api.read_parent(1, default, &nt_parent) != script_status.module_invalid ||
                fake_node_transform_calls != 0) {
                host_logger.write("abi contract: node_transform stale pointer contract failed");
                return script_status.script_failure;
            }
            if (node_transform_api.initialize(&core) != script_status.module_unavailable) {
                return script_status.script_failure;
            }

            if (!scene_tree.try_create(out var dead) || dead == null) {
                host_logger.write("abi contract: dead tree create failed");
                return script_status.script_failure;
            }
            if (!dead.destroy()) {
                host_logger.write("abi contract: dead tree destroy failed");
                return script_status.script_failure;
            }
            var dead_status = dead.query_node_space(new node_id(default(node_handle)), out _, out _);
            if (dead_status != script_status.invalid_argument) {
                host_logger.write($"abi contract: dead tree query status was {dead_status}");
                return script_status.script_failure;
            }
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            var local = new transform_value { scale = new vector_3 { x = 1.0f, y = 1.0f, z = 1.0f } };
            if (!created.try_create_node(default, "abi-contract", local, out var node) || !node.is_valid) {
                return script_status.script_failure;
            }
            if (created.query_node_space(new node_id(default(node_handle)), out _, out _) !=
                script_status.invalid_node) {
                return script_status.script_failure;
            }
            var absent = mode == "absent";
            var bounds_ok = created.try_get_bounds(node, out var center, out var radius);
            if (absent || mode == "invalid_table" || mode == "bad_size") {
                var expected_query = absent ? script_status.module_unavailable : script_status.module_invalid;
                if (bounds_ok || created.try_pick_node(default, default, out _) ||
                    created.query_node_space(node, out _, out _) != expected_query) {
                    return script_status.script_failure;
                }
            } else {
                if (!bounds_ok || radius != 4.5f || center.x != 1.5f || center.y != 2.5f || center.z != 3.5f) {
                    return script_status.script_failure;
                }
                if (mode == "legacy") {
                    if (created.try_pick_node(default, default, out _) ||
                        created.query_node_space(node, out _, out _) != script_status.module_unavailable) {
                        return script_status.script_failure;
                    }
                } else if (mode == "space_absent") {
                    if (!created.try_pick_node(default, default, out _) ||
                        created.query_node_space(node, out _, out _) != script_status.module_unavailable) {
                        return script_status.script_failure;
                    }
                } else if (mode == "space_failure") {
                    if (!created.try_pick_node(default, default, out _) ||
                        created.query_node_space(node, out _, out _) != script_status.script_failure) {
                        return script_status.script_failure;
                    }
                } else {
                    if (!created.try_pick_node(default, default, out var hit) || !hit.is_valid ||
                        created.query_node_space(node, out var world, out var parent) != script_status.success ||
                        world.M11 != 1.0f || world.M44 != 1.0f || parent.M11 != 1.0f || parent.M44 != 1.0f) {
                        return script_status.script_failure;
                    }
                }
            }
            // node_transform is absent in this fake host. Only world matrix/position may fall back to
            // node_bounds.space; local matrix and parent have no fallback. Native errors are preserved.
            var fallback_parent = node.try_get_parent(out _, out var fallback_parent_status);
            var fallback_local = node.try_get_local_matrix(out _, out var fallback_local_status);
            var fallback_world = node.try_get_world_matrix(out var fallback_world_matrix, out var fallback_world_status);
            var fallback_position = node.try_get_world_position(out var fallback_world_position,
                                                                out var fallback_position_status);
            var fallback_inverse = node.try_get_world_to_local_matrix(out var fallback_inverse_matrix,
                                                                      out var fallback_inverse_status);
            var space_available = mode == "full";
            var space_failure = mode == "space_failure";
            var space_invalid = mode == "invalid_table" || mode == "bad_size";
            var expected_space_status = space_available ? script_status.success
                                      : space_failure ? script_status.script_failure
                                      : space_invalid ? script_status.module_invalid
                                                      : script_status.module_unavailable;
            if (fallback_parent || fallback_parent_status != script_status.module_unavailable ||
                fallback_local || fallback_local_status != script_status.module_unavailable ||
                fallback_world != space_available || fallback_world_status != expected_space_status ||
                fallback_position != space_available || fallback_position_status != expected_space_status ||
                fallback_inverse != space_available || fallback_inverse_status != expected_space_status) {
                host_logger.write($"abi contract: fallback status mismatch for mode {mode}");
                return script_status.script_failure;
            }
            if (space_available) {
                if (fallback_world_matrix != matrix_4x4.identity ||
                    fallback_inverse_matrix != matrix_4x4.identity ||
                    fallback_world_position != vector_3.zero) {
                    host_logger.write("abi contract: space fallback values were wrong");
                    return script_status.script_failure;
                }
            }
            var default_node = default(node_id);
            if (default_node.try_get_parent(out _, out var default_parent_status) ||
                default_parent_status != script_status.invalid_node ||
                default_node.try_get_world_matrix(out _, out var default_world_status) ||
                default_world_status != script_status.invalid_node) {
                host_logger.write("abi contract: default node entered native query");
                return script_status.script_failure;
            }
            var catalog = asset_catalog.open();
            if (absent) {
                if (catalog != null) {
                    return script_status.script_failure;
                }
            } else if (catalog == null || catalog.Value.asset_directory("x") != "test-assets") {
                return script_status.script_failure;
            }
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
                host_logger.write($"abi contract selftest failed: {error}");
                return script_status.script_failure;
            }
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }
    }
}
