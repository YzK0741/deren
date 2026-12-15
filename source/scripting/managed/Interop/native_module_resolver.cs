using System.Runtime.CompilerServices;

namespace deren.scripting {
    /// <summary>
    /// ABI 33: one place for the host module lookup and its common validation. Each module keeps
    /// its own compatibility policy: some tables must match their exact size, some accept a prefix,
    /// and node_bounds checks the entry it needs before using it.
    /// </summary>
    internal static unsafe class native_module_resolver {
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        internal static script_status resolve(native_api* api, native_module module, uint minimum_size,
                                              out void* table, out uint actual_size) {
            table = null;
            actual_size = 0;
            if (api == null || api->get_module == null) {
                return script_status.module_unavailable;
            }
            void* found = null;
            uint found_size = 0;
            var status = api->get_module((uint)module, &found, &found_size);
            if (status != script_status.success) {
                return status;
            }
            if (found == null || found_size < minimum_size) {
                return script_status.module_invalid;
            }
            table = found;
            actual_size = found_size;
            return script_status.success;
        }
    }
}
