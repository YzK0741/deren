using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace deren {
    /// <summary>
    /// Row-vector 4x4 matrix. Linear rows are stored at m00..m22, translation at m30..m32
    /// (System.Numerics M41..M43). Angles are degrees and rotation follows quaternion.euler's
    /// local Z, then X, then Y order. Local matrices compose as scale * rotation * translation and
    /// world matrices as local * parent. Field-to-M11..M44 mapping and the flat 16-float storage
    /// match System.Numerics.Matrix4x4; that storage is also byte-compatible with a GLM
    /// column-vector mat4 for the same transform (GLM stores columns, Deren's equivalent
    /// row-vector matrix stores its transpose-equivalent rows). Deren's multiplication semantics
    /// remain row-vector; do not reinterpret it as GLM's column-vector API.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct matrix_4x4 : IEquatable<matrix_4x4> {
        public float m00, m01, m02, m03;
        public float m10, m11, m12, m13;
        public float m20, m21, m22, m23;
        public float m30, m31, m32, m33;

        public matrix_4x4(
            float m00, float m01, float m02, float m03,
            float m10, float m11, float m12, float m13,
            float m20, float m21, float m22, float m23,
            float m30, float m31, float m32, float m33) {
            this.m00 = m00; this.m01 = m01; this.m02 = m02; this.m03 = m03;
            this.m10 = m10; this.m11 = m11; this.m12 = m12; this.m13 = m13;
            this.m20 = m20; this.m21 = m21; this.m22 = m22; this.m23 = m23;
            this.m30 = m30; this.m31 = m31; this.m32 = m32; this.m33 = m33;
        }

        internal readonly Matrix4x4 native {
            [MethodImpl(MethodImplOptions.AggressiveInlining)]
            get => new(m00, m01, m02, m03, m10, m11, m12, m13,
                       m20, m21, m22, m23, m30, m31, m32, m33);
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        internal static matrix_4x4 from(Matrix4x4 value) => new(
            value.M11, value.M12, value.M13, value.M14,
            value.M21, value.M22, value.M23, value.M24,
            value.M31, value.M32, value.M33, value.M34,
            value.M41, value.M42, value.M43, value.M44);

        public static matrix_4x4 identity => new(
            1, 0, 0, 0,
            0, 1, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1);

        public static matrix_4x4 zero => default;

        public readonly matrix_4x4 transposed => new(
            m00, m10, m20, m30,
            m01, m11, m21, m31,
            m02, m12, m22, m32,
            m03, m13, m23, m33);

        public readonly float determinant => native.GetDeterminant();

        public readonly bool is_identity => this == identity;

        public readonly bool is_finite =>
            float.IsFinite(m00) && float.IsFinite(m01) && float.IsFinite(m02) && float.IsFinite(m03) &&
            float.IsFinite(m10) && float.IsFinite(m11) && float.IsFinite(m12) && float.IsFinite(m13) &&
            float.IsFinite(m20) && float.IsFinite(m21) && float.IsFinite(m22) && float.IsFinite(m23) &&
            float.IsFinite(m30) && float.IsFinite(m31) && float.IsFinite(m32) && float.IsFinite(m33);

        public float this[int row, int column] {
            readonly get {
                if ((uint)row >= 4) { throw new ArgumentOutOfRangeException(nameof(row)); }
                if ((uint)column >= 4) { throw new ArgumentOutOfRangeException(nameof(column)); }
                return row switch {
                    0 => column switch { 0 => m00, 1 => m01, 2 => m02, _ => m03 },
                    1 => column switch { 0 => m10, 1 => m11, 2 => m12, _ => m13 },
                    2 => column switch { 0 => m20, 1 => m21, 2 => m22, _ => m23 },
                    _ => column switch { 0 => m30, 1 => m31, 2 => m32, _ => m33 }
                };
            }
            set {
                if ((uint)row >= 4) { throw new ArgumentOutOfRangeException(nameof(row)); }
                if ((uint)column >= 4) { throw new ArgumentOutOfRangeException(nameof(column)); }
                switch (row) {
                    case 0:
                        switch (column) { case 0: m00 = value; break; case 1: m01 = value; break; case 2: m02 = value; break; default: m03 = value; break; }
                        break;
                    case 1:
                        switch (column) { case 0: m10 = value; break; case 1: m11 = value; break; case 2: m12 = value; break; default: m13 = value; break; }
                        break;
                    case 2:
                        switch (column) { case 0: m20 = value; break; case 1: m21 = value; break; case 2: m22 = value; break; default: m23 = value; break; }
                        break;
                    default:
                        switch (column) { case 0: m30 = value; break; case 1: m31 = value; break; case 2: m32 = value; break; default: m33 = value; break; }
                        break;
                }
            }
        }

        public readonly vector_4 get_row(int index) {
            if ((uint)index >= 4) { throw new ArgumentOutOfRangeException(nameof(index)); }
            return index switch {
                0 => new vector_4(m00, m01, m02, m03),
                1 => new vector_4(m10, m11, m12, m13),
                2 => new vector_4(m20, m21, m22, m23),
                _ => new vector_4(m30, m31, m32, m33)
            };
        }

        public readonly vector_4 get_column(int index) {
            if ((uint)index >= 4) { throw new ArgumentOutOfRangeException(nameof(index)); }
            return index switch {
                0 => new vector_4(m00, m10, m20, m30),
                1 => new vector_4(m01, m11, m21, m31),
                2 => new vector_4(m02, m12, m22, m32),
                _ => new vector_4(m03, m13, m23, m33)
            };
        }

        public static matrix_4x4 translate(vector_3 position) =>
            from(Matrix4x4.CreateTranslation(position.native));

        public static matrix_4x4 rotate(quaternion rotation) =>
            from(Matrix4x4.CreateFromQuaternion(rotation.native_unit));

        public static matrix_4x4 scale(vector_3 scale) =>
            from(Matrix4x4.CreateScale(scale.native));

        public static matrix_4x4 trs(vector_3 position, quaternion rotation, vector_3 scale) =>
            matrix_4x4.scale(scale) * rotate(rotation) * translate(position);

        /// <summary>Transforms a position by the 3x3 linear part and translation; no perspective divide.</summary>
        public readonly vector_3 transform_point(vector_3 point) {
            var result = Vector4.Transform(new Vector4(point.x, point.y, point.z, 1f), native);
            return new vector_3(result.X, result.Y, result.Z);
        }

        /// <summary>Transforms a vector by the 3x3 linear part; translation is not applied.</summary>
        public readonly vector_3 transform_vector(vector_3 vector) =>
            vector_3.from(Vector3.TransformNormal(vector.native, native));

        /// <summary>Applies the full matrix to a homogeneous vector without an implicit divide.</summary>
        public readonly vector_4 transform(vector_4 value) =>
            vector_4.from(Vector4.Transform(value.native, native));

        /// <summary>
        /// Returns true only for a finite matrix whose inverse is finite and both M*inverse and
        /// inverse*M pass a 1e-3 absolute identity residual check. Exact singular/non-finite
        /// inputs fail, and ill-conditioned matrices fail numerically when no usable inverse can
        /// satisfy that bidirectional check. Failure writes default. A double-precision fallback
        /// handles legal tiny-scale inverses that the fast System.Numerics path cannot represent.
        /// </summary>
        public readonly bool try_inverse(out matrix_4x4 inverse) {
            inverse = default;
            if (!is_finite) { return false; }
            if (Matrix4x4.Invert(native, out var fast) && finite(fast)) {
                var candidate = from(fast);
                if (inverse_residual_ok(candidate)) {
                    inverse = candidate;
                    return true;
                }
            }
            return try_inverse_double(out inverse);
        }

        private const float inverse_residual_tolerance = 1e-3f;

        private readonly bool inverse_residual_ok(matrix_4x4 inverse) {
            var left = this * inverse;
            var right = inverse * this;
            if (!left.is_finite || !right.is_finite) { return false; }
            return identity_residual_ok(left) && identity_residual_ok(right);
        }

        private static bool identity_residual_ok(matrix_4x4 value) =>
            MathF.Abs(value.m00 - 1f) <= inverse_residual_tolerance &&
            MathF.Abs(value.m01) <= inverse_residual_tolerance &&
            MathF.Abs(value.m02) <= inverse_residual_tolerance &&
            MathF.Abs(value.m03) <= inverse_residual_tolerance &&
            MathF.Abs(value.m10) <= inverse_residual_tolerance &&
            MathF.Abs(value.m11 - 1f) <= inverse_residual_tolerance &&
            MathF.Abs(value.m12) <= inverse_residual_tolerance &&
            MathF.Abs(value.m13) <= inverse_residual_tolerance &&
            MathF.Abs(value.m20) <= inverse_residual_tolerance &&
            MathF.Abs(value.m21) <= inverse_residual_tolerance &&
            MathF.Abs(value.m22 - 1f) <= inverse_residual_tolerance &&
            MathF.Abs(value.m23) <= inverse_residual_tolerance &&
            MathF.Abs(value.m30) <= inverse_residual_tolerance &&
            MathF.Abs(value.m31) <= inverse_residual_tolerance &&
            MathF.Abs(value.m32) <= inverse_residual_tolerance &&
            MathF.Abs(value.m33 - 1f) <= inverse_residual_tolerance;

        private readonly bool try_inverse_double(out matrix_4x4 inverse) {
            inverse = default;
            Span<double> augmented = stackalloc double[32];
            for (var row = 0; row < 4; ++row) {
                for (var column = 0; column < 8; ++column) {
                    augmented[row * 8 + column] = column < 4
                        ? this[row, column]
                        : (column - 4 == row ? 1.0 : 0.0);
                }
            }
            for (var column = 0; column < 4; ++column) {
                var pivot = column;
                var best = Math.Abs(augmented[pivot * 8 + column]);
                for (var row = column + 1; row < 4; ++row) {
                    var candidate = Math.Abs(augmented[row * 8 + column]);
                    if (candidate > best) { best = candidate; pivot = row; }
                }
                if (best == 0.0 || !double.IsFinite(best)) { return false; }
                if (pivot != column) {
                    for (var j = 0; j < 8; ++j) {
                        var temporary = augmented[column * 8 + j];
                        augmented[column * 8 + j] = augmented[pivot * 8 + j];
                        augmented[pivot * 8 + j] = temporary;
                    }
                }
                var divisor = augmented[column * 8 + column];
                for (var j = 0; j < 8; ++j) { augmented[column * 8 + j] /= divisor; }
                for (var row = 0; row < 4; ++row) {
                    if (row == column) { continue; }
                    var factor = augmented[row * 8 + column];
                    if (factor == 0.0) { continue; }
                    for (var j = 0; j < 8; ++j) {
                        augmented[row * 8 + j] -= factor * augmented[column * 8 + j];
                    }
                }
            }
            var result = new matrix_4x4();
            for (var row = 0; row < 4; ++row) {
                for (var column = 0; column < 4; ++column) {
                    var value = augmented[row * 8 + 4 + column];
                    var converted = (float)value;
                    if (!float.IsFinite(converted)) { return false; }
                    result[row, column] = converted;
                }
            }
            if (!result.is_finite || !inverse_residual_ok(result)) { return false; }
            inverse = result;
            return true;
        }

        private const double decompose_relative_tolerance = 1e-4;
        private const double decompose_absolute_floor = 1e-30;
        private const double decompose_orthogonality_tolerance = 1e-4;

        /// <summary>
        /// Decomposes an affine TRS matrix. The matrix must be finite with zero perspective column
        /// and exact 1 at m33. Linear rows must be mutually orthogonal after normalization (the
        /// normalized basis check rejects shear even beside a huge axis scale). The reconstructed
        /// scale * rotation * translation matrix is then checked separately per linear axis/row and
        /// for translation, using 1e-4 relative tolerance plus a tiny absolute floor. A zero scale
        /// component is degenerate and fails; failure writes default.
        /// </summary>
        public readonly bool try_decompose(out vector_3 position, out quaternion rotation, out vector_3 scale) {
            position = default;
            rotation = default;
            scale = default;
            if (!is_finite || m03 != 0f || m13 != 0f || m23 != 0f || m33 != 1f) { return false; }
            if (!linear_basis_is_orthogonal()) { return false; }
            if (try_decompose_fast(out position, out rotation, out scale)) { return true; }
            position = default;
            rotation = default;
            scale = default;
            return try_decompose_double(out position, out rotation, out scale);
        }

        /// <summary>
        /// A TRS linear part has orthogonal rows (scale_i * rotation row_i). Normalized basis
        /// orthogonality rejects shear even when a huge axis scale would make a global tolerance
        /// hide the error on a small axis.
        /// </summary>
        private readonly bool linear_basis_is_orthogonal() {
            var x0 = (double)m00; var x1 = (double)m01; var x2 = (double)m02;
            var y0 = (double)m10; var y1 = (double)m11; var y2 = (double)m12;
            var z0 = (double)m20; var z1 = (double)m21; var z2 = (double)m22;
            var nx = Math.Sqrt(x0 * x0 + x1 * x1 + x2 * x2);
            var ny = Math.Sqrt(y0 * y0 + y1 * y1 + y2 * y2);
            var nz = Math.Sqrt(z0 * z0 + z1 * z1 + z2 * z2);
            if (!(nx > 0.0) || !(ny > 0.0) || !(nz > 0.0) ||
                !double.IsFinite(nx) || !double.IsFinite(ny) || !double.IsFinite(nz)) {
                return false;
            }
            var dotxy = (x0 * y0 + x1 * y1 + x2 * y2) / (nx * ny);
            var dotxz = (x0 * z0 + x1 * z1 + x2 * z2) / (nx * nz);
            var dotyz = (y0 * z0 + y1 * z1 + y2 * z2) / (ny * nz);
            return Math.Abs(dotxy) <= decompose_orthogonality_tolerance &&
                   Math.Abs(dotxz) <= decompose_orthogonality_tolerance &&
                   Math.Abs(dotyz) <= decompose_orthogonality_tolerance;
        }

        private readonly bool try_decompose_fast(out vector_3 position, out quaternion rotation, out vector_3 scale) {
            position = default;
            rotation = default;
            scale = default;
            if (!is_finite || m03 != 0f || m13 != 0f || m23 != 0f || m33 != 1f) { return false; }
            if (!Matrix4x4.Decompose(native, out var decomposed_scale, out var decomposed_rotation,
                                     out var decomposed_translation)) {
                return false;
            }
            if (decomposed_scale.X == 0f || decomposed_scale.Y == 0f || decomposed_scale.Z == 0f) { return false; }
            var scale_value = new vector_3(decomposed_scale.X, decomposed_scale.Y, decomposed_scale.Z);
            var rotation_value = new quaternion(decomposed_rotation.X, decomposed_rotation.Y, decomposed_rotation.Z,
                                                decomposed_rotation.W).normalized;
            var position_value = new vector_3(decomposed_translation.X, decomposed_translation.Y,
                                              decomposed_translation.Z);
            var rebuilt = trs(position_value, rotation_value, scale_value);
            if (!rebuilt.is_finite || !matches_decomposition(rebuilt)) { return false; }
            position = position_value;
            rotation = rotation_value;
            scale = scale_value;
            return true;
        }

        private readonly bool matches_decomposition(matrix_4x4 rebuilt) {
            // Per-axis (row) tolerance: a huge X scale must not hide shear on the small Y/Z row.
            var x_scale = Math.Sqrt((double)m00 * m00 + (double)m01 * m01 + (double)m02 * m02);
            var y_scale = Math.Sqrt((double)m10 * m10 + (double)m11 * m11 + (double)m12 * m12);
            var z_scale = Math.Sqrt((double)m20 * m20 + (double)m21 * m21 + (double)m22 * m22);
            var x_tolerance = decompose_relative_tolerance * x_scale + decompose_absolute_floor;
            var y_tolerance = decompose_relative_tolerance * y_scale + decompose_absolute_floor;
            var z_tolerance = decompose_relative_tolerance * z_scale + decompose_absolute_floor;
            if (Math.Abs((double)m00 - rebuilt.m00) > x_tolerance ||
                Math.Abs((double)m01 - rebuilt.m01) > x_tolerance ||
                Math.Abs((double)m02 - rebuilt.m02) > x_tolerance ||
                Math.Abs((double)m10 - rebuilt.m10) > y_tolerance ||
                Math.Abs((double)m11 - rebuilt.m11) > y_tolerance ||
                Math.Abs((double)m12 - rebuilt.m12) > y_tolerance ||
                Math.Abs((double)m20 - rebuilt.m20) > z_tolerance ||
                Math.Abs((double)m21 - rebuilt.m21) > z_tolerance ||
                Math.Abs((double)m22 - rebuilt.m22) > z_tolerance) {
                return false;
            }
            var translation_magnitude = Math.Max(Math.Abs((double)m30),
                Math.Max(Math.Abs((double)m31), Math.Abs((double)m32)));
            var translation_tolerance =
                decompose_relative_tolerance * translation_magnitude + decompose_absolute_floor;
            if (Math.Abs((double)m30 - rebuilt.m30) > translation_tolerance ||
                Math.Abs((double)m31 - rebuilt.m31) > translation_tolerance ||
                Math.Abs((double)m32 - rebuilt.m32) > translation_tolerance) {
                return false;
            }
            return true;
        }

        private readonly bool try_decompose_double(out vector_3 position, out quaternion rotation,
                                                   out vector_3 scale) {
            position = default;
            rotation = default;
            scale = default;
            double r0x = m00, r0y = m01, r0z = m02;
            double r1x = m10, r1y = m11, r1z = m12;
            double r2x = m20, r2y = m21, r2z = m22;
            var s0 = Math.Sqrt(r0x * r0x + r0y * r0y + r0z * r0z);
            if (!(s0 > 0.0) || !double.IsFinite(s0)) { return false; }
            var q0x = r0x / s0;
            var q0y = r0y / s0;
            var q0z = r0z / s0;
            var d10 = r1x * q0x + r1y * q0y + r1z * q0z;
            r1x -= d10 * q0x;
            r1y -= d10 * q0y;
            r1z -= d10 * q0z;
            var s1 = Math.Sqrt(r1x * r1x + r1y * r1y + r1z * r1z);
            if (!(s1 > 0.0) || !double.IsFinite(s1)) { return false; }
            var q1x = r1x / s1;
            var q1y = r1y / s1;
            var q1z = r1z / s1;
            var d20 = r2x * q0x + r2y * q0y + r2z * q0z;
            r2x -= d20 * q0x;
            r2y -= d20 * q0y;
            r2z -= d20 * q0z;
            var d21 = r2x * q1x + r2y * q1y + r2z * q1z;
            r2x -= d21 * q1x;
            r2y -= d21 * q1y;
            r2z -= d21 * q1z;
            var s2 = Math.Sqrt(r2x * r2x + r2y * r2y + r2z * r2z);
            if (!(s2 > 0.0) || !double.IsFinite(s2)) { return false; }
            var q2x = r2x / s2;
            var q2y = r2y / s2;
            var q2z = r2z / s2;
            var determinant = q0x * (q1y * q2z - q1z * q2y) -
                              q0y * (q1x * q2z - q1z * q2x) +
                              q0z * (q1x * q2y - q1y * q2x);
            if (!double.IsFinite(determinant)) { return false; }
            if (determinant < 0.0) {
                q0x = -q0x;
                q0y = -q0y;
                q0z = -q0z;
                s0 = -s0;
            }
            var rotation_matrix = new Matrix4x4(
                (float)q0x, (float)q0y, (float)q0z, 0f,
                (float)q1x, (float)q1y, (float)q1z, 0f,
                (float)q2x, (float)q2y, (float)q2z, 0f,
                0f, 0f, 0f, 1f);
            var quaternion_value = Quaternion.CreateFromRotationMatrix(rotation_matrix);
            var rotation_result = new quaternion(quaternion_value.X, quaternion_value.Y,
                                                 quaternion_value.Z, quaternion_value.W).normalized;
            var scale_result = new vector_3((float)s0, (float)s1, (float)s2);
            var position_result = new vector_3(m30, m31, m32);
            var rebuilt = trs(position_result, rotation_result, scale_result);
            if (!rebuilt.is_finite || !matches_decomposition(rebuilt)) { return false; }
            position = position_result;
            rotation = rotation_result;
            scale = scale_result;
            return true;
        }

        private static bool finite(Matrix4x4 value) =>
            float.IsFinite(value.M11) && float.IsFinite(value.M12) && float.IsFinite(value.M13) &&
            float.IsFinite(value.M14) && float.IsFinite(value.M21) && float.IsFinite(value.M22) &&
            float.IsFinite(value.M23) && float.IsFinite(value.M24) && float.IsFinite(value.M31) &&
            float.IsFinite(value.M32) && float.IsFinite(value.M33) && float.IsFinite(value.M34) &&
            float.IsFinite(value.M41) && float.IsFinite(value.M42) && float.IsFinite(value.M43) &&
            float.IsFinite(value.M44);

        public static bool approximately_equal(matrix_4x4 a, matrix_4x4 b, int decimal_places = 6) {
            var tolerance = mathf.zero_tolerance(decimal_places);
            return MathF.Abs(a.m00 - b.m00) <= tolerance && MathF.Abs(a.m01 - b.m01) <= tolerance &&
                   MathF.Abs(a.m02 - b.m02) <= tolerance && MathF.Abs(a.m03 - b.m03) <= tolerance &&
                   MathF.Abs(a.m10 - b.m10) <= tolerance && MathF.Abs(a.m11 - b.m11) <= tolerance &&
                   MathF.Abs(a.m12 - b.m12) <= tolerance && MathF.Abs(a.m13 - b.m13) <= tolerance &&
                   MathF.Abs(a.m20 - b.m20) <= tolerance && MathF.Abs(a.m21 - b.m21) <= tolerance &&
                   MathF.Abs(a.m22 - b.m22) <= tolerance && MathF.Abs(a.m23 - b.m23) <= tolerance &&
                   MathF.Abs(a.m30 - b.m30) <= tolerance && MathF.Abs(a.m31 - b.m31) <= tolerance &&
                   MathF.Abs(a.m32 - b.m32) <= tolerance && MathF.Abs(a.m33 - b.m33) <= tolerance;
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static matrix_4x4 operator +(matrix_4x4 a, matrix_4x4 b) => from(a.native + b.native);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static matrix_4x4 operator -(matrix_4x4 a, matrix_4x4 b) => from(a.native - b.native);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static matrix_4x4 operator *(matrix_4x4 a, matrix_4x4 b) => new(
            a.m00 * b.m00 + a.m01 * b.m10 + a.m02 * b.m20 + a.m03 * b.m30,
            a.m00 * b.m01 + a.m01 * b.m11 + a.m02 * b.m21 + a.m03 * b.m31,
            a.m00 * b.m02 + a.m01 * b.m12 + a.m02 * b.m22 + a.m03 * b.m32,
            a.m00 * b.m03 + a.m01 * b.m13 + a.m02 * b.m23 + a.m03 * b.m33,
            a.m10 * b.m00 + a.m11 * b.m10 + a.m12 * b.m20 + a.m13 * b.m30,
            a.m10 * b.m01 + a.m11 * b.m11 + a.m12 * b.m21 + a.m13 * b.m31,
            a.m10 * b.m02 + a.m11 * b.m12 + a.m12 * b.m22 + a.m13 * b.m32,
            a.m10 * b.m03 + a.m11 * b.m13 + a.m12 * b.m23 + a.m13 * b.m33,
            a.m20 * b.m00 + a.m21 * b.m10 + a.m22 * b.m20 + a.m23 * b.m30,
            a.m20 * b.m01 + a.m21 * b.m11 + a.m22 * b.m21 + a.m23 * b.m31,
            a.m20 * b.m02 + a.m21 * b.m12 + a.m22 * b.m22 + a.m23 * b.m32,
            a.m20 * b.m03 + a.m21 * b.m13 + a.m22 * b.m23 + a.m23 * b.m33,
            a.m30 * b.m00 + a.m31 * b.m10 + a.m32 * b.m20 + a.m33 * b.m30,
            a.m30 * b.m01 + a.m31 * b.m11 + a.m32 * b.m21 + a.m33 * b.m31,
            a.m30 * b.m02 + a.m31 * b.m12 + a.m32 * b.m22 + a.m33 * b.m32,
            a.m30 * b.m03 + a.m31 * b.m13 + a.m32 * b.m23 + a.m33 * b.m33);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static matrix_4x4 operator *(matrix_4x4 a, float scalar) => from(a.native * scalar);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static matrix_4x4 operator *(float scalar, matrix_4x4 a) => from(a.native * scalar);

        public readonly bool Equals(matrix_4x4 other) =>
            m00.Equals(other.m00) && m01.Equals(other.m01) && m02.Equals(other.m02) && m03.Equals(other.m03) &&
            m10.Equals(other.m10) && m11.Equals(other.m11) && m12.Equals(other.m12) && m13.Equals(other.m13) &&
            m20.Equals(other.m20) && m21.Equals(other.m21) && m22.Equals(other.m22) && m23.Equals(other.m23) &&
            m30.Equals(other.m30) && m31.Equals(other.m31) && m32.Equals(other.m32) && m33.Equals(other.m33);

        public override readonly bool Equals(object? obj) => obj is matrix_4x4 other && Equals(other);

        private static int component_hash(float value) =>
            float.IsNaN(value) ? float.NaN.GetHashCode() : value == 0f ? 0 : value.GetHashCode();

        public override readonly int GetHashCode() =>
            HashCode.Combine(
                HashCode.Combine(component_hash(m00), component_hash(m01), component_hash(m02), component_hash(m03),
                                 component_hash(m10), component_hash(m11), component_hash(m12), component_hash(m13)),
                HashCode.Combine(component_hash(m20), component_hash(m21), component_hash(m22), component_hash(m23),
                                 component_hash(m30), component_hash(m31), component_hash(m32), component_hash(m33)));

        /// <summary>Exact component equality using float.Equals, including equal NaN components.</summary>
        public static bool operator ==(matrix_4x4 a, matrix_4x4 b) => a.Equals(b);
        public static bool operator !=(matrix_4x4 a, matrix_4x4 b) => !a.Equals(b);
    }
}
