using deren.scripting;
using deren.runtime;
using System;
using System.Runtime.InteropServices;
using System.Threading;

namespace deren {
    // Dedicated wrong-thread / non-blocking refusal check for all five node space queries.
    // Phase 1 performs one main-thread world query so the native path is demonstrably reachable;
    // the C++ fake host checks that callback count, resets its counters, then phase 2 asserts that
    // wrong-thread and non-blocking calls leave every new-module and old-space callback at zero.
    internal static unsafe class node_space_thread_selftest {
        internal static bool requested;
        private static int phase;
        private static scene_nodes? nodes;
        private static context_script? script;
        private static node_id script_node;

        private sealed class context_script : script_base {
            internal node_id node => self;

            internal void bind(ulong tree_handle, node_handle handle) {
                attach(tree_handle, handle);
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
            if (phase == 0) {
                phase = 1;
                return setup();
            }
            if (phase == 1) {
                phase = 2;
                return run_thread_checks();
            }
            return script_status.success;
        }

        [UnmanagedCallersOnly]
        private static script_status stop() {
            return script_status.success;
        }

        private static script_status fail(string message) {
            host_logger.write("Game: node space thread selftest: " + message);
            return script_status.script_failure;
        }

        private static script_status setup() {
            if (!scene_tree.try_create(out var created) || created == null || !created.try_activate()) {
                return fail("tree setup failed");
            }
            var pose = transform_value.identity;
            pose.position.x = 1.0f;
            if (!created.try_create_node(default, "Thread Parent", pose, out var parent) ||
                !created.try_create_node(parent, "Thread Child", pose, out var child)) {
                return fail("node creation failed");
            }
            nodes = new scene_nodes(created, new[] { parent });
            script = new context_script();
            var scene_id = created.native_handle ^ 0x710000000UL;
            script.bind(scene_id, parent.handle);
            script.nodes = nodes;
            script_node = script.node;
            if (!script_node.is_alive() || script_node.tree_handle != created.native_handle ||
                script_node.script_scene_id != scene_id ||
                !script_node.try_get_world_matrix(out _, out var main_status) ||
                main_status != script_status.success) {
                return fail("main-thread reachability query failed");
            }
            return script_status.success;
        }

        private static script_status run_thread_checks() {
            if (!script_node.is_alive() || script == null || nodes == null) {
                return fail("setup state is missing");
            }
            if (!check_thread(script_node, false, script_status.script_failure)) {
                return fail("wrong managed thread was not refused");
            }
            if (!check_thread(script_node, true, script_status.module_unavailable)) {
                return fail("non-blocking thread was not refused");
            }
            script.unbind();
            nodes.Dispose();
            return script_status.success;
        }

        private static bool check_thread(node_id node, bool nonblocking, script_status expected) {
            var failed = 0;
            var thread = new Thread(() => {
                try {
                    if (nonblocking) {
                        host_call_guard.enter_nonblocking_thread();
                    }
                    if (node.try_get_parent(out _, out var parent_status) ||
                        parent_status != expected ||
                        node.try_get_local_matrix(out _, out var local_status) ||
                        local_status != expected ||
                        node.try_get_world_matrix(out _, out var world_status) ||
                        world_status != expected ||
                        node.try_get_world_position(out _, out var position_status) ||
                        position_status != expected ||
                        node.try_get_world_to_local_matrix(out _, out var inverse_status) ||
                        inverse_status != expected ||
                        node.try_get_local_position(out _, out var local_position_status) ||
                        local_position_status != expected ||
                        node.try_set_local_position(default, out var set_local_position_status) ||
                        set_local_position_status != expected ||
                        node.try_set_world_position(default, out var set_world_position_status) ||
                        set_world_position_status != expected ||
                        node.try_get_local_rotation(out _, out var local_rotation_status) ||
                        local_rotation_status != expected ||
                        node.try_set_local_rotation(quaternion.identity, out var set_local_rotation_status) ||
                        set_local_rotation_status != expected ||
                        node.try_get_world_rotation(out _, out var world_rotation_status) ||
                        world_rotation_status != expected ||
                        node.try_set_world_rotation(quaternion.identity, out var set_world_rotation_status) ||
                        set_world_rotation_status != expected) {
                        Interlocked.Exchange(ref failed, 1);
                    }
                } catch {
                    Interlocked.Exchange(ref failed, 1);
                }
            });
            thread.Start();
            thread.Join();
            return failed == 0;
        }
    }
}
