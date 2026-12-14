using System;
using System.Numerics;
using System.Runtime.InteropServices;
using deren;

static void check(bool passed, string label) {
    if (!passed) { throw new InvalidOperationException(label); }
}

static void near(float actual, float expected, string label, float tolerance = 2e-5f) {
    if (!(MathF.Abs(actual - expected) <= tolerance)) {
        throw new InvalidOperationException($"{label}: {actual} vs {expected}");
    }
}

static void close(vector_3 actual, vector_3 expected, string label) =>
    near(vector_3.distance(actual, expected), 0, label);

check(Marshal.SizeOf<vector_2>() == 8 && Marshal.SizeOf<vector_3>() == 12 &&
      Marshal.SizeOf<quaternion>() == 16 && Marshal.SizeOf<transform_value>() == 36, "ABI size");
check(Marshal.OffsetOf<transform_value>("rotation_degrees").ToInt32() == 12 &&
      Marshal.OffsetOf<transform_value>("scale").ToInt32() == 24, "ABI fields");
check(vector_2.zero.normalized == vector_2.zero && vector_3.zero.normalized == vector_3.zero, "zero direction");
near(new vector_2(3, 4).length, 5, "2D length");
near(vector_2.cross(vector_2.right, vector_2.up), 1, "2D cross");
near(vector_2.angle(vector_2.up, vector_2.down), 180, "2D opposite");
near(vector_2.clamp_magnitude(new vector_2(3, 4), 2).length, 2, "limit");
check(vector_2.move_towards(vector_2.left, vector_2.right, 5) == vector_2.right, "2D arrival");
check(vector_2.lerp(vector_2.left, vector_2.right, -1) == vector_2.left, "clamped 2D lerp");
var v = new vector_3(2, -1, 3);
close(vector_3.cross(vector_3.right, vector_3.up), vector_3.back, "handedness");
near(vector_3.angle(vector_3.forward, vector_3.up), 90, "3D angle");
close(vector_3.project(v, 2 * vector_3.up), vector_3.down, "project");
close(vector_3.project(v, vector_3.zero), vector_3.zero, "zero axis");
close(vector_3.project_on_plane(v, vector_3.up), new vector_3(2, 0, 3), "plane");
close(vector_3.reflect(v, 4 * vector_3.up), new vector_3(2, 1, 3), "reflect");
close(vector_3.move_towards(v, v, 0), v, "stationary");
close(vector_3.lerp(v, vector_3.one, 3), vector_3.one, "clamped lerp");
near(mathf.repeat(-1, 5), 4, "negative wrap");
near(mathf.ping_pong(7, 5), 3, "ping pong");
near(mathf.delta_angle(350, 10), 20, "short arc");
near(mathf.lerp_angle(10, 350, 0.5f), 0, "angle midpoint");
near(mathf.move_towards_angle(350, 10, 4), 354, "wrap step");
near(mathf.inverse_lerp(4, 2, 3), 0.5f, "reverse lerp");
near(mathf.inverse_lerp(2, 2, 3), 0, "constant interval");
near(mathf.move_towards(2, 0, 5), 0, "no overshoot");
check(mathf.approximately(1, 1.0000001f) && !mathf.approximately(1, 1.01f), "tolerance");
float speed = 0, splitSpeed = 0;
float single = mathf.smooth_damp(0, 1, ref speed, 0.4f, 0.2f);
float split = mathf.smooth_damp(0, 1, ref splitSpeed, 0.4f, 0.1f);
split = mathf.smooth_damp(split, 1, ref splitSpeed, 0.4f, 0.1f);
near(split, single, "damped position");
near(splitSpeed, speed, "damped velocity");
near(mathf.smooth_damp(single, 1, ref speed, 0.4f, 0), single, "paused step");

var yaw = quaternion.angle_axis(90, vector_3.up);
close(yaw * vector_3.forward, vector_3.left, "positive yaw");
close(quaternion.inverse(yaw) * (yaw * v), v, "inverse");
close(default(quaternion) * v, v, "default rotation");
near(quaternion.angle(quaternion.identity, quaternion.slerp(quaternion.identity, yaw, 0.5f)), 45, "slerp");
near(quaternion.angle(yaw, quaternion.rotate_towards(yaw, quaternion.identity, 12)), 12, "turn rate");
near(quaternion.angle(yaw, new quaternion(-yaw.x, -yaw.y, -yaw.z, -yaw.w)), 0, "antipodal");
foreach (var dir in new[] { vector_3.up, vector_3.down, vector_3.forward, vector_3.right, v }) {
    close(quaternion.look_rotation(dir) * vector_3.forward, dir.normalized, "look direction");
}
close(quaternion.look_rotation(vector_3.zero) * v, v, "zero forward");
close(quaternion.look_rotation(vector_3.forward, vector_3.right) * vector_3.up, vector_3.right, "up hint");
var pose = transform_value.identity;
pose.scale = new vector_3(3, -2, 0.5f);
pose.position = new vector_3(5, 4, -1);
var random = new Random(47);
for (int i = 0; i < 4096; i++) {
    float pitch = (i % 8) switch {
        0 => 90f, 1 => -90f, 2 => 89.99999f, 3 => -90.001f, _ => random.NextSingle() * 720 - 360
    };
    float y = random.NextSingle() * 720 - 360;
    float z = random.NextSingle() * 720 - 360;
    var q = quaternion.euler(pitch, y, z);
    pose.rotation = q;
    var expected = Matrix4x4.CreateRotationZ(z * mathf.deg_to_rad) *
                   Matrix4x4.CreateRotationX(pitch * mathf.deg_to_rad) *
                   Matrix4x4.CreateRotationY(y * mathf.deg_to_rad);
    var rotated = Vector3.Transform(new Vector3(v.x, v.y, v.z), expected);
    close(q * v, new vector_3(rotated.X, rotated.Y, rotated.Z), "Z-X-Y composition");
    close(pose.rotation * v, q * v, "Euler round trip");
    close(pose.inverse_transform_point(pose.transform_point(v)), v, "point round trip");
    close(pose.inverse_transform_direction(pose.transform_direction(v)), v, "direction round trip");
    close((q * yaw) * v, q * (yaw * v), "composition");
}
bool rejected = false;
try { default(transform_value).inverse_transform_point(v); }
catch (InvalidOperationException) { rejected = true; }
check(rejected, "singular scale");
Console.WriteLine("Managed math passed, including 4096 compound rotations.");
