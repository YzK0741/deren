using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using deren;

if (args.Length >= 1 && args[0] == "--matrix-bench") {
    matrix_bench.run(args.Length > 1 ? args[1] : null);
    return;
}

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

static void close4(vector_4 actual, vector_4 expected, string label) {
    near(actual.x, expected.x, label + ".x");
    near(actual.y, expected.y, label + ".y");
    near(actual.z, expected.z, label + ".z");
    near(actual.w, expected.w, label + ".w");
}

static void close_vector(vector_3 actual, vector_3 expected, string label, float tolerance) {
    near(actual.x, expected.x, label + ".x", tolerance);
    near(actual.y, expected.y, label + ".y", tolerance);
    near(actual.z, expected.z, label + ".z", tolerance);
}

static void close_matrix(matrix_4x4 actual, matrix_4x4 expected, string label, float tolerance = 2e-4f) {
    for (var row = 0; row < 4; ++row) {
        for (var column = 0; column < 4; ++column) {
            var scale = MathF.Max(1f, MathF.Max(MathF.Abs(actual[row, column]), MathF.Abs(expected[row, column])));
            near(actual[row, column], expected[row, column], $"{label}[{row},{column}]", tolerance * scale);
        }
    }
}

static void close_matrix_scaled(matrix_4x4 actual, matrix_4x4 expected, string label, float tolerance = 2e-3f) {
    for (var row = 0; row < 3; ++row) {
        var scale = (double)expected[row, 0] * expected[row, 0] +
                    (double)expected[row, 1] * expected[row, 1] +
                    (double)expected[row, 2] * expected[row, 2];
        var row_tolerance = tolerance * Math.Max(1e-30, Math.Sqrt(scale));
        for (var column = 0; column < 3; ++column) {
            near(actual[row, column], expected[row, column], $"{label}[{row},{column}]", (float)row_tolerance);
        }
    }
    var translation_magnitude = Math.Max(Math.Abs(expected.m30),
        Math.Max(Math.Abs(expected.m31), Math.Abs(expected.m32)));
    var translation_tolerance = (float)(tolerance * Math.Max(1e-30, translation_magnitude));
    near(actual.m30, expected.m30, label + ".m30", translation_tolerance);
    near(actual.m31, expected.m31, label + ".m31", translation_tolerance);
    near(actual.m32, expected.m32, label + ".m32", translation_tolerance);
}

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

// matrix_4x4 layout and basic operations.
check(Marshal.SizeOf<vector_4>() == 16 && Marshal.SizeOf<matrix_4x4>() == 64 &&
      !RuntimeHelpers.IsReferenceOrContainsReferences<matrix_4x4>(), "matrix size/no references");
