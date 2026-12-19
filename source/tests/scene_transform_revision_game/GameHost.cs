using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using deren;
using deren.scripting;

namespace game {
    // Minimal managed host fixture for the native scene-transform revision test.
    // It creates and activates a real scene tree, then does no per-frame work.
    internal sealed unsafe class game_host : game_entry {
        private static scene_tree? tree;

        public script_status preinit(startup_options* options, int argc, byte** argv) {
            if (options == null || argc < 0 || (argc > 0 && argv == null)) {
                return script_status.invalid_argument;
            }
            return script_status.success;
        }

        public script_status initialize(native_api* api, managed_api* scripts) {
            if (api == null || scripts == null) {
                return script_status.invalid_argument;
            }
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            tree = created;
            scripts->update = &update;
            scripts->stop = &stop;
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status update(frame_info* frame) {
            return frame == null ? script_status.invalid_argument : script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            tree = null;
            return script_status.success;
        }
    }
}
