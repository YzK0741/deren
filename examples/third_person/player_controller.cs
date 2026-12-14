using System;
using deren;
using deren.scripting;

namespace training_arena;

public sealed partial class player_controller : script_base {
    private const float radians = MathF.PI / 180.0F;
    private const float arena_edge = 8.0F;
    // The first reaction event in the local Attack01 timeline is at frame 6.
    private const float strike_contact_time = 6.0F / 30.0F;
    // Attack01 uses a fixed entry and exit in the local montage.
    private const float strike_entry_blend = 0.20F;
    private const float strike_exit_blend = 0.24F;
    private const float turn_speed = 800.0F;
    private const float rate_change = 4.0F;
    private const float locomotion_blend = 0.16F;
    private const float walk_speed = 1.65F;
    private const float run_speed = 5.25F;
    private const float sprint_speed = 7.8F;
    private const float brisk_walk_rate = 1.5F;
    private const float camera_height = -0.78F;
    private orbit_camera camera = new() {
        yaw_degrees = 180.0F, pitch_degrees = 15.0F, distance = 3.6F, vertical_fov_degrees = 52.0F
    };
    private string[]? clips;
    private string? active_clip;
    private bool pointer_installed;
    private bool initialized;
    private bool orbiting;
    private bool attack_queued;
    private bool striking;
    private float entry_remaining;
    private float strike_time;
    private float strike_duration;
    private float active_rate = 1.0F;
    private float facing;
    private float move_speed;
    private bool walk_mode;
    private float walk_rate = 1.0F;

    private readonly record struct gait_settings(float speed, float acceleration, float friction, float smooth, float period);
    private readonly record struct turn_key(float time, float value, float incoming, float outgoing);
    private gait_settings[] gaits = [];
    private turn_key[] turn_keys = [];
    private float brake = 0, drag = 0;
    private int phase_count = 0;
    private float vx, vz, yaw_rate, moving_time, phase;
    private float recovery;
    partial void load_motion();

    private float turn_scale(float t) {
        if (turn_keys.Length == 0) { return 1; }
        for (int i = 1; i < turn_keys.Length; ++i) {
            var a = turn_keys[i - 1];
            var b = turn_keys[i];
            if (t > b.time) { continue; }
            float span = b.time - a.time;
            float u = Math.Clamp((t - a.time) / span, 0, 1);
            float blend = u * u * (3 - 2 * u);
            return a.value + (b.value - a.value) * blend
                + span * u * (1 - u) * ((1 - u) * a.outgoing - u * b.incoming);
        }
        return turn_keys[^1].value;
    }

    private void steer(float desired, float smooth, float dt) {
        float angle = MathF.IEEERemainder(desired - facing, 360);
        float omega = 2 / Math.Max(0.0001F, smooth * turn_scale(moving_time));
        float u = omega * dt;
        float decay = 1 / (1 + u + 0.48F * u * u + 0.235F * u * u * u);
        float delta = (yaw_rate - omega * angle) * dt;
        yaw_rate = (yaw_rate - omega * delta) * decay;
        float remaining = (angle - delta) * decay;
        if (angle * remaining <= 0 || Math.Abs(remaining) < 0.01F) {
            remaining = yaw_rate = 0;
        }
        facing = MathF.IEEERemainder(facing + angle - remaining, 360);
    }

    private float speed_now() => MathF.Sqrt(vx * vx + vz * vz);

    private void ground_velocity(float x, float z, bool input, gait_settings target, float dt) {
        float speed = speed_now();
        if (!input || speed * speed > 1.01F * target.speed * target.speed) {
            float next = speed - dt * (brake + drag * speed);
            if (next < 0.1F || speed == 0) {
                vx = vz = 0;
            } else {
                if (input && x * vx + z * vz > 0) { next = Math.Max(next, target.speed); }
                vx *= next / speed;
                vz *= next / speed;
            }
        }
        if (!input) { return; }
        speed = speed_now();
        float turn = Math.Min(target.friction * dt, 1);
        vx += (x * speed - vx) * turn + x * target.acceleration * dt;
        vz += (z * speed - vz) * turn + z * target.acceleration * dt;
        speed = speed_now();
        if (speed > target.speed) {
            vx *= target.speed / speed;
            vz *= target.speed / speed;
        }
    }

