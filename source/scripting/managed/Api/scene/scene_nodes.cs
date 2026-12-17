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
        // A compact live-root list. RemoveAt keeps surviving roots in their original order and
        // leaves no history-sized tombstone storage behind.
        private readonly List<node_id> dynamic_roots = [];
        private readonly Dictionary<ulong, dynamic_entry> dynamic_nodes = [];
        private readonly List<ulong> scratch = [];

        internal scene_nodes(scene_tree tree, node_id[] authored) {
            this.tree = tree;
            this.authored = authored;
        }

        internal uint count => (uint)authored.Length + (uint)dynamic_roots.Count;

        internal int root_storage_count => dynamic_roots.Count;

        internal int root_tombstone_count => 0;

        internal node_id root(uint index) {
            if (index < authored.Length) { return authored[(int)index]; }
            var slot = index - (uint)authored.Length;
            return slot < (uint)dynamic_roots.Count ? dynamic_roots[(int)slot] : default;
        }

        internal bool try_find_root(string name, out node_id root) {
            root = default;
            for (var i = 0; i < authored.Length; ++i) {
                if (tree.try_get_name(authored[i], out var actual) && actual == name) {
                    root = authored[i];
                    return true;
                }
            }
            // Iterate the live list directly; do not call root(i) for every name candidate.
            for (var i = 0; i < dynamic_roots.Count; ++i) {
                var candidate = dynamic_roots[i];
                if (tree.try_get_name(candidate, out var actual) && actual == name) {
                    root = candidate;
                    return true;
                }
            }
            return false;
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
            if (!dynamic_nodes.TryGetValue(handle, out var entry) || entry.parent_handle != 0) {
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
                if (existing.parent_handle == 0) { remove_root(handle); }
                unlink_parent(existing.parent_handle, handle);
            }
            dynamic_nodes[handle] = new dynamic_entry(child, parent_handle);
            if (parent_handle == 0) {
                add_root(child);
            } else {
                link_child(parent_handle, handle);
            }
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
            var was_root = entry.parent_handle == 0;
            if (entry.parent_handle != parent_handle) {
                unlink_parent(entry.parent_handle, handle);
                entry.parent_handle = parent_handle;
                if (parent_handle != 0) {
                    link_child(parent_handle, handle);
                }
            }
            if (parent_handle == 0) {
                if (!was_root) { add_root(target); }
            } else if (was_root) {
                remove_root(handle);
            }
            return true;
        }

        private void remember_root(node_id node) {
            dynamic_nodes[node.handle.value] = new dynamic_entry(node, 0);
            add_root(node);
        }

        private void add_root(node_id node) {
            dynamic_roots.Add(node);
        }

        private void remove_root(ulong handle) {
            for (var i = 0; i < dynamic_roots.Count; ++i) {
                if (dynamic_roots[i].handle.value != handle) { continue; }
                dynamic_roots.RemoveAt(i);
                return;
            }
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
                if (dynamic_nodes.TryGetValue(scratch[i], out var entry) && entry.parent_handle == 0) {
                    remove_root(scratch[i]);
                }
                dynamic_nodes.Remove(scratch[i]);
            }
        }

        public void Dispose() {
            // on_destroy runs first and may already have released some roots.
            for (int i = dynamic_roots.Count - 1; i >= 0; --i) {
                if (!tree.destroy_node(dynamic_roots[i], out var status)) {
                    host_logger.write($"Scene: failed to release dynamic root ({status})");
                }
            }
            dynamic_roots.Clear();
            dynamic_nodes.Clear();
            scratch.Clear();
        }
    }
}
