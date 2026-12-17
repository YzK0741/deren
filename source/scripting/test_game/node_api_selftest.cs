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
            if (!tree.try_get_root_count(out var root_count, out var root_count_status) ||
                root_count_status != script_status.success || root_count < 1 ||
                !tree.try_get_root(0, out var first_root, out var first_root_status) ||
                first_root_status != script_status.success || !first_root.is_alive() ||
                !tree.try_get_root_count(out var legacy_root_count) || legacy_root_count != root_count ||
                !tree.try_get_root(0, out var legacy_first_root) || legacy_first_root != first_root) {
                return fail("root status overload failed");
            }
            if (tree.try_get_root(root_count, out _, out var out_of_range_status) ||
                out_of_range_status != script_status.invalid_argument) {
                return fail("out-of-range root status was not invalid_argument");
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

            var nodes = new scene_nodes(tree, new[] { root });
            var scene_a = tree.native_handle ^ 0x100000000UL;
            var scene_b = tree.native_handle ^ 0x200000000UL;
            var scene_c = tree.native_handle ^ 0x300000000UL;
            if (tree.native_handle == tree_b.native_handle || scene_a == tree.native_handle ||
                scene_b == tree.native_handle || scene_c == tree.native_handle ||
                scene_a == scene_b || scene_a == scene_c || scene_b == scene_c) {
                return fail("tree handles and script scene ids collided");
            }

            var script_one = new context_script();
            script_one.bind(scene_a, root.handle);
            script_one.nodes = nodes;
            var self_one = script_one.node;
            if (!self_one.is_alive() || self_one.tree_handle != tree.native_handle ||
                script_one.scene_id != scene_a || script_one.scene_id == tree.native_handle ||
                self_one.script_scene_id != scene_a ||
                !self_one.try_get_transform(out _) || !self_one.try_get_name(out name) || name != "Root Renamed" ||
                !self_one.try_get_child_count(out count) || count != 2 ||
                !self_one.try_get_child(0, out var script_child) || !script_child.is_alive() ||
                !script_child.try_get_name(out _)) {
                return fail("script self context failed");
            }

            var script_two = new context_script();
            script_two.bind(scene_b, branch.handle);
            script_two.nodes = nodes;
            var branch_self = script_two.node;
            if (!branch_self.is_alive() || branch_self.tree_handle != tree.native_handle ||
                branch_self.script_scene_id != scene_b || !branch_self.try_get_name(out name) ||
                name != "Branch") {
                return fail("second script context on the same scene failed");
            }
            if (!nodes.create("Dynamic A", pose, out var dynamic_a, out var dynamic_status) ||
                dynamic_status != script_status.success || !dynamic_a.is_alive()) {
                return fail("dynamic root creation failed");
            }
            var script_three = new context_script();
            script_three.bind(scene_c, dynamic_a.handle);
            script_three.nodes = nodes;
            var dynamic_self = script_three.node;
            if (!dynamic_self.is_alive() || dynamic_self.tree_handle != tree.native_handle ||
                dynamic_self.script_scene_id != scene_c ||
                !dynamic_self.try_reparent(root, true, out var same_scene_status) ||
                same_scene_status != script_status.success || !dynamic_self.is_alive() ||
                !dynamic_self.try_reparent(default, true, out var root_status) ||
                root_status != script_status.success || !dynamic_self.is_alive() ||
                !dynamic_self.try_destroy() || dynamic_self.is_alive()) {
                return fail("same-scene dynamic reparent across script contexts failed");
            }
            script_three.unbind();
            if (branch_self.try_reparent(foreign, true, out var cross_status) ||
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
            script_one.bind(scene_a, child.handle);
            script_one.nodes = nodes;
            var self_two = script_one.node;
            if (saved_one.is_alive() || !self_two.is_alive() || !self_two.try_get_transform(out _) ||
                self_two.tree_handle != tree.native_handle) {
                return fail("reattach revived the old context");
            }
            script_one.unbind();

            // Script-managed dynamic nodes use the scene_nodes management path for structural
            // operations; document-owned nodes are not created here.
            script_one.bind(scene_a, root.handle);
            script_one.nodes = nodes;
            var root_script = script_one.node;
            if (!root_script.try_create_child("Dynamic Child", pose, out var dynamic_child) ||
                !dynamic_child.try_create_child("Dynamic Grand", pose, out var dynamic_grand) ||
                !dynamic_child.is_alive() || !dynamic_grand.is_alive() ||
                !dynamic_child.try_destroy() || dynamic_child.is_alive() || dynamic_grand.is_alive()) {
                return fail("dynamic child lifecycle failed");
            }
            if (!nodes.create("Dynamic Root", pose, out var dynamic_root, out var create_status) ||
                create_status != script_status.success || !dynamic_root.is_alive()) {
                return fail("dynamic root creation failed");
            }
            var dynamic_root_script = new node_id(dynamic_root.handle, script_one.node_context);
            if (!dynamic_root_script.try_reparent(root, true, out var reparent_status) ||
                reparent_status != script_status.success || !dynamic_root_script.is_alive() ||
                !dynamic_root_script.try_reparent(default, true, out var dynamic_root_status) ||
                dynamic_root_status != script_status.success ||
                !dynamic_root_script.is_alive() || !dynamic_root_script.try_destroy() ||
                dynamic_root_script.is_alive()) {
                return fail("dynamic node management failed");
            }
            if (!nodes.create("Dynamic Parent", pose, out var dynamic_parent, out var parent_status) ||
                parent_status != script_status.success ||
                !nodes.create("Dynamic Parent Child", pose, out var dynamic_parent_child,
                              out var parent_child_status) ||
                parent_child_status != script_status.success) {
                return fail("dynamic subtree setup failed");
            }
            var dynamic_parent_script = new node_id(dynamic_parent.handle, script_one.node_context);
            var dynamic_parent_child_script = new node_id(dynamic_parent_child.handle, script_one.node_context);
            if (!dynamic_parent_child_script.try_reparent(dynamic_parent_script, true, out var link_status) ||
                link_status != script_status.success || !dynamic_parent_script.try_destroy() ||
                dynamic_parent_script.is_alive() || dynamic_parent_child_script.is_alive() ||
                nodes.count != 1) {
                return fail("dynamic subtree reparent/destroy failed");
            }
            if (!nodes.create("Despawn Root", pose, out var despawn_root, out var despawn_create_status) ||
                despawn_create_status != script_status.success || nodes.count != 2 ||
                !nodes.despawn(despawn_root, out var despawn_status) ||
                despawn_status != script_status.success || despawn_root.is_alive() || nodes.count != 1) {
                return fail("dynamic despawn failed");
            }
            if (!nodes.create("Order A", pose, out var order_a, out var order_status) ||
                order_status != script_status.success ||
                !nodes.create("Order B", pose, out var order_b, out order_status) ||
                order_status != script_status.success ||
                !nodes.create("Order C", pose, out var order_c, out order_status) ||
                order_status != script_status.success || nodes.count != 4) {
                return fail("ordered roots setup failed");
            }
            var order_c_script = new node_id(order_c.handle, script_one.node_context);
            if (!order_c_script.try_reparent(order_a, true, out var order_reparent_status) ||
                order_reparent_status != script_status.success || nodes.count != 3 ||
                !order_c_script.try_reparent(default, true, out var order_root_status) ||
                order_root_status != script_status.success || nodes.count != 4 ||
                !tree.try_get_name(order_a, out var root_name) || root_name != "Order A" ||
                !tree.try_get_name(order_b, out root_name) || root_name != "Order B" ||
                !tree.try_get_name(order_c, out root_name) || root_name != "Order C" ||
                !nodes.root(1).try_get_name(out root_name) || root_name != "Order A" ||
                !nodes.root(2).try_get_name(out root_name) || root_name != "Order B" ||
                !nodes.root(3).try_get_name(out root_name) || root_name != "Order C") {
                return fail("ordered dynamic reparent failed");
            }
            if (!nodes.despawn(order_a, out var order_despawn_status) ||
                order_despawn_status != script_status.success || nodes.count != 3 ||
                !nodes.root(1).try_get_name(out root_name) || root_name != "Order B" ||
                !nodes.root(2).try_get_name(out root_name) || root_name != "Order C") {
                return fail("ordered dynamic root removal failed");
            }
            var order_b_script = new node_id(order_b.handle, script_one.node_context);
            if (!order_b_script.try_destroy() || nodes.count != 2 ||
                !nodes.root(1).try_get_name(out root_name) || root_name != "Order C" ||
                nodes.root_storage_count != 1 || nodes.root_tombstone_count != 0) {
                return fail("dynamic root compaction order failed");
            }
            if (!nodes.despawn(order_c, out var order_last_despawn_status) ||
                order_last_despawn_status != script_status.success || nodes.count != 1 ||
                nodes.root_storage_count != 0) {
                return fail("ordered dynamic root cleanup failed");
            }
            script_one.unbind();
            script_two.unbind();
            nodes.Dispose();

            // Document Dispose releases every remaining dynamic root and leaves the authored roots.
            var dispose_nodes = new scene_nodes(tree, new[] { root });
            if (!dispose_nodes.create("Dispose One", pose, out var dispose_one, out var dispose_status) ||
                dispose_status != script_status.success ||
                !dispose_nodes.create("Dispose Two", pose, out var dispose_two, out dispose_status) ||
                dispose_status != script_status.success || dispose_nodes.count != 3) {
                return fail("document dispose setup failed");
            }
            dispose_nodes.Dispose();
            if (dispose_nodes.count != 1 || dispose_one.is_alive() || dispose_two.is_alive()) {
                return fail("document dispose did not release its dynamic roots");
            }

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
            if (tree_b.try_get_root_count(out _, out var destroyed_root_count_status) ||
                destroyed_root_count_status != script_status.invalid_argument ||
                tree_b.try_get_root(0, out _, out var destroyed_root_status) ||
                destroyed_root_status != script_status.invalid_argument) {
                return fail("destroyed tree root status overloads failed");
            }
            return script_status.success;
        }
    }
}
