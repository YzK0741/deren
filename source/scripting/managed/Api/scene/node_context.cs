using System;
using deren.scripting;

namespace deren {
    // Internal routing token held by node_id. It owns only scene identity and lifetime; node
    // operations stay on node_id/scene_tree and are shared by every context implementation.
    internal interface node_context {
        ulong script_scene_id { get; }
        ulong tree_handle { get; }
        scene_tree? tree { get; }
        script_base? script { get; }
        script_status check_access();
        script_status try_resolve_tree(out ulong tree_handle, out scene_tree? tree);
    }

    // One context per managed scene tree. The tree object itself is public, so it cannot expose an
    // internal interface; this one small reference per tree keeps node_id at two words.
    internal sealed class tree_node_context : node_context {
        private readonly scene_tree owner;

        internal tree_node_context(scene_tree owner) {
            this.owner = owner;
        }

        public ulong tree_handle => owner.native_handle;

        public ulong script_scene_id => 0;

        public scene_tree? tree => owner.is_valid ? owner : null;

        public script_base? script => null;

        public script_status check_access() {
            if (!owner.is_valid) {
                return script_status.invalid_argument;
            }
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return script_status.module_unavailable;
            }
            return script_status.success;
        }

        public script_status try_resolve_tree(out ulong tree_handle, out scene_tree? tree) {
            tree_handle = 0;
            tree = null;
            var status = check_access();
            if (status != script_status.success) {
                return status;
            }
            tree_handle = owner.native_handle;
            tree = owner;
            return script_status.success;
        }
    }

    // One context per script attach. A saved node_id keeps the old context; reattaching the same
    // script object creates a fresh context and the old one stays permanently inactive.
    internal sealed class script_node_context : node_context {
        private readonly script_base owner;
        private readonly ulong scene_value;
        private readonly int thread;
        private bool active = true;

        internal script_node_context(script_base owner, ulong scene_id, int thread) {
            this.owner = owner;
            scene_value = scene_id;
            this.thread = thread;
        }

        public ulong script_scene_id => active ? scene_value : 0UL;

        public ulong tree_handle => active && owner.nodes is { } nodes && nodes.tree.is_valid
            ? nodes.tree.native_handle
            : 0UL;

        public scene_tree? tree => active && owner.nodes is { } nodes && nodes.tree.is_valid ? nodes.tree : null;

        public script_base? script => active ? owner : null;

        public script_status check_access() {
            if (!active) {
                return script_status.invalid_node;
            }
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return script_status.module_unavailable;
            }
            if (Environment.CurrentManagedThreadId != thread) {
                return script_status.script_failure;
            }
            if (owner.nodes is { } nodes && !nodes.tree.is_valid) {
                return script_status.invalid_argument;
            }
            return script_status.success;
        }

        public script_status try_resolve_tree(out ulong tree_handle, out scene_tree? tree) {
            tree_handle = 0;
            tree = null;
            if (!active) {
                return script_status.invalid_node;
            }
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return script_status.module_unavailable;
            }
            if (Environment.CurrentManagedThreadId != thread) {
                return script_status.script_failure;
            }
            if (owner.nodes is { } nodes) {
                if (!nodes.tree.is_valid) {
                    return script_status.invalid_argument;
                }
                tree_handle = nodes.tree.native_handle;
                tree = nodes.tree;
                return script_status.success;
            }
            // Legacy scripts have only the Native Script Scene ID; their transform path below uses
            // query_transform/assign_transform and does not pretend the scene id is a tree handle.
            tree_handle = 0;
            tree = null;
            return script_status.success;
        }

        internal void deactivate() {
            active = false;
        }

        internal bool is_active => active;
    }
}
