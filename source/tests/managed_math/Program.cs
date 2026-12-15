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

static void close2(vector_2 actual, vector_2 expected, string label) =>
    near(vector_2.distance(actual, expected), 0, label);

check(Marshal.SizeOf<vector_2>() == 8 && Marshal.SizeOf<vector_3>() == 12 &&
      Marshal.SizeOf<quaternion>() == 16 && Marshal.SizeOf<transform_value>() == 36, "ABI size");
check(Marshal.OffsetOf<transform_value>("rotation_degrees").ToInt32() == 12 &&
      Marshal.OffsetOf<transform_value>("scale").ToInt32() == 24, "ABI fields");
check(vector_2.zero.normalized == vector_2.zero && vector_3.zero.normalized == vector_3.zero, "zero direction");
var tiny = new vector_3(1e-6f, -1e-6f, 0);
check(tiny.is_nearly_zero() && tiny.to_zero_if_close() == vector_3.zero, "inclusive default tolerance");
check(!tiny.is_nearly_zero(7) && tiny.to_zero_if_close(7) == tiny, "finer precision");
var mixed = new vector_3(1e-3f, -1.001e-3f, -1e-4f);
check(!mixed.is_nearly_zero(decimal_places: 3) && mixed.to_zero_if_close(decimal_places: 3) == new vector_3(0, mixed.y, 0), "per-axis snap");
check(mixed.x == 1e-3f && mixed.z == -1e-4f, "snap preserves source");
check(new vector_2(1, -1).is_nearly_zero(decimal_places: 0), "zero decimal places");
check(new vector_2(1e-4f, -2).to_zero_if_close(decimal_places: 4) == new vector_2(0, -2), "2D snap");
var special = new vector_2(float.NaN, float.PositiveInfinity);
check(!special.is_nearly_zero() && special.to_zero_if_close() == special, "preserve nonfinite components");
bool invalid_precision = false;
try { tiny.is_nearly_zero(-1); }
catch (ArgumentOutOfRangeException) { invalid_precision = true; }
check(invalid_precision, "negative precision");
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
// vector_2 public surface and edge cases.
var a2 = new vector_2(1, 2);
var b2 = new vector_2(3, 4);
check(vector_2.zero.is_zero && !a2.is_zero, "2D zero predicate");
check(vector_2.one == new vector_2(1, 1) && vector_2.right == new vector_2(1, 0) &&
      vector_2.left == new vector_2(-1, 0) && vector_2.up == new vector_2(0, 1) &&
      vector_2.down == new vector_2(0, -1), "2D constants");
check(a2.is_finite && !new vector_2(float.NaN, 0).is_finite &&
      !new vector_2(0, float.PositiveInfinity).is_finite, "2D finite");
near(a2.length_squared, 5, "2D length squared");
near(vector_2.distance(a2, b2), MathF.Sqrt(8), "2D distance");
near(vector_2.dot(a2, b2), 11, "2D dot");
close2(new vector_2(3, 4).normalized, new vector_2(0.6f, 0.8f), "2D normalize");
check(vector_2.zero.normalized == vector_2.zero, "2D zero normalized");
close2(vector_2.project(b2, new vector_2(0, 2)), new vector_2(0, 4), "2D project");
close2(vector_2.project(b2, vector_2.zero), vector_2.zero, "2D project zero axis");
close2(vector_2.project_on_plane(b2, vector_2.right), new vector_2(0, 4), "2D plane");
close2(vector_2.project_on_plane(b2, vector_2.zero), b2, "2D plane zero normal");
close2(vector_2.reflect(new vector_2(3, 4), vector_2.up), new vector_2(3, -4), "2D reflect");
close2(vector_2.reflect(b2, vector_2.zero), b2, "2D reflect zero normal");
check(vector_2.angle(vector_2.zero, vector_2.right) == 0, "2D zero angle");
check(vector_2.min(a2, b2) == a2 && vector_2.max(a2, b2) == b2, "2D min max");
close2(vector_2.move_towards(new vector_2(0, 0), new vector_2(3, 4), 2.5f), new vector_2(1.5f, 2), "2D partial move");
check(vector_2.move_towards(a2, b2, 0) == a2, "2D stopped move");
var wide2 = vector_2.move_towards(new vector_2(-float.MaxValue, 0), new vector_2(float.MaxValue, 0), float.MaxValue);
check(wide2 == vector_2.zero, "2D wide move");
close2(vector_2.clamp_magnitude(b2, 2), new vector_2(1.2f, 1.6f), "2D clamp magnitude");
check(vector_2.clamp_magnitude(b2, 0) == vector_2.zero && vector_2.clamp_magnitude(a2, 10) == a2, "2D clamp bounds");
check(a2 + b2 == new vector_2(4, 6) && b2 - a2 == new vector_2(2, 2) && -a2 == new vector_2(-1, -2), "2D add sub negate");
check(a2 * 2f == new vector_2(2, 4) && 2f * a2 == new vector_2(2, 4) && b2 / 2f == new vector_2(1.5f, 2), "2D scalar operators");
check(new vector_2(2, 3) * new vector_2(4, 5) == new vector_2(8, 15) &&
      new vector_2(8, 15) / new vector_2(4, 5) == new vector_2(2, 3), "2D component operators");
