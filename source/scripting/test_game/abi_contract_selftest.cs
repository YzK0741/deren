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