var mxProbe = new matrix_4x4(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
var mxProbeNative = new Matrix4x4(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
check(Unsafe.As<matrix_4x4, Matrix4x4>(ref mxProbe).Equals(mxProbeNative), "matrix layout");
check(Marshal.OffsetOf<matrix_4x4>("m30").ToInt32() == 48 &&
      Marshal.OffsetOf<matrix_4x4>("m32").ToInt32() == 56, "matrix translation offsets");

var mxIdentity = matrix_4x4.identity;
var mxZero = matrix_4x4.zero;
check(mxIdentity.is_identity && !mxZero.is_identity && mxIdentity.is_finite && mxZero.is_finite, "identity/zero");
check(mxIdentity.m00 == 1 && mxIdentity.m11 == 1 && mxIdentity.m22 == 1 && mxIdentity.m33 == 1 &&
      mxZero == default(matrix_4x4), "identity fields");
var mxNegZero = mxZero;
mxNegZero.m00 = -0f;
check(mxNegZero == mxZero && mxNegZero.GetHashCode() == mxZero.GetHashCode(), "negative zero equality");
near(mxProbe.determinant, 0, "singular probe determinant");
var mxScale234 = matrix_4x4.scale(new vector_3(2, 3, 4));
near(mxScale234.determinant, 24, "scale determinant");
near(matrix_4x4.translate(new vector_3(5, -2, 7)).determinant, 1, "translation determinant");

var mxTranspose = mxProbe.transposed;
check(mxTranspose.m00 == mxProbe.m00 && mxTranspose.m01 == mxProbe.m10 &&
      mxTranspose.m12 == mxProbe.m21 && mxTranspose.m33 == mxProbe.m33, "transpose");
var mxIndexed = mxZero;
mxIndexed[0, 1] = 2f;
mxIndexed[3, 2] = 5f;
check(mxIndexed.m01 == 2f && mxIndexed.m32 == 5f && mxIndexed[0, 1] == 2f && mxIndexed[3, 2] == 5f, "indexer");
close4(mxProbe.get_row(1), new vector_4(5, 6, 7, 8), "get_row");
close4(mxProbe.get_column(1), new vector_4(2, 6, 10, 14), "get_column");
var mxOutOfRange = 0;
try { _ = mxIndexed[4, 0]; } catch (ArgumentOutOfRangeException) { ++mxOutOfRange; }
try { _ = mxIndexed[0, -1]; } catch (ArgumentOutOfRangeException) { ++mxOutOfRange; }
try { mxIndexed[0, 4] = 1f; } catch (ArgumentOutOfRangeException) { ++mxOutOfRange; }
try { _ = mxProbe.get_row(4); } catch (ArgumentOutOfRangeException) { ++mxOutOfRange; }
try { _ = mxProbe.get_column(-1); } catch (ArgumentOutOfRangeException) { ++mxOutOfRange; }
check(mxOutOfRange == 5, "matrix index bounds");

var mxTranslate = matrix_4x4.translate(new vector_3(2, 3, 4));
var mxScale = matrix_4x4.scale(new vector_3(2, 3, 4));
var mxTranslateScale = mxTranslate * mxScale;
var mxScaleTranslate = mxScale * mxTranslate;
check(mxTranslateScale.m00 == 2 && mxTranslateScale.m11 == 3 && mxTranslateScale.m22 == 4 &&
      mxTranslateScale.m30 == 4 && mxTranslateScale.m31 == 9 && mxTranslateScale.m32 == 16 &&
      mxScaleTranslate.m30 == 2 && mxScaleTranslate.m31 == 3 && mxScaleTranslate.m32 == 4,
      "matrix multiplication order");
var mxScaled = mxProbe * 2f;
close_matrix(2f * mxProbe, mxScaled, "scalar multiplication");
check(mxScaled.m01 == 4f && mxScaled.m33 == 32f, "scalar fields");
check(mxProbe == new matrix_4x4(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16) &&
      mxProbe.GetHashCode() == new matrix_4x4(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16).GetHashCode() &&
      mxProbe != mxScale, "matrix equality/hash");
var mxNaN = mxIdentity;
mxNaN.m00 = float.NaN;
var mxNaNCopy = mxNaN;
check(mxNaN == mxNaNCopy && mxNaN.GetHashCode() == mxNaNCopy.GetHashCode() && !mxNaN.is_finite, "matrix NaN equality");
check(MathF.Abs(mxIdentity[0, 0] - mxIdentity.m00) == 0f, "identity indexer");
check(matrix_4x4.approximately_equal(mxIdentity, mxIdentity) &&
      matrix_4x4.approximately_equal(new matrix_4x4(1.0000001f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1), mxIdentity) &&
      !matrix_4x4.approximately_equal(mxIdentity, mxScale, 1), "matrix approximate equality");
var mxPrecisionRejected = false;
try { _ = matrix_4x4.approximately_equal(mxIdentity, mxIdentity, -1); }
catch (ArgumentOutOfRangeException) { mxPrecisionRejected = true; }
check(mxPrecisionRejected, "matrix negative precision");

// Spatial transforms and transform_value integration.
var mxPoint = mxTranslate.transform_point(new vector_3(0, 0, 0));
var mxVector = mxTranslate.transform_vector(new vector_3(0, 0, 0));
close(mxPoint, new vector_3(2, 3, 4), "translate point");
close(mxVector, vector_3.zero, "translate vector ignores translation");
close4(mxTranslate.transform(new vector_4(1, 0, 0, 1)), new vector_4(3, 3, 4, 1), "homogeneous point");
close4(mxTranslate.transform(new vector_4(1, 0, 0, 0)), new vector_4(1, 0, 0, 0), "homogeneous vector");
var mxPerspectiveLike = mxIdentity;
mxPerspectiveLike.m03 = 2f;
mxPerspectiveLike.m30 = 1f;
close(mxPerspectiveLike.transform_point(vector_3.zero), new vector_3(1, 0, 0),
      "transform_point has no implicit divide");
close4(mxPerspectiveLike.transform(new vector_4(1, 0, 0, 1)), new vector_4(2, 0, 0, 3),
       "full homogeneous transform");
var mxYaw = quaternion.angle_axis(90, vector_3.up);
close(matrix_4x4.rotate(mxYaw).transform_vector(vector_3.forward), vector_3.left, "rotate vector");
close(mxScale.transform_point(new vector_3(1, 2, 3)), new vector_3(2, 6, 12), "nonuniform scale point");
close(mxScale.transform_vector(new vector_3(1, 2, 3)), new vector_3(2, 6, 12), "scale vector");
close(mxScale.transform_vector(new vector_3(1, 2, 0)), new vector_3(2, 6, 0), "scale vector z");
var mxNegScale = matrix_4x4.scale(new vector_3(-1, 2, -3));
close(mxNegScale.transform_point(new vector_3(1, 2, 3)), new vector_3(-1, 4, -9), "negative scale");
close(mxNegScale.transform_vector(new vector_3(1, 2, 3)), new vector_3(-1, 4, -9), "negative scale vector");

var mxAngles = new vector_3(10, 20, 30);
var mxPosition = new vector_3(1, 2, 3);
var mxPoseScale = new vector_3(2, 3, 4);
var mxRotation = quaternion.euler(mxAngles);
var mxTrs = matrix_4x4.trs(mxPosition, mxRotation, mxPoseScale);
close_matrix(mxTrs, matrix_4x4.scale(mxPoseScale) * matrix_4x4.rotate(mxRotation) *
             matrix_4x4.translate(mxPosition),
             "trs order", 5e-5f);
var mxTransformPose = new transform_value { position = mxPosition, rotation_degrees = mxAngles, scale = mxPoseScale };
close_matrix(mxTransformPose.matrix, mxTrs, "transform_value matrix", 5e-5f);
var mxPointValue = new vector_3(3, -2, 5);
close_vector(mxTransformPose.transform_point(mxPointValue), mxTrs.transform_point(mxPointValue),
             "transform_value point matches matrix", 2e-5f);
close4(mxTrs.transform(new vector_4(mxPointValue.x, mxPointValue.y, mxPointValue.z, 1)),
       new vector_4(mxTransformPose.transform_point(mxPointValue).x,
                    mxTransformPose.transform_point(mxPointValue).y,
                    mxTransformPose.transform_point(mxPointValue).z, 1),
       "matrix homogeneous point");
var mxDelta = new vector_3(7, -4, 2);
close_vector(mxTransformPose.transform_direction(mxDelta), matrix_4x4.rotate(mxRotation).transform_vector(mxDelta),
             "direction rotation matches matrix rotation", 2e-5f);
var mxParent = matrix_4x4.translate(new vector_3(10, 0, 0));
var mxChild = matrix_4x4.translate(new vector_3(1, 2, 3));
var mxWorld = mxChild * mxParent;
close_vector(mxWorld.transform_point(vector_3.zero), mxParent.transform_point(mxChild.transform_point(vector_3.zero)),
             "parent-child world order", 2e-5f);
close_vector(mxWorld.transform_point(vector_3.zero), new vector_3(11, 2, 3), "world translation composition", 2e-5f);

// Decomposition contract: identity, single components, scales, shear/perspective rejections.
check(mxIdentity.try_decompose(out var mxDecompPosition, out var mxDecompRotation, out var mxDecompScale),
      "identity decompose");
close(mxDecompPosition, vector_3.zero, "identity position");
near(quaternion.angle(mxDecompRotation, quaternion.identity), 0, "identity rotation");
check(mxDecompScale == vector_3.one, "identity scale");
check(matrix_4x4.translate(new vector_3(4, 5, 6)).try_decompose(out var mxTP, out var mxTR, out var mxTS),
      "translation decompose");
close(mxTP, new vector_3(4, 5, 6), "translation position");
near(quaternion.angle(mxTR, quaternion.identity), 0, "translation rotation");
check(mxTS == vector_3.one, "translation scale");
var mxRotateMatrix = matrix_4x4.rotate(mxYaw);
check(mxRotateMatrix.try_decompose(out _, out var mxRR, out _), "rotation decompose");
near(quaternion.angle(mxRR, mxYaw), 0, "rotation round trip");
foreach (var mxCaseScale in new[] {
             new vector_3(2, 2, 2), new vector_3(2, 3, 4), new vector_3(-2, 3, 4),
             new vector_3(-2, -3, 4), new vector_3(1e-8f, 2e-8f, 3e-8f)
         }) {
    var mxCase = matrix_4x4.trs(new vector_3(-3, 7, 11), mxRotation, mxCaseScale);
    var mxCaseDecomposed = mxCase.try_decompose(out var mxCasePosition, out var mxCaseRotation,
                                                out var mxCaseScaleResult);
    check(mxCaseDecomposed,
          $"scale decompose {mxCaseScale.x}/{mxCaseScale.y}/{mxCaseScale.z}");
    close_matrix(matrix_4x4.trs(mxCasePosition, mxCaseRotation, mxCaseScaleResult), mxCase,
                 "scale recompose", 5e-4f);
}
var mxShear = mxIdentity;
mxShear.m01 = 0.5f;
check(!mxShear.try_decompose(out var mxShearPosition, out var mxShearRotation, out var mxShearScale),
      "shear rejected");
check(mxShearPosition == vector_3.zero && mxShearRotation.x == 0 && mxShearRotation.y == 0 &&
      mxShearRotation.z == 0 && mxShearRotation.w == 0 && mxShearScale == vector_3.zero,
      "shear failure outputs default");
check(mxShear.try_inverse(out var mxShearInverse), "shear invertible");
close_matrix(mxShear * mxShearInverse, mxIdentity, "shear inverse product", 2e-4f);
var mxShearHuge = matrix_4x4.translate(new vector_3(1e30f, -2e30f, 3e30f)) * mxShear;
check(!mxShearHuge.try_decompose(out _, out _, out _), "shear not masked by huge translation");
var mxPerspective = mxIdentity;
mxPerspective.m03 = 0.25f;
check(!mxPerspective.try_decompose(out _, out _, out _), "perspective rejected");
var mxNonAffine = mxIdentity;
mxNonAffine.m33 = 2f;
check(!mxNonAffine.try_decompose(out _, out _, out _), "non-affine m33 rejected");
var mxDegenerateZero = mxZero;
check(!mxDegenerateZero.try_inverse(out var mxZeroInverse) && mxZeroInverse == mxZero &&
      !mxDegenerateZero.try_decompose(out _, out _, out _), "zero matrix rejected");
var mxDegenerateScale = matrix_4x4.scale(new vector_3(1, 0, 1));
check(!mxDegenerateScale.try_inverse(out var mxDegenerateInverse) && mxDegenerateInverse == mxZero &&
      !mxDegenerateScale.try_decompose(out _, out _, out _), "zero scale rejected");
var mxNaNMatrix = mxIdentity;
mxNaNMatrix.m01 = float.NaN;
var mxInvalidInverse = new matrix_4x4(9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9);
check(!mxNaNMatrix.is_finite && !mxNaNMatrix.try_inverse(out mxInvalidInverse) &&
      mxInvalidInverse == mxZero && !mxNaNMatrix.try_decompose(out _, out _, out _), "NaN rejected");
var mxInfinityMatrix = mxIdentity;
mxInfinityMatrix.m30 = float.PositiveInfinity;
check(!mxInfinityMatrix.is_finite && !mxInfinityMatrix.try_inverse(out mxInvalidInverse) &&
      mxInvalidInverse == mxZero && !mxInfinityMatrix.try_decompose(out _, out _, out _), "Infinity rejected");
var mxNegInfinityMatrix = mxIdentity;
mxNegInfinityMatrix.m22 = float.NegativeInfinity;
check(!mxNegInfinityMatrix.is_finite && !mxNegInfinityMatrix.try_inverse(out mxInvalidInverse) &&
      mxInvalidInverse == mxZero && !mxNegInfinityMatrix.try_decompose(out _, out _, out _),
      "negative Infinity rejected");

var mxTiny = matrix_4x4.scale(new vector_3(1e-20f, -2e-20f, 3e-20f));
check(mxTiny.try_inverse(out var mxTinyInverse) && mxTinyInverse.is_finite, "tiny scale inverse");
close_matrix(mxTiny * mxTinyInverse, mxIdentity, "tiny inverse left product", 2e-3f);
close_matrix(mxTinyInverse * mxTiny, mxIdentity, "tiny inverse right product", 2e-3f);
var mxNearSingular = matrix_4x4.scale(new vector_3(1, 1, 1e-8f));
check(mxNearSingular.try_inverse(out var mxNearInverse) && mxNearInverse.is_finite, "near-singular inverse");
close_matrix(mxNearSingular * mxNearInverse, mxIdentity, "near-singular product", 2e-3f);
var mxHuge = matrix_4x4.translate(new vector_3(1e30f, -2e30f, 3e30f));
check(mxHuge.try_inverse(out var mxHugeInverse) && mxHugeInverse.is_finite, "huge translation inverse");
close_matrix(mxHuge * mxHugeInverse, mxIdentity, "huge inverse product", 2e-3f);
check(mxHuge.try_decompose(out var mxHugePosition, out var mxHugeRotation, out var mxHugeScale),
      "huge translation decompose");
near(mxHugePosition.x, 1e30f, "huge translation x");
near(mxHugePosition.y, -2e30f, "huge translation y");
near(mxHugePosition.z, 3e30f, "huge translation z");
near(quaternion.angle(mxHugeRotation, quaternion.identity), 0, "huge translation rotation");
check(mxHugeScale == vector_3.one, "huge translation scale");

// R1 review regression: singular matrix with linearly dependent rows, plus random dependent rows/columns.
var mxR1Singular = new matrix_4x4(
    86, 12, 54, 0,
    92, 96, 85, 0,
    178, 108, 139, 0,
    0, 0, 0, 1);
var mxR1Inverse = mxIdentity;
check(!mxR1Singular.try_inverse(out mxR1Inverse) && mxR1Inverse == mxZero,
      "R1 known singular matrix must fail with default output");
var mxNumericallyUnusable = matrix_4x4.scale(new vector_3(1f, 1f, float.Epsilon));
var mxUnusableInverse = mxIdentity;
check(!mxNumericallyUnusable.try_inverse(out mxUnusableInverse) && mxUnusableInverse == mxZero,
      "numerically unusable inverse must fail with default output");
var mxDuplicateRow = mxIdentity;
mxDuplicateRow.m10 = mxDuplicateRow.m00; mxDuplicateRow.m11 = mxDuplicateRow.m01;
mxDuplicateRow.m12 = mxDuplicateRow.m02; mxDuplicateRow.m13 = mxDuplicateRow.m03;
check(!mxDuplicateRow.try_inverse(out var mxRejectedInverse) && mxRejectedInverse == mxZero,
      "duplicate row inverse");
var mxProportionalRow = mxIdentity;
mxProportionalRow.m20 = 2f * mxProportionalRow.m00; mxProportionalRow.m21 = 2f * mxProportionalRow.m01;
mxProportionalRow.m22 = 2f * mxProportionalRow.m02; mxProportionalRow.m23 = 2f * mxProportionalRow.m03;
check(!mxProportionalRow.try_inverse(out mxRejectedInverse) && mxRejectedInverse == mxZero,
      "proportional row inverse");
var mxDuplicateColumn = mxIdentity;
mxDuplicateColumn.m01 = mxDuplicateColumn.m00; mxDuplicateColumn.m11 = mxDuplicateColumn.m10;
mxDuplicateColumn.m21 = mxDuplicateColumn.m20; mxDuplicateColumn.m31 = mxDuplicateColumn.m30;
check(!mxDuplicateColumn.try_inverse(out mxRejectedInverse) && mxRejectedInverse == mxZero,
      "duplicate column inverse");
var mxProportionalColumn = mxIdentity;
mxProportionalColumn.m03 = 2f * mxProportionalColumn.m00; mxProportionalColumn.m13 = 2f * mxProportionalColumn.m10;
mxProportionalColumn.m23 = 2f * mxProportionalColumn.m20; mxProportionalColumn.m33 = 2f * mxProportionalColumn.m30;
check(!mxProportionalColumn.try_inverse(out mxRejectedInverse) && mxRejectedInverse == mxZero,
      "proportional column inverse");
var mxDependentRandom = new Random(731);
for (var mxDependentIndex = 0; mxDependentIndex < 240; ++mxDependentIndex) {
    var mxDependent = new matrix_4x4(
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10),
        mxDependentRandom.Next(-9, 10), mxDependentRandom.Next(-9, 10));
    var mode = mxDependentIndex % 6;
    var destination = 1 + mxDependentIndex % 3;
    var source = (destination + 1) % 4;
    if (mode < 3) {
        var factor = mode == 0 ? 1f : mode == 1 ? 2f : -0.5f;
        for (var column = 0; column < 4; ++column) {
            mxDependent[destination, column] = factor * mxDependent[source, column];
        }
        if (mode == 2) {
            var second = (destination + 2) % 4;
            for (var column = 0; column < 4; ++column) {
                mxDependent[destination, column] += mxDependent[second, column];
            }
        }
    } else {
        var factor = mode == 3 ? 1f : mode == 4 ? 2f : -0.5f;
        for (var row = 0; row < 4; ++row) {
            mxDependent[row, destination] = factor * mxDependent[row, source];
        }
        if (mode == 5) {
            var second = (destination + 2) % 4;
            for (var row = 0; row < 4; ++row) {
                mxDependent[row, destination] += mxDependent[row, second];
            }
        }
    }
    mxRejectedInverse = mxIdentity;
    check(!mxDependent.try_inverse(out mxRejectedInverse) && mxRejectedInverse == mxZero,
          $"random dependent inverse {mxDependentIndex}");
}

// R2 review regression: huge axis scale must not hide shear on a small axis.
var mxR2Shear = mxIdentity;
mxR2Shear.m00 = 1_000_000f;
mxR2Shear.m12 = 1f;
var mxR2Position = new vector_3(9, 9, 9);
var mxR2Rotation = new quaternion(0.1f, 0.2f, 0.3f, 0.4f);
var mxR2Scale = new vector_3(9, 9, 9);
check(!mxR2Shear.try_decompose(out mxR2Position, out mxR2Rotation, out mxR2Scale) &&
      mxR2Position == vector_3.zero && mxR2Rotation.x == 0 && mxR2Rotation.y == 0 &&
      mxR2Rotation.z == 0 && mxR2Rotation.w == 0 && mxR2Scale == vector_3.zero,
      "R2 huge-scale small-axis shear must fail with default output");
for (var mxAxis = 0; mxAxis < 3; ++mxAxis) {
    var mxHugeAxis = mxIdentity;
    mxHugeAxis[mxAxis, mxAxis] = 1_000_000f;
    check(mxHugeAxis.try_decompose(out var mxAxisPosition, out var mxAxisRotation, out var mxAxisScale),
          $"huge axis scale {mxAxis} decompose");
    close_matrix_scaled(matrix_4x4.trs(mxAxisPosition, mxAxisRotation, mxAxisScale), mxHugeAxis,
                        "huge axis recompose", 5e-4f);
    var mxHugeAxisShear = mxHugeAxis;
    if (mxAxis == 0) { mxHugeAxisShear.m12 = 1f; }
    else if (mxAxis == 1) { mxHugeAxisShear.m20 = 1f; }
    else { mxHugeAxisShear.m01 = 1f; }
    check(!mxHugeAxisShear.try_decompose(out _, out _, out _), $"huge axis {mxAxis} shear rejected");
}
var mxR2HugeTranslation = mxR2Shear;
mxR2HugeTranslation.m30 = 1e30f;
mxR2HugeTranslation.m31 = -2e30f;
mxR2HugeTranslation.m32 = 3e30f;
check(!mxR2HugeTranslation.try_decompose(out _, out _, out _),
      "R2 shear under huge translation rejected");
var mxMagnitudeRandom = new Random(91457);
for (var mxMagnitudeIndex = 0; mxMagnitudeIndex < 5000; ++mxMagnitudeIndex) {
    var mxMagnitudePosition = new vector_3(
        (float)(mxMagnitudeRandom.NextDouble() * 2e6 - 1e6),
        (float)(mxMagnitudeRandom.NextDouble() * 2e6 - 1e6),
        (float)(mxMagnitudeRandom.NextDouble() * 2e6 - 1e6));
    var mxMagnitudeAngles = new vector_3(
        (float)(mxMagnitudeRandom.NextDouble() * 360 - 180),
        (float)(mxMagnitudeRandom.NextDouble() * 360 - 180),
        (float)(mxMagnitudeRandom.NextDouble() * 360 - 180));
    vector_3 random_scale() {
        float exponent = mxMagnitudeRandom.Next(-4, 5) + mxMagnitudeRandom.NextSingle();
        float magnitude = MathF.Pow(10f, exponent);
        return new vector_3(
            (mxMagnitudeRandom.Next(2) == 0 ? -1f : 1f) * magnitude,
            (mxMagnitudeRandom.Next(2) == 0 ? -1f : 1f) * magnitude * (0.25f + mxMagnitudeRandom.NextSingle() * 3f),
            (mxMagnitudeRandom.Next(2) == 0 ? -1f : 1f) * magnitude * (0.25f + mxMagnitudeRandom.NextSingle() * 3f));
    }
    var mxMagnitudeScale = random_scale();
    var mxMagnitudeRotation = quaternion.euler(mxMagnitudeAngles);
    var mxMagnitudeMatrix = matrix_4x4.trs(mxMagnitudePosition, mxMagnitudeRotation, mxMagnitudeScale);
    check(mxMagnitudeMatrix.try_decompose(out var mxMagnitudePositionResult,
                                          out var mxMagnitudeRotationResult,
                                          out var mxMagnitudeScaleResult),
          "different magnitude decompose");
    close_matrix_scaled(matrix_4x4.trs(mxMagnitudePositionResult, mxMagnitudeRotationResult,
                                       mxMagnitudeScaleResult), mxMagnitudeMatrix,
                        "different magnitude recompose", 5e-3f);
}

// Fixed-seed random TRS round trips and inverse checks.
var mxRandom = new Random(20261217);
for (var mxIndex = 0; mxIndex < 10000; ++mxIndex) {
    var mxRandomPosition = new vector_3(
        (float)(mxRandom.NextDouble() * 200.0 - 100.0),
        (float)(mxRandom.NextDouble() * 200.0 - 100.0),
        (float)(mxRandom.NextDouble() * 200.0 - 100.0));
    var mxRandomAngles = new vector_3(
        (float)(mxRandom.NextDouble() * 360.0 - 180.0),
        (float)(mxRandom.NextDouble() * 360.0 - 180.0),
        (float)(mxRandom.NextDouble() * 360.0 - 180.0));
    var mxRandomScale = new vector_3(
        (mxRandom.Next(2) == 0 ? -1f : 1f) * (0.1f + mxRandom.NextSingle() * 4.9f),
        (mxRandom.Next(2) == 0 ? -1f : 1f) * (0.1f + mxRandom.NextSingle() * 4.9f),
        (mxRandom.Next(2) == 0 ? -1f : 1f) * (0.1f + mxRandom.NextSingle() * 4.9f));
    var mxRandomRotation = quaternion.euler(mxRandomAngles);
    var mxRandomMatrix = matrix_4x4.trs(mxRandomPosition, mxRandomRotation, mxRandomScale);
    check(mxRandomMatrix.try_decompose(out var mxRandomPositionResult, out var mxRandomRotationResult,
                                       out var mxRandomScaleResult), "random decompose");
    var mxRandomRebuilt = matrix_4x4.trs(mxRandomPositionResult, mxRandomRotationResult, mxRandomScaleResult);
    close_matrix(mxRandomRebuilt, mxRandomMatrix, "random recompose", 5e-4f);
    var mxRandomPose = new transform_value {
        position = mxRandomPosition, rotation_degrees = mxRandomAngles, scale = mxRandomScale
    };
    close_matrix(mxRandomPose.matrix, mxRandomMatrix, "random transform_value matrix", 5e-4f);
    var mxRandomPoint = new vector_3(
        (float)(mxRandom.NextDouble() * 40.0 - 20.0),
        (float)(mxRandom.NextDouble() * 40.0 - 20.0),
        (float)(mxRandom.NextDouble() * 40.0 - 20.0));
    close_vector(mxRandomPose.transform_point(mxRandomPoint), mxRandomMatrix.transform_point(mxRandomPoint),
                 "random point transform", 2e-3f);
    check(mxRandomMatrix.try_inverse(out var mxRandomInverse), "random inverse");
    close_matrix(mxRandomMatrix * mxRandomInverse, mxIdentity, "random M*inverse", 2e-3f);
    close_matrix(mxRandomInverse * mxRandomMatrix, mxIdentity, "random inverse*M", 2e-3f);
}

Console.WriteLine("Managed math passed, including 4096 compound rotations, matrix operations and 10000 matrix TRS round trips.");
