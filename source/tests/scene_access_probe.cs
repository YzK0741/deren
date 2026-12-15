using System;
using System.IO;
using deren;
using deren.scripting;

namespace scene_tests {
    public sealed class scene_access_probe : script_base {
        private static node_id previous;
        private static ulong updates;
        private static double seconds;
        private node_id temporary;
        private int frame;
        [script_field] public bool second;

        private static void check(bool ok, string operation) {
            if (!ok) { throw new InvalidOperationException(operation); }
        }

        public override void on_create() {
            check(game_time.frame_count == updates + 1, "clock before on_create");
            check(scene.try_get_root_count(out var count) && count == 1, "document roots");
            check(scene.try_get_root(0, out var root) && root == self && root.is_alive(), "self");
            check(scene.try_find_root("Probe", out var match) && match == self, "find authored root");
            check(!scene.try_despawn(self, out var denied) && denied == script_status.invalid_node, "authored guard");
            check(!scene.try_spawn("missing-4a", transform, out _, out var missing) &&
                  missing == script_status.asset_not_found, "missing asset");
            check(!scene.try_spawn("block", default, out _, out _), "invalid scale");
            check(scene.try_create_node("Empty", transform, out var empty), "create");
            check(scene.try_set_name(empty, "Marker") && scene.try_find_root("Marker", out var marker) &&
                  marker == empty, "rename");
            check(scene.try_despawn(empty) && !empty.is_alive() && !scene.try_despawn(empty), "stale node");
            check(scene.try_spawn("block", transform, out temporary, out var status), $"spawn {status}");
            check(scene.try_get_root_count(out count) && count == 2, "dynamic roots");
            check(scene.try_get_child_count(temporary, out var children) && children > 0, "child count");
            check(scene.try_get_child(temporary, 0, out var child) && child.is_alive() &&
                  child.try_get_transform(out _) && !scene.try_despawn(child), "imported child");
            check(child.try_get_transform(out var imported), "imported transform");
            var expected = new quaternion(0.2f, 0.4f, 0.4f, 0.8f);
            check(quaternion.angle(expected, imported.rotation) < 0.001f, "native Z-X-Y readback");
            check(scene.try_get_bounds(temporary, out _, out var radius) && radius > 0, "bounds");
            check(scene.try_set_visible(temporary, false) && scene.try_set_visible(temporary, true), "visibility");
            var pose = transform;
            pose.position.x = 2;
            check(temporary.try_set_transform(pose) && temporary.try_get_transform(out var after) &&
                  after.position.x == 2, "transform");
        }

        public override void on_update(float delta_time) {
            seconds += delta_time;
            check(game_time.frame_count == ++updates && game_time.delta_time == delta_time &&
                  game_time.elapsed == seconds, "clock across scene changes");
            if (++frame != 3) { return; }
            if (!second) {
                previous = temporary;
                check(try_change_scene("scenes/next.scene.toml"), "switch");
                return;
            }
            check(previous.is_valid && !previous.is_alive() && !scene.try_get_name(previous, out _), "old scene cleanup");
            check(temporary.is_alive() && scene.try_despawn(temporary) && !temporary.is_alive(), "despawn");
            check(game_time.frame_count == updates, "clock stable during update");
            check(scene.try_get_root_count(out var count) && count == 1, "root count after removal");
            File.WriteAllText("scene-access.ok", "passed");
        }
    }
}
