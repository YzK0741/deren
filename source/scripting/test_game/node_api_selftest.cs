using deren.scripting;
using deren.runtime;
using System;
using System.Runtime.InteropServices;

namespace deren {
    // Real-host integration check for the node context and the 6B-1 node instance surface.
    internal static unsafe class node_api_selftest {
        internal static bool requested;
        private static bool checked_once;
        private static scene_tree? main_tree;
        private static scene_tree? other_tree;
        private static node_id foreign;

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
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return script_status.script_failure;
            }
            main_tree = created;
            if (!scene_tree.try_create(out var created_b) || created_b == null) {
                return script_status.script_failure;
            }
            other_tree = created_b;
            var pose = transform_value.identity;
            pose.position.x = 1.0f;
            if (!created_b.try_create_node(default, "Other Tree Node", pose, out foreign)) {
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
            return run();
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static script_status fail(string message) {
            host_logger.write("Game: node api selftest: " + message);
            return script_status.script_failure;
        }

        private static script_status run() {
            var tree = main_tree;
            var tree_b = other_tree;
            if (tree == null || tree_b == null) {
                return fail("tree setup failed");
            }
            var pose = transform_value.identity;
            pose.position.x = 1.0f;

            if (!tree.try_create_node(default, "Root", pose, out var root) ||
                !tree.try_create_node(root, "Child", pose, out var child) ||
                !tree.try_create_node(root, "Branch", pose, out var branch)) {
                return fail("node creation failed");
            }
            if (!root.is_alive() || !child.is_alive() || !branch.is_alive() ||
                root.tree_handle != tree.native_handle || !root.try_get_transform(out _) ||
                !root.try_get_name(out var name) || name != "Root" ||
                !root.try_set_name("Root Renamed") || !root.try_get_name(out name) ||
                name != "Root Renamed") {
                return fail("basic node access failed");
            }
            if (!root.try_get_child_count(out var count) || count != 2 ||
                !root.try_get_child(0, out var first_child) || !first_child.is_alive() ||
                !root.try_get_child(1, out var second_child) || !second_child.is_alive() ||
                first_child == second_child) {
                return fail("child traversal failed");
            }
            if (!child.try_create_child("Grand", pose, out var grand) || !grand.is_alive() ||
                !child.try_get_child_count(out count) || count != 1 ||
                !child.try_get_child(0, out var found_grand) || found_grand != grand) {
                return fail("try_create_child failed");
            }
            if (!root.try_set_visible(true) || !root.try_set_flags(0x1234u, 0xFFFFu) ||
                !root.try_get_flags(out var flags) || (flags & 0xFFFFu) != 0x1234u ||
                !root.try_get_bounds(out _, out _)) {
                return fail("visibility/flags/bounds failed");
            }

            var script_one = new context_script();
            script_one.bind(tree.native_handle, root.handle);
            var self_one = script_one.node;
            if (!self_one.is_alive() || self_one.tree_handle != tree.native_handle ||
                !self_one.try_get_transform(out _) || !self_one.try_get_name(out name) || name != "Root Renamed" ||
                !self_one.try_get_child_count(out count) || count != 2 ||
                !self_one.try_get_child(0, out var script_child) || !script_child.is_alive() ||
                !script_child.try_get_name(out _)) {
                return fail("script self context failed");
            }

            var script_two = new context_script();
            script_two.bind(tree.native_handle, branch.handle);
            var branch_self = script_two.node;
            if (!branch_self.is_alive() || !branch_self.try_reparent(child, true, out var same_scene_status) ||
                same_scene_status != script_status.success || !branch.is_alive()) {
                return fail("same-scene reparent across script contexts failed");
            }
            if (branch.try_reparent(foreign, true, out var cross_status) ||
                cross_status != script_status.invalid_node ||
                !branch.is_alive()) {
                return fail("cross-scene reparent was not rejected safely");
            }
            if (!branch.try_reparent(child) || !branch.is_alive()) {
                return fail("tree node reparent failed");
            }

            var saved_one = self_one;
            script_one.unbind();
            if (saved_one.is_alive() || saved_one.try_get_transform(out _, out var detached_status) ||
                detached_status != script_status.invalid_node || saved_one.tree_handle != 0 ||
                !saved_one.is_valid) {
                return fail("detached script node stayed usable");
            }
            script_one.bind(tree.native_handle, child.handle);
            var self_two = script_one.node;
            if (saved_one.is_alive() || !self_two.is_alive() || !self_two.try_get_transform(out _)) {
                return fail("reattach revived the old context");
            }
            script_one.unbind();

            // Script-managed dynamic nodes use the scene_nodes management path for structural
            // operations; document-owned nodes are not created here.
            var nodes = new scene_nodes(tree, Array.Empty<node_id>());
            script_one.bind(tree.native_handle, root.handle);
            script_one.nodes = nodes;
            var root_script = script_one.node;
            if (!root_script.try_create_child("Dynamic Child", pose, out var dynamic_child) ||
                !dynamic_child.is_alive() || !dynamic_child.try_destroy() || dynamic_child.is_alive()) {
                return fail("dynamic child lifecycle failed");
            }
            if (!nodes.create("Dynamic Root", pose, out var dynamic_root, out var create_status) ||
                create_status != script_status.success || !dynamic_root.is_alive() ||
                !dynamic_root.try_reparent(root, true, out var reparent_status) ||
                reparent_status != script_status.success || !dynamic_root.is_alive() ||
                !dynamic_root.try_reparent(default, true, out var root_status) ||
                root_status != script_status.success ||
                !dynamic_root.is_alive() || !dynamic_root.try_destroy() || dynamic_root.is_alive()) {
                return fail("dynamic node management failed");
            }
            script_one.unbind();
            nodes.Dispose();

            if (!root.try_create_child("Doomed", pose, out var doomed) || !doomed.try_destroy() ||
                doomed.is_alive() || !root.is_alive()) {
                return fail("node destroy failed");
            }

            // Binding an asset and using the returned instance proves the context travels through
            // bind_asset and child traversal, and gives the bounds/pick checks a real subtree.
            if (!asset_manager.try_load("damaged-helmet", out var asset) || !asset.is_valid) {
                return fail("asset load failed");
            }
            try {
                if (!tree.try_bind_asset(default, asset, pose, out var bound) || !bound.is_alive()) {
                    return fail("asset bind failed");
                }
                if (!bound.try_set_pipeline("pbr") || !bound.try_set_material_override(default, false) ||
                    !bound.try_get_bounds(out var center, out var radius) || radius <= 0.0f) {
                    return fail("bound asset node operations failed");
                }
                if (bound.try_get_child_count(out count) && count > 0) {
                    if (!bound.try_get_child(0, out var asset_child) || !asset_child.is_alive() ||
                        !asset_child.try_get_transform(out _)) {
                        return fail("bound asset child context failed");
                    }
                }
                var origin = center;
                origin.z += 5.0f;
                var direction = new vector_3 { x = 0.0f, y = 0.0f, z = -1.0f };
                if (tree.try_pick_node(origin, direction, out var picked) && picked.is_valid) {
                    if (!picked.is_alive() || !picked.try_get_transform(out _)) {
                        return fail("picked node context failed");
                    }
                }
            } finally {
                asset_manager.release(asset);
            }

            if (tree.destroy()) {
                return fail("active tree destroy unexpectedly succeeded");
            }
            if (!root.is_alive() || !child.is_alive() || !branch.is_alive()) {
                return fail("active destroy failure invalidated nodes");
            }
            if (!tree_b.destroy() || foreign.is_alive()) {
                return fail("inactive tree destroy did not invalidate its node");
            }
            return script_status.success;
        }
    }
}