    private void sample_movement(float speed, float dt, int target) {
        // A seek cancels the native fade. After an attack, finish the socket
        // and pose transition on a real clip, then inherit its stride phase.
        if (active_clip == "strike") {
            recovery = strike_exit_blend;
            play(speed <= 0.001F ? "idle" : target == 3 ? "sprint" : target == 2 ? "run" : "walk");
        }
        if (recovery > 0) {
            recovery = Math.Max(0, recovery - dt);
            if (recovery > 0) { return; }
            if (animation_player.try_get_info(self, out var info) && info.duration > 0 && active_clip != "idle") {
                phase = info.time / info.duration;
            }
        }
        if (speed <= 0.001F) {
            phase = 0;
            play("idle");
            return;
        }
        int low = speed < gaits[1].speed ? 0 : speed < gaits[2].speed ? 1 : 2;
        var a = gaits[low];
        var b = gaits[low + 1];
        float weight = Math.Clamp((speed - a.speed) / (b.speed - a.speed), 0, 1);
        phase += dt / (a.period + weight * (b.period - a.period));
        phase -= MathF.Floor(phase);
        // Each phase row is idle, walk, run, sprint. Never advance the
        // player clock across rows: its fractional coordinate is the mix.
        int row = (int)MathF.Round(phase * phase_count) % phase_count;
        play("locomotion", 0);
        if (active_clip == "locomotion") {
            animation_player.try_seek(self, row * 4 + low + weight);
        }
    }