check(a2 == new vector_2(1, 2) && a2 != b2 && a2.GetHashCode() == new vector_2(1, 2).GetHashCode(), "2D equality");
check(new vector_2(float.NaN, 0) == new vector_2(float.NaN, 0), "2D NaN equality");
check(vector_2.approximately_equal(new vector_2(1e-7f, -2e-7f), vector_2.zero) &&
      !vector_2.approximately_equal(a2, b2), "2D approximate equality");
bool rejected2 = false;
try { new vector_2(0, 0).is_nearly_zero(-1); }
catch (ArgumentOutOfRangeException) { rejected2 = true; }
check(rejected2, "2D negative precision");
var huge2 = new vector_2(3e38f, 3e38f);
check(huge2.is_finite && float.IsInfinity(huge2.length_squared) && float.IsInfinity(huge2.length), "2D overflow length");
close2(huge2.normalized, new vector_2(1.0f / MathF.Sqrt(2f), 1.0f / MathF.Sqrt(2f)), "2D overflow normalize");
var tiny2 = new vector_2(1e-30f, 2e-30f);
near(tiny2.length, MathF.Sqrt(5f) * 1e-30f, "2D underflow length", 1e-34f);
check(tiny2.length_squared == 0f, "2D underflow squared");
close2(tiny2.normalized, new vector_2(1.0f / MathF.Sqrt(5f), 2.0f / MathF.Sqrt(5f)), "2D underflow normalize");

// vector_3 public surface and edge cases.
var a3 = new vector_3(1, 2, 3);
var b3 = new vector_3(4, 5, 6);
check(vector_3.zero.is_zero && !a3.is_zero, "3D zero predicate");
check(vector_3.one == new vector_3(1, 1, 1) && vector_3.right == new vector_3(1, 0, 0) &&
      vector_3.left == new vector_3(-1, 0, 0) && vector_3.up == new vector_3(0, 1, 0) &&
      vector_3.down == new vector_3(0, -1, 0) && vector_3.back == new vector_3(0, 0, 1) &&
      vector_3.forward == new vector_3(0, 0, -1), "3D constants");
check(a3.is_finite && !new vector_3(float.NaN, 0, 0).is_finite &&
      !new vector_3(0, float.PositiveInfinity, 0).is_finite, "3D finite");
