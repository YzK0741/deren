using deren.scripting;
using System;
using System.Runtime.InteropServices;
using System.Threading;

namespace deren {
    // Fake-host self check for the node context lifecycle: tree-owned nodes, script attach, detach,
    // reattach, node destroy, tree destroy failure/success, and the non-blocking thread refusal.
    internal static unsafe class node_context_selftest {
        internal static bool requested;
        private static bool checked_once;

        private sealed class context_script : script_base {
            internal node_id node => self;

            internal void bind(ulong tree, node_handle handle) {
                attach(tree, handle);
            }

            internal void unbind() {
                detach();
            }
        }

        internal static script_status initialize(managed_api* scripts) {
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
            return run();
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static script_status fail(string message) {
            host_logger.write("Game: node context selftest: " + message);
            return script_status.script_failure;
        }

        private static script_status run() {
            if (!scene_tree.try_create(out var created) || created == null) {
                return fail("scene_tree.try_create failed");
            }
            var tree = created;
            if (!tree.try_activate()) {
                return fail("tree activation failed");
            }
            var pose = transform_value.identity;
            pose.position.x = 1.0f;
            if (!tree.try_create_node(default, "Parent", pose, out var parent) ||
                !tree.try_create_node(parent, "Child", pose, out var child)) {
                return fail("node creation failed");
            }
            if (!parent.is_valid || !parent.is_alive() || !child.is_alive()) {
                return fail("tree nodes are not alive");
            }
            if (parent.tree_handle != tree.native_handle || child.tree_handle != tree.native_handle) {
                return fail("tree context has the wrong tree handle");
            }
            if (!parent.try_get_transform(out var loaded) || loaded.position.x != pose.position.x ||
                !parent.try_get_name(out var name) || name != "Parent" ||
                !parent.try_set_name("Renamed") || !parent.try_get_name(out name) || name != "Renamed" ||
                !parent.try_set_visible(true)) {
                return fail("tree node basic operation failed");
            }

            var script = new context_script();
            script.bind(tree.native_handle, parent.handle);
            var first = script.node;
            if (!first.is_alive() || !first.try_get_transform(out _) ||
                first.tree_handle != tree.native_handle) {
                return fail("script context is not usable");
            }

            var other_script = new context_script();
            other_script.bind(tree.native_handle, parent.handle);
            var other = other_script.node;
            if (!other.is_alive() || !other.try_get_transform(out _)) {
                return fail("second script context is not usable");
            }
            var context_free = new node_id(parent.handle);
            if (parent != context_free || parent.GetHashCode() != context_free.GetHashCode()) {
                return fail("node equality changed with the context");
            }

            var wrong_thread_failed = 0;
            var wrong_thread = new Thread(() => {
                try {
                    if (first.try_get_transform(out _, out var status) ||
                        status != script_status.script_failure) {
                        Interlocked.Exchange(ref wrong_thread_failed, 1);
                    }
                } catch {
                    Interlocked.Exchange(ref wrong_thread_failed, 1);
                }
            });
            wrong_thread.Start();
            wrong_thread.Join();
            if (wrong_thread_failed != 0) {
                return fail("a wrong script thread was not refused safely");
            }

            var thread_refused = 0;
            var thread = new Thread(() => {
                try {
                    host_call_guard.enter_nonblocking_thread();
                    if (parent.try_get_transform(out _, out var tree_status) ||
                        tree_status != script_status.module_unavailable ||
                        first.try_get_transform(out _, out var script_status_value) ||
                        script_status_value != script_status.module_unavailable) {
                        Interlocked.Exchange(ref thread_refused, 1);
                    }
                } catch {
                    Interlocked.Exchange(ref thread_refused, 1);
                }
            });
            thread.Start();
            thread.Join();
            if (thread_refused != 0) {
                return fail("a non-blocking thread reached a node call");
            }

            script.unbind();
            if (first.is_alive() || first.try_get_transform(out _, out var detached_status) ||
                detached_status != script_status.invalid_node || first.tree_handle != 0 || !first.is_valid) {
                return fail("detached context is still usable");
            }

            // Reattaching the same script instance creates a new context; the saved old node must
            // remain dead even though the parent node itself is still alive.
            script.bind(tree.native_handle, child.handle);
            var second = script.node;
            if (first.is_alive() || first.try_get_transform(out _)) {
                return fail("old context was revived by reattach");
            }
            if (!second.is_alive() || !second.try_get_transform(out _) ||
                !second.try_get_name(out name) || name != "Child") {
                return fail("new context after reattach is not usable");
            }

            if (!second.try_destroy()) {
                return fail("node destroy failed");
            }
            if (second.is_alive() || second.try_get_transform(out _) || !parent.is_alive() || !other.is_alive()) {
                return fail("node destroy did not invalidate the right node");
            }

            // Destroying an active tree fails and must leave the tree and its nodes usable.
            if (tree.destroy() || !tree.is_valid || !parent.is_alive() || !other.is_alive()) {
                return fail("active tree destroy changed the live tree");
            }

            if (!tree.detach()) {
                return fail("tree deactivate failed");
            }
            if (!tree.destroy() || tree.is_valid) {
                return fail("inactive tree destroy failed");
            }
            if (parent.is_alive() || parent.try_get_transform(out _) || other.is_alive() ||
                other.try_get_transform(out _)) {
                return fail("tree destroy left a node accessible");
            }
            if (!parent.is_valid || !other.is_valid) {
                return fail("tree destroy cleared a copied node handle");
            }

            script.unbind();
            other_script.unbind();

            var invalid = default(node_id);
            if (invalid.is_valid || invalid.is_alive() || invalid.try_get_transform(out _) ||
                invalid.try_get_child_count(out _) || invalid.try_get_name(out _) ||
                invalid.try_set_name("x") || invalid.try_set_visible(true) || invalid.try_get_flags(out _) ||
                invalid.try_set_flags(1) || invalid.try_get_bounds(out _, out _) ||
                invalid.try_get_child(0, out _) || invalid.try_create_child("x", pose, out _) ||
                invalid.try_destroy() || invalid.try_reparent(default) || invalid.try_set_pipeline("pbr") ||
                invalid.try_set_material_override(default)) {
                return fail("default node accepted an operation");
            }
            var no_context = new node_id(parent.handle);
            if (!no_context.is_valid || no_context.is_alive() || no_context.try_get_transform(out _)) {
                return fail("a handle without a context became usable");
            }
            return script_status.success;
        }
    }
}