    public override void on_update(float delta_time) {
        if (!initialized) {
            initialized = true;
            load_motion();
            pointer_installed = input_events.try_set_callback(on_pointer);
        }

        float dt = Math.Clamp(delta_time, 0.0F, 0.05F);
        float right = axis("move_right", "move_left");
        float forward = axis("move_forward", "move_back");
        float length = MathF.Sqrt(right * right + forward * forward);
        float camera_yaw = camera.yaw_degrees * radians;
        float x = right * MathF.Cos(camera_yaw) - forward * MathF.Sin(camera_yaw);
        float z = -right * MathF.Sin(camera_yaw) - forward * MathF.Cos(camera_yaw);
        bool wants_attack = attack_queued || input_state.was_pressed("attack");
        attack_queued = false;
        if (input_state.was_pressed("toggle_walk")) { walk_mode = !walk_mode; }
        bool fast = input_state.is_down("run");
        bool has_run = clips != null && Array.IndexOf(clips, "run") >= 0;
        bool full_set = has_run && Array.IndexOf(clips!, "sprint") >= 0;
        bool sprinting = full_set && fast;
        bool running = has_run && (fast || (full_set && !walk_mode));
        var pose = transform;

        bool dynamic_gait = phase_count > 0 && clips != null && Array.IndexOf(clips, "locomotion") >= 0;
        if (!dynamic_gait && !striking && length > 0.0F) {
            float desired = MathF.Atan2(x, z) / radians;
            float turn = MathF.IEEERemainder(desired - facing, 360.0F);
            facing = MathF.IEEERemainder(facing + Math.Clamp(turn, -turn_speed * dt, turn_speed * dt), 360.0F);
        }
        if (!striking && wants_attack && clips != null && Array.IndexOf(clips, "strike") >= 0) {
            move_speed = 0.0F;
            vx = vz = yaw_rate = moving_time = phase = recovery = 0;
            striking = true;
            strike_time = 0.0F;
            strike_duration = 0.0F;
            entry_remaining = strike_entry_blend;
            host_logger.write("Training arena: attack started.");
        }

        if (striking) {
            // Seeking cancels the native blend. Keep the player running at zero
            // speed through entry so the fade advances but frame zero stays put.
            play("strike", 0.0F);
            if (strike_duration == 0.0F && animation_player.try_get_info(self, out var strike) &&
                clips != null && strike.current_clip == Array.IndexOf(clips, "strike")) {
                strike_duration = strike.duration;
            }
            if (strike_duration > 0.0F && entry_remaining > 0.0F) {
                entry_remaining = MathF.Max(0.0F, entry_remaining - dt);
            } else if (strike_duration > 0.0F) {
                float previous = strike_time;
                float next = Math.Min(strike_time + dt, strike_duration);
                if (animation_player.try_seek(self, next)) { strike_time = next; }
                float contact = Math.Min(strike_contact_time, strike_duration);
                if (previous < contact && strike_time >= contact) {
                    training_target.active?.try_hit(pose.position, facing * radians);
                }
                if (strike_time >= strike_duration) { striking = false; }
            }
        } else if (dynamic_gait) {
            int requested = sprinting ? 3 : running ? 2 : 1;
            var target = gaits[requested];
            bool input = length > 0;
            if (input) {
                x /= length;
                z /= length;
                moving_time += dt;
                steer(MathF.Atan2(x, z) / radians, target.smooth, dt);
            } else {
                moving_time = yaw_rate = 0;
            }
            ground_velocity(x, z, input, target, dt);
            float px = pose.position.x + vx * dt;
            float pz = pose.position.z + vz * dt;
            pose.position.x = Math.Clamp(px, -arena_edge, arena_edge);
            pose.position.z = Math.Clamp(pz, -arena_edge, arena_edge);
            if (pose.position.x != px) { vx = 0; }
            if (pose.position.z != pz) { vz = 0; }
            sample_movement(speed_now(), dt, requested);
        } else if (length > 0.0F) {
            float goal = fast && !running ? brisk_walk_rate : 1.0F;
            walk_rate = running ? 1.0F : walk_rate + Math.Clamp(goal - walk_rate, -rate_change * dt, rate_change * dt);
            float target_speed = sprinting ? sprint_speed : running ? (full_set ? run_speed : 3.5F) : walk_speed * walk_rate;
            float change = Math.Max(move_speed, target_speed) * dt / locomotion_blend;
            move_speed += Math.Clamp(target_speed - move_speed, -change, change);
            float step = move_speed * dt / length;
            pose.position.x = Math.Clamp(pose.position.x + x * step, -arena_edge, arena_edge);
            pose.position.z = Math.Clamp(pose.position.z + z * step, -arena_edge, arena_edge);
            play(sprinting ? "sprint" : running ? "run" : "walk", walk_rate);
        } else {
            walk_rate = 1.0F;
            move_speed = 0.0F;
            play("idle");
        }

        pose.rotation_degrees.y = facing;
        transform = pose;
        camera.target = new vector_3 { x = pose.position.x, y = pose.position.y + camera_height, z = pose.position.z };
        camera.try_apply();
    }

    public override void on_destroy() {
        if (pointer_installed) { input_events.try_set_callback(null); }
    }

    private static float axis(string positive, string negative) =>
        (input_state.is_down(positive) ? 1.0F : 0.0F) -
        (input_state.is_down(negative) ? 1.0F : 0.0F);

    private void on_pointer(input_event value) {
        switch (value.type) {
            case input_type.focus_lost:
                orbiting = attack_queued = false;
                break;
            case input_type.mouse_button when value.button == 1:
                orbiting = value.down;
                break;
            case input_type.mouse_button when value.button == 0 && value.down:
                attack_queued = true;
                break;
            case input_type.mouse_move when orbiting:
                camera.yaw_degrees = MathF.IEEERemainder(camera.yaw_degrees + value.dx * 0.24F, 360.0F);
                camera.pitch_degrees = Math.Clamp(camera.pitch_degrees + value.dy * 0.20F, -8.0F, 55.0F);
                break;
            case input_type.scroll:
                camera.distance = Math.Clamp(camera.distance * MathF.Exp(-0.12F * value.wheel), 2.3F, 7.0F);
                break;
        }
    }

