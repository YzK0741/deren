using System;
using System.Runtime.InteropServices;

namespace deren.scripting {
    /// <summary>
    /// Optional node_transform module (id 13). The table is prefix-compatible: a host may publish
    /// only the capabilities it knows, and unknown trailing entries are ignored. Present entries
    /// must be pointer-aligned and non-null; a missing prefix capability reports module_unavailable
    /// so the world-query paths can fall back to the older node_bounds.space entry.
    /// </summary>
    internal static unsafe class node_transform_api {
        private static script_status initialization_status = script_status.module_unavailable;
        private static bool initialized;
        private static int present_entries;

        private static delegate* unmanaged<ulong, node_handle, node_handle*, script_status> parent_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> local_matrix_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> world_matrix_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> world_position_fn;
        private static delegate* unmanaged<ulong, node_handle, vector_3*, script_status> set_world_position_fn;
        private static delegate* unmanaged<ulong, node_handle, vector_3*, script_status> get_local_position_fn;
        private static delegate* unmanaged<ulong, node_handle, vector_3*, script_status> set_local_position_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> get_local_rotation_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> set_local_rotation_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> get_world_rotation_fn;
        private static delegate* unmanaged<ulong, node_handle, float*, script_status> set_world_rotation_fn;

        internal static bool is_ready() {
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return false;
            }
            return initialized && initialization_status == script_status.success;
        }

        internal static bool should_use_space_world_fallback =>
            initialized && host_call_guard.host_calls_allowed &&
            (initialization_status == script_status.module_unavailable ||
             (initialization_status == script_status.success && world_matrix_fn == null));

        internal static bool should_use_space_world_position_fallback =>
            initialized && host_call_guard.host_calls_allowed &&
            (initialization_status == script_status.module_unavailable ||
             (initialization_status == script_status.success && world_position_fn == null));

        internal static void reset() {
            parent_fn = null;
            local_matrix_fn = null;
            world_matrix_fn = null;
            world_position_fn = null;
            set_world_position_fn = null;
            get_local_position_fn = null;
            set_local_position_fn = null;
            get_local_rotation_fn = null;
            set_local_rotation_fn = null;
            get_world_rotation_fn = null;
            set_world_rotation_fn = null;
            present_entries = 0;
            initialized = false;
            initialization_status = script_status.module_unavailable;
        }

        internal static script_status initialize(native_api* api) {
            reset();
            var status = native_module_resolver.resolve(api, native_module.node_transform, (uint)sizeof(nint),
                                                        out var raw, out var byte_size);
            if (status != script_status.success) {
                initialized = true;
                initialization_status = status;
                return status;
            }
            if (raw == null || (byte_size % (uint)sizeof(nint)) != 0 ||
                ((nuint)raw % (nuint)sizeof(nint)) != 0) {
                initialized = true;
                initialization_status = script_status.module_invalid;
                return script_status.module_invalid;
            }
            var count = (int)Math.Min(11u, byte_size / (uint)sizeof(nint));
            if (count <= 0) {
                initialized = true;
                initialization_status = script_status.module_invalid;
                return script_status.module_invalid;
            }
            var entries = (nint*)raw;
            for (var index = 0; index < count; ++index) {
                if (entries[index] == 0) {
                    reset();
                    initialized = true;
                    initialization_status = script_status.module_invalid;
                    return script_status.module_invalid;
                }
            }
            if (count > 0) {
                parent_fn = (delegate* unmanaged<ulong, node_handle, node_handle*, script_status>)entries[0];
            }
            if (count > 1) {
                local_matrix_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[1];
            }
            if (count > 2) {
                world_matrix_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[2];
            }
            if (count > 3) {
                world_position_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[3];
            }
            if (count > 4) {
                set_world_position_fn = (delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)entries[4];
            }
            if (count > 5) {
                get_local_position_fn = (delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)entries[5];
            }
            if (count > 6) {
                set_local_position_fn = (delegate* unmanaged<ulong, node_handle, vector_3*, script_status>)entries[6];
            }
            if (count > 7) {
                get_local_rotation_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[7];
            }
            if (count > 8) {
                set_local_rotation_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[8];
            }
            if (count > 9) {
                get_world_rotation_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[9];
            }
            if (count > 10) {
                set_world_rotation_fn = (delegate* unmanaged<ulong, node_handle, float*, script_status>)entries[10];
            }
            present_entries = count;
            initialized = true;
            initialization_status = script_status.success;
            return script_status.success;
        }

        private static script_status capability_status(int capability) {
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return script_status.module_unavailable;
            }
            if (!initialized) {
                return script_status.module_unavailable;
            }
            if (initialization_status != script_status.success) {
                return initialization_status;
            }
            return capability < present_entries ? script_status.success : script_status.module_unavailable;
        }

        internal static script_status read_parent(ulong tree, node_handle node, node_handle* parent) {
            var status = capability_status(0);
            return status == script_status.success ? parent_fn(tree, node, parent) : status;
        }

        internal static script_status read_local_matrix(ulong tree, node_handle node, float* matrix) {
            var status = capability_status(1);
            return status == script_status.success ? local_matrix_fn(tree, node, matrix) : status;
        }

        internal static script_status read_world_matrix(ulong tree, node_handle node, float* matrix) {
            var status = capability_status(2);
            return status == script_status.success ? world_matrix_fn(tree, node, matrix) : status;
        }

        internal static script_status read_world_position(ulong tree, node_handle node, float* position) {
            var status = capability_status(3);
            return status == script_status.success ? world_position_fn(tree, node, position) : status;
        }

        internal static script_status write_world_position(ulong tree, node_handle node, vector_3* position) {
            var status = capability_status(4);
            return status == script_status.success ? set_world_position_fn(tree, node, position) : status;
        }

        internal static script_status read_local_position(ulong tree, node_handle node, vector_3* position) {
            var status = capability_status(5);
            return status == script_status.success ? get_local_position_fn(tree, node, position) : status;
        }

        internal static script_status write_local_position(ulong tree, node_handle node, vector_3* position) {
            var status = capability_status(6);
            return status == script_status.success ? set_local_position_fn(tree, node, position) : status;
        }

        internal static script_status read_local_rotation(ulong tree, node_handle node, float* rotation) {
            var status = capability_status(7);
            return status == script_status.success ? get_local_rotation_fn(tree, node, rotation) : status;
        }

        internal static script_status write_local_rotation(ulong tree, node_handle node, float* rotation) {
            var status = capability_status(8);
            return status == script_status.success ? set_local_rotation_fn(tree, node, rotation) : status;
        }

        internal static script_status read_world_rotation(ulong tree, node_handle node, float* rotation) {
            var status = capability_status(9);
            return status == script_status.success ? get_world_rotation_fn(tree, node, rotation) : status;
        }

        internal static script_status write_world_rotation(ulong tree, node_handle node, float* rotation) {
            var status = capability_status(10);
            return status == script_status.success ? set_world_rotation_fn(tree, node, rotation) : status;
        }

        internal static void shutdown() {
            reset();
        }
    }
}
