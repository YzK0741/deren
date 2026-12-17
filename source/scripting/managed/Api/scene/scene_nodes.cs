using System;
using System.Collections.Generic;
using deren.scripting;

namespace deren {
    // Old and new documents briefly share the active native tree during a scene change.
    // Track roots per document so attaching the replacement cannot adopt the outgoing scene's nodes.
    internal sealed class scene_nodes : IDisposable {
        private sealed class dynamic_entry {
            internal dynamic_entry(node_id node, ulong parent) {
                this.node = node;
                parent_handle = parent;
            }

            internal readonly node_id node;
            internal ulong parent_handle;
            internal HashSet<ulong>? children;
        }

        internal readonly scene_tree tree;
        private readonly node_id[] authored;
        // Tombstones keep the surviving dynamic root order stable without shifting the list on
        // every destroy; root_slots makes removal O(1).
        private readonly List<node_id> dynamic_roots = [];
        private readonly Dictionary<ulong, int> root_slots = [];
        private readonly Dictionary<ulong, dynamic_entry> dynamic_nodes = [];
        private readonly List<ulong> scratch = [];
        private uint dynamic_root_count;

        internal scene_nodes(scene_tree tree, node_id[] authored) {
            this.tree = tree;
            this.authored = authored;
        }

        internal uint count => (uint)authored.Length + dynamic_root_count;

        internal node_id root(uint index) {
            if (index < authored.Length) { return authored[(int)index]; }
            var remaining = index - (uint)authored.Length;
            if (remaining >= dynamic_root_count) { return default; }
            for (var i = 0; i < dynamic_roots.Count; ++i) {
                var candidate = dynamic_roots[i];
                if (!candidate.is_valid) { continue; }
                if (remaining == 0) { return candidate; }
                --remaining;
            }
            return default;
        }

        internal bool create(string name, in transform_value pose, out node_id target, out script_status status) {
            if (!tree.try_create_node(default, name, pose, out target, out status)) { return false; }
            remember_root(target);
            return true;
        }

        internal bool spawn(string id, in transform_value pose, out node_id target, out script_status status) {
            target = default;
            if (!asset_manager.try_load(id, out var asset, out status)) { return false; }
            try {
                if (!tree.try_bind_asset(default, asset, pose, out target, out status)) { return false; }
                remember_root(target);
                return true;
            } finally {
                asset_manager.release(asset);
            }
        }

        internal bool despawn(node_id target, out script_status status) {
            var handle = target.handle.value;
            if (!root_slots.ContainsKey(handle)) {
                status = script_status.invalid_node;
                return false;
            }
            if (!tree.destroy_node(target, out status)) { return false; }
            forget_subtree(handle);
            return true;
        }

        internal void note_dynamic_child(node_id parent, node_id child) {
            var handle = child.handle.value;
            var parent_handle = parent.handle.value;
            if (dynamic_nodes.TryGetValue(handle, out var existing)) {
                if (existing.parent_handle == parent_handle) { return; }
                unlink_parent(existing.parent_handle, handle);
            }
            dynamic_nodes[handle] = new dynamic_entry(child, parent_handle);
            link_child(parent_handle, handle);
        }

        internal bool try_destroy(node_id target, out script_status status) {
            var handle = target.handle.value;
            if (!dynamic_nodes.ContainsKey(handle)) {
                status = script_status.script_failure;
                host_logger.write("Scene: destroying a document-owned or imported node is not supported.");
                return false;
            }
            if (!tree.destroy_node(target, out status)) { return false; }
            forget_subtree(handle);
            return true;
        }

        internal bool try_reparent(node_id target, node_id parent, bool keep_transform, out script_status status) {
            var handle = target.handle.value;
            if (!dynamic_nodes.TryGetValue(handle, out var entry)) {
                status = script_status.script_failure;
                host_logger.write("Scene: reparenting a document-owned or imported node is not supported.");
                return false;
            }
            if (!tree.try_reparent(target, parent, keep_transform, out status)) { return false; }
            var parent_handle = parent.handle.value;
            if (entry.parent_handle != parent_handle) {
                unlink_parent(entry.parent_handle, handle);
                entry.parent_handle = parent_handle;
                if (parent_handle != 0) {
                    link_child(parent_handle, handle);
                }
            }
            if (parent_handle == 0) {
                add_root(target);
            } else {
                remove_root(handle);
            }
            return true;
        }

        private void remember_root(node_id node) {
            dynamic_nodes[node.handle.value] = new dynamic_entry(node, 0);
            add_root(node);
        }

        private void add_root(node_id node) {
            var handle = node.handle.value;
            if (root_slots.ContainsKey(handle)) { return; }
            root_slots[handle] = dynamic_roots.Count;
            dynamic_roots.Add(node);
            ++dynamic_root_count;
        }

        private void remove_root(ulong handle) {
            if (!root_slots.TryGetValue(handle, out var slot)) { return; }
            dynamic_roots[slot] = default;
            root_slots.Remove(handle);
            --dynamic_root_count;
        }

        private void link_child(ulong parent_handle, ulong child_handle) {
            if (parent_handle == 0 || !dynamic_nodes.TryGetValue(parent_handle, out var parent)) { return; }
            (parent.children ??= []).Add(child_handle);
        }

        private void unlink_parent(ulong parent_handle, ulong child_handle) {
            if (parent_handle == 0 || !dynamic_nodes.TryGetValue(parent_handle, out var parent)) { return; }
            parent.children?.Remove(child_handle);
        }

        private void forget_subtree(ulong handle) {
            if (!dynamic_nodes.TryGetValue(handle, out var removed)) { return; }
            unlink_parent(removed.parent_handle, handle);
            scratch.Clear();
            scratch.Add(handle);
            for (var i = 0; i < scratch.Count; ++i) {
                if (!dynamic_nodes.TryGetValue(scratch[i], out var entry) || entry.children == null) { continue; }
                foreach (var child in entry.children) {
                    if (dynamic_nodes.ContainsKey(child)) { scratch.Add(child); }
                }
            }
            for (var i = 0; i < scratch.Count; ++i) {
                remove_root(scratch[i]);
                dynamic_nodes.Remove(scratch[i]);
            }
        }

        public void Dispose() {
            // on_destroy runs first and may already have released some roots.
            for (int i = dynamic_roots.Count - 1; i >= 0; --i) {
                var root = dynamic_roots[i];
                if (!root.is_valid) { continue; }
                if (!tree.destroy_node(root, out var status)) {
                    host_logger.write($"Scene: failed to release dynamic root ({status})");
                }
            }
            dynamic_roots.Clear();
            root_slots.Clear();
            dynamic_root_count = 0;
            dynamic_nodes.Clear();
            scratch.Clear();
        }
    }
}
