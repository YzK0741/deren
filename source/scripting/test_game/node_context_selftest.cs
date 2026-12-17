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
            if (animation_player.try_get_info(out _, out var default_animation_status) ||
                default_animation_status != script_status.scene_not_found) {
                return fail("the default animation call did not reach the host");
            }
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

            var nodes = new scene_nodes(tree, new[] { parent });
            var scene_a = tree.native_handle ^ 0x100000000UL;
            var scene_b = tree.native_handle ^ 0x200000000UL;
            if (scene_a == tree.native_handle || scene_b == tree.native_handle || scene_a == scene_b) {
                return fail("test scene ids collided with the tree handle");
            }
            var script = new context_script();
            script.bind(scene_a, parent.handle);
            script.nodes = nodes;
            var first = script.node;
            if (!first.is_alive() || !first.try_get_transform(out _) ||
                first.tree_handle != tree.native_handle || script.scene_id != scene_a ||
                script.scene_id == tree.native_handle || first.script_scene_id != scene_a) {
                return fail("script context is not usable");
            }
            if (animation_player.try_get_info(first, out _, out var valid_animation_status) ||
                valid_animation_status != script_status.module_unavailable) {
                return fail("valid animation call did not use the live tree handle");
            }

            var other_script = new context_script();
            other_script.bind(scene_b, parent.handle);
            other_script.nodes = nodes;
            var other = other_script.node;
            if (!other.is_alive() || !other.try_get_transform(out _) ||
                other.tree_handle != tree.native_handle || other.script_scene_id != scene_b) {
                return fail("second script context is not usable");
            }
            var stale = new node_id(new node_handle { value = 0xDEAD });
            if (animation_player.try_get_info(stale, out _, out var stale_info_status) ||
                stale_info_status != script_status.invalid_node ||
                animation_player.try_get_clip_count(stale, out _) ||
                animation_player.try_get_clip_name(stale, 0, out _, out var stale_name_status) ||
                stale_name_status != script_status.invalid_node ||
                animation_player.try_set_playing(stale, true, out var stale_play_status) ||
                stale_play_status != script_status.invalid_node ||
                animation_player.try_select(stale, 0, out var stale_select_status) ||
                stale_select_status != script_status.invalid_node ||
                animation_player.try_cross_fade(stale, 0, 0.5f) ||
                animation_player.try_set_speed(stale, 1.0f, out var stale_speed_status) ||
                stale_speed_status != script_status.invalid_node ||
                animation_player.try_seek(stale, 0.5f, out var stale_seek_status) ||
                stale_seek_status != script_status.invalid_node) {
                return fail("a stale node reached an animation callback");
            }
            if (!nodes.create("Dyn One", pose, out var dyn_one, out var dyn_one_status) ||
                dyn_one_status != script_status.success ||
                !nodes.create("Dyn Two", pose, out var dyn_two, out var dyn_two_status) ||
                dyn_two_status != script_status.success) {
                return fail("dynamic index setup failed");
            }
            var dyn_one_view = new node_id(dyn_one.handle, script.node_context);
            var dyn_two_view = new node_id(dyn_two.handle, script.node_context);
            if (!dyn_one_view.try_destroy() || dyn_one_view.is_alive() || nodes.count != 2 ||
                !dyn_two_view.is_alive() || !dyn_two_view.try_get_transform(out _)) {
                return fail("destroying one dynamic root lost another live root");
            }
            if (nodes.try_destroy(parent, out var owned_status) || owned_status != script_status.script_failure ||
                nodes.count != 2) {
                return fail("refused non-dynamic destroy changed the dynamic index");
            }
            var context_free = new node_id(parent.handle);
            if (parent != context_free || parent.GetHashCode() != context_free.GetHashCode()) {
                return fail("node equality changed with the context");
            }

            var wrong_thread_failed = 0;
            var wrong_thread = new Thread(() => {
                try {
                    if (first.try_get_transform(out _, out var status) ||
                        status != script_status.script_failure ||
                        animation_player.try_set_playing(first, true, out var wrong_animation_status) ||
                        wrong_animation_status != script_status.script_failure) {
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
                        script_status_value != script_status.module_unavailable ||
                        animation_player.try_get_info(first, out _, out var thread_animation_status) ||
                        thread_animation_status != script_status.module_unavailable) {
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
            if (animation_player.try_get_info(first, out _, out var detached_info_status) ||
                detached_info_status != script_status.invalid_node ||
                animation_player.try_set_playing(first, true, out var detached_play_status) ||
                detached_play_status != script_status.invalid_node) {
                return fail("a detached node reached an animation callback");
            }

            // Reattaching the same script instance creates a new context; the saved old node must
            // remain dead even though the parent node itself is still alive.
            script.bind(scene_a, child.handle);
            script.nodes = nodes;
            var second = script.node;
            if (first.is_alive() || first.try_get_transform(out _)) {
                return fail("old context was revived by reattach");
            }
            if (!second.is_alive() || !second.try_get_transform(out _) ||
                !second.try_get_name(out name) || name != "Child" ||
                second.tree_handle != tree.native_handle) {
                return fail("new context after reattach is not usable");
            }

            if (!child.try_destroy()) {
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
            if (animation_player.try_get_info(parent, out _, out var destroyed_tree_status) ||
                destroyed_tree_status != script_status.invalid_argument ||
                animation_player.try_set_playing(other, true, out var destroyed_script_status) ||
                destroyed_script_status != script_status.invalid_argument) {
                return fail("a destroyed-tree node reached an animation callback");
            }
            if (nodes.try_destroy(dyn_two, out var failed_destroy_status) ||
                failed_destroy_status == script_status.success || nodes.count != 2) {
                return fail("a failed destroy removed a still-existing dynamic root");
            }
            if (!parent.is_valid || !other.is_valid) {
                return fail("tree destroy cleared a copied node handle");
            }

            script.unbind();
            other_script.unbind();
            nodes.Dispose();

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
