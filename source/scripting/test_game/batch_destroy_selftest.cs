using deren.scripting;
using System.Runtime.InteropServices;

namespace deren {
    // `--batch-destroy-selftest`: exercises the ABI 48 batch removal wrappers on the first frame and
    // then keeps succeeding. The host half asserts the calls that reached it and the rejections.
    internal static unsafe class batch_destroy_selftest {
        internal static bool requested;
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
            var local = new transform_value { scale = new vector_3 { x = 1.0f, y = 1.0f, z = 1.0f } };
            if (!tree!.try_create_node(default, "parent", local, out var parent) || !parent.is_valid) {
                return script_status.script_failure;
            }
            // Each wrapper forwards to its own ABI entry; the host counts the three calls.
            if (!tree.destroy_children(parent)) {
                return script_status.script_failure;
            }
            if (!tree.destroy_children(parent, 0, 2)) {
                return script_status.script_failure;
            }
            if (!tree.destroy_roots(0, 1)) {
                return script_status.script_failure;
            }
            // A well-formed handle that names no node is invalid_node, not invalid_argument.
            var stale = new node_id(new node_handle { value = 0xDEAD });
            if (tree.destroy_children(stale, out var stale_status) || stale_status != script_status.invalid_node) {
                return script_status.script_failure;
            }
            // A default parent is refused by the wrapper as invalid_argument before reaching the host.
            if (tree.destroy_children(default, out var empty_status) ||
                empty_status != script_status.invalid_argument) {
                return script_status.script_failure;
            }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }
    }
}