near(a3.length_squared, 14, "3D length squared");
near(vector_3.distance(a3, b3), MathF.Sqrt(27), "3D distance");
near(vector_3.dot(a3, b3), 32, "3D dot");
close(vector_3.project(a3, new vector_3(0, 0, 2)), new vector_3(0, 0, 3), "3D project axis");
close(vector_3.project(a3, vector_3.zero), vector_3.zero, "3D project zero axis");
close(vector_3.project_on_plane(a3, vector_3.zero), a3, "3D plane zero normal");
close(vector_3.reflect(a3, vector_3.zero), a3, "3D reflect zero normal");
check(vector_3.angle(vector_3.zero, vector_3.right) == 0, "3D zero angle");
check(vector_3.min(a3, b3) == a3 && vector_3.max(a3, b3) == b3, "3D min max");
close(vector_3.move_towards(new vector_3(0, 0, 0), new vector_3(2, 3, 6), 3.5f), new vector_3(1, 1.5f, 3), "3D partial move");
check(vector_3.move_towards(a3, b3, 0) == a3, "3D stopped move");
var wide3 = vector_3.move_towards(new vector_3(-float.MaxValue, 0, 0), new vector_3(float.MaxValue, 0, 0), float.MaxValue);
check(wide3 == vector_3.zero, "3D wide move");
close(vector_3.clamp_magnitude(new vector_3(3, 4, 0), 2), new vector_3(1.2f, 1.6f, 0), "3D clamp magnitude");
check(vector_3.clamp_magnitude(a3, 0) == vector_3.zero && vector_3.clamp_magnitude(a3, 100) == a3, "3D clamp bounds");
check(a3 + b3 == new vector_3(5, 7, 9) && b3 - a3 == new vector_3(3, 3, 3) && -a3 == new vector_3(-1, -2, -3), "3D add sub negate");
check(a3 * 2f == new vector_3(2, 4, 6) && 2f * a3 == new vector_3(2, 4, 6) && b3 / 2f == new vector_3(2, 2.5f, 3), "3D scalar operators");
check(new vector_3(2, 3, 4) * new vector_3(5, 6, 7) == new vector_3(10, 18, 28) &&
      new vector_3(10, 18, 28) / new vector_3(5, 6, 7) == new vector_3(2, 3, 4), "3D component operators");
check(a3 == new vector_3(1, 2, 3) && a3 != b3 && a3.GetHashCode() == new vector_3(1, 2, 3).GetHashCode(), "3D equality");
check(new vector_3(float.NaN, 0, 0) == new vector_3(float.NaN, 0, 0), "3D NaN equality");
check(vector_3.approximately_equal(new vector_3(1e-7f, -2e-7f, 3e-7f), vector_3.zero) &&
      !vector_3.approximately_equal(a3, b3), "3D approximate equality");
var huge3 = new vector_3(3e38f, 3e38f, 3e38f);
check(huge3.is_finite && float.IsInfinity(huge3.length_squared) && float.IsInfinity(huge3.length), "3D overflow length");
close(huge3.normalized, new vector_3(1.0f / MathF.Sqrt(3f), 1.0f / MathF.Sqrt(3f), 1.0f / MathF.Sqrt(3f)), "3D overflow normalize");
var tiny3 = new vector_3(1e-30f, 2e-30f, 2e-30f);
near(tiny3.length, 3e-30f, "3D underflow length", 1e-34f);
check(tiny3.length_squared == 0f, "3D underflow squared");
close(tiny3.normalized, new vector_3(1.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f), "3D underflow normalize");

// The two products round to the same float, but their exact difference is -1.
check(vector_2.cross(new(8193, 8192), new(8192, 8191)) == -1f, "2D cross cancellation");
check(vector_3.cross(new(8193, 8192, 0), new(8192, 8191, 0)) == vector_3.forward, "3D cross cancellation");
check(vector_3.dot(new(8193, 8192, 0), new(8191, -8192, 0)) == -1f, "3D dot cancellation");

// Squaring either the input or the limit in float would lose the comparison.
near(vector_2.clamp_magnitude(tiny2, 1e-30f).length, 1e-30f, "2D tiny clamp", 1e-35f);
near(vector_3.clamp_magnitude(tiny3, 1e-30f).length, 1e-30f, "3D tiny clamp", 1e-35f);
near(vector_2.clamp_magnitude(huge2, 1e38f).length, 1e38f, "2D large clamp", 1e33f);
near(vector_3.clamp_magnitude(huge3, 1e38f).length, 1e38f, "3D large clamp", 1e33f);
foreach (float scale in new[] { 1e-30f, 3e38f }) {
    var diagonal = new vector_3(scale, scale, 0);
    near(vector_3.angle(diagonal, scale * vector_3.right), 45, "scale-independent angle");
    close(vector_3.project(vector_3.right, diagonal), new vector_3(0.5f, 0.5f, 0), "scaled projection axis");
    close(quaternion.look_rotation(diagonal) * vector_3.forward, diagonal.normalized, "scaled look direction");
    var target = new quaternion(0, scale, 0, scale);
    near(quaternion.angle(default, quaternion.rotate_towards(default, target, 30)), 30, "scaled partial turn");
    near(quaternion.angle(yaw, quaternion.rotate_towards(default, target, 120)), 0, "scaled turn arrival");
}

Console.WriteLine("Managed math passed, including 4096 compound rotations.");