    private void play(string name, float rate = 1.0F) {
        if (name == active_clip) {
            if (rate != active_rate && animation_player.try_set_speed(self, rate)) {
                active_rate = rate;
            }
            return;
        }
        if (clips == null) {
            string[] available = animation_player.get_clip_names(self);
            if (available.Length == 0) { return; }
            clips = available;
        }

        int index = Array.IndexOf(clips, name);
        if (index < 0) { return; }
        float blend = name == "locomotion" ? 0 : name == "strike" ? strike_entry_blend : active_clip switch {
            "strike" => strike_exit_blend,
            "idle" or "walk" or "run" or "sprint" or "locomotion" => locomotion_blend,
            _ => 0.0F
        };
        bool selected = blend > 0.0F
            ? animation_player.try_cross_fade(self, index, blend)
            : animation_player.try_select(self, index);
        if (selected && animation_player.try_set_speed(self, rate) && animation_player.try_set_playing(self, true)) {
            active_clip = name;
            active_rate = rate;
            host_logger.write($"Training arena: {name}.");
        }
    }
}

public sealed class training_target : script_base {
    private const float hit_range = 1.65F;
    private const float recoil_duration = 0.36F;

    internal static training_target? active { get; private set; }
    private transform_value rest;
    private float remaining;

    public override void on_create() {
        rest = transform;
        active = this;
    }

    public override void on_destroy() {
        if (active == this) { active = null; }
    }

    internal void try_hit(vector_3 origin, float yaw) {
        float x = rest.position.x - origin.x;
        float z = rest.position.z - origin.z;
        float distance = MathF.Sqrt(x * x + z * z);
        float front = MathF.Sin(yaw) * x + MathF.Cos(yaw) * z;
        if (distance > hit_range || front < distance * 0.55F) { return; }
        remaining = recoil_duration;
        contact_effect.active?.emit(rest, origin);
        host_logger.write("Training arena: target hit.");
    }

    public override void on_update(float delta_time) {
        if (remaining <= 0.0F) { return; }
        remaining = MathF.Max(0.0F, remaining - delta_time);
        float recoil = MathF.Sin(MathF.PI * remaining / recoil_duration);
        var pose = rest;
        pose.position.y += 0.18F * recoil;
        pose.rotation_degrees.x += 28.0F * recoil;
        transform = pose;
    }
}

public sealed class contact_effect : script_base {
    internal static contact_effect? active { get; private set; }
    private float time = -1;
    private transform_value hidden;

    public override void on_create() {
        hidden = transform;
        active = this;
    }

    public override void on_destroy() {
        if (active == this) { active = null; }
    }

    internal void emit(transform_value target, vector_3 player) {
        if (!animation_player.try_seek(self, 0)) { return; }
        // The block and particle mesh both import from a centered unit cube.
        // Compensate the import shift, then place the burst at the near face.
        const float radius = 0.8660254F;
        float x = player.x - target.position.x;
        float z = player.z - target.position.z;
        float distance = MathF.Max(MathF.Abs(x), MathF.Abs(z));
        var pose = hidden;
        pose.position = target.position;
        pose.position.y += radius * (1 - target.scale.y) + 0.15F;
        if (distance > 0.001F) {
            pose.position.x += x / distance * (target.scale.x * 0.5F + 0.04F);
            pose.position.z += z / distance * (target.scale.z * 0.5F + 0.04F);
            pose.rotation_degrees.y = MathF.Atan2(x, z) * (180.0F / MathF.PI);
        }
        transform = pose;
        time = 0;
        host_logger.write("Training arena: contact burst.");
    }

    public override void on_update(float delta_time) {
        if (time < 0) { return; }
        time += Math.Clamp(delta_time, 0, 0.05F);
        if (animation_player.try_get_info(self, out var clip) && time < clip.duration &&
            animation_player.try_seek(self, time)) { return; }
        transform = hidden;
        time = -1;
    }
}
