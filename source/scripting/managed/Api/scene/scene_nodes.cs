using System;
using System.Collections.Generic;
using deren.scripting;

namespace deren {
    // Old and new documents briefly share the active native tree during a scene change.
    // Track roots per document so attaching the replacement cannot adopt the outgoing scene's nodes.
    internal sealed class scene_nodes : IDisposable {
        internal readonly scene_tree tree;
        private readonly node_id[] authored;
        private readonly List<node_id> dynamic_roots = [];
        private readonly HashSet<node_id> dynamic_nodes = [];

        internal scene_nodes(scene_tree tree, node_id[] authored) {
            this.tree = tree;
            this.authored = authored;
        }

        internal uint count => (uint)authored.Length + (uint)dynamic_roots.Count;

        internal node_id root(uint index) {
            if (index >= count) { return default; }
            return index < authored.Length ? authored[index] : dynamic_roots[(int)index - authored.Length];
        }

        internal bool create(string name, in transform_value pose, out node_id target, out script_status status) {
            if (!tree.try_create_node(default, name, pose, out target, out status)) { return false; }
            dynamic_roots.Add(target);
            dynamic_nodes.Add(target);
            return true;
        }

        internal bool spawn(string id, in transform_value pose, out node_id target, out script_status status) {
            target = default;
            if (!asset_manager.try_load(id, out var asset, out status)) { return false; }
            try {
                if (!tree.try_bind_asset(default, asset, pose, out target, out status)) { return false; }
                dynamic_roots.Add(target);
                dynamic_nodes.Add(target);
                return true;
            } finally {
                asset_manager.release(asset);
            }
        }

        internal bool despawn(node_id target, out script_status status) {
            int index = dynamic_roots.IndexOf(target);
            if (index < 0) {
                status = script_status.invalid_node;
                return false;
            }
            if (!tree.destroy_node(target, out status)) { return false; }
            dynamic_roots.RemoveAt(index);
            prune_destroyed(target);
            return true;
        }

        internal void note_dynamic_child(node_id child) {
            dynamic_nodes.Add(child);
        }

        internal bool try_destroy(node_id target, out script_status status) {
            if (!dynamic_nodes.Contains(target)) {
                status = script_status.script_failure;
                host_logger.write("Scene: destroying a document-owned or imported node is not supported.");
                return false;
            }
            if (!tree.destroy_node(target, out status)) { return false; }
            prune_destroyed(target);
            return true;
        }

        internal bool try_reparent(node_id target, node_id parent, bool keep_transform, out script_status status) {
            if (!dynamic_nodes.Contains(target)) {
                status = script_status.script_failure;
                host_logger.write("Scene: reparenting a document-owned or imported node is not supported.");
                return false;
            }
            if (!tree.try_reparent(target, parent, keep_transform, out status)) { return false; }
            int index = dynamic_roots.IndexOf(target);
            if (parent.handle.value == 0) {
                if (index < 0) { dynamic_roots.Add(target); }
            } else if (index >= 0) {
                dynamic_roots.RemoveAt(index);
            }
            return true;
        }

        private void prune_destroyed(node_id destroyed) {
            dynamic_nodes.Remove(destroyed);
            if (dynamic_nodes.Count > 0) {
                dynamic_nodes.RemoveWhere(node => !tree.try_get_child_count(node, out _, out _));
            }
            if (dynamic_roots.Count > 0) {
                dynamic_roots.RemoveAll(root => !dynamic_nodes.Contains(root));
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
        }
    }
}
