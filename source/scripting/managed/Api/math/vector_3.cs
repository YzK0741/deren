using System;
using System.Runtime.CompilerServices;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    [StructLayout(LayoutKind.Sequential)]
    public struct vector_3 : IEquatable<vector_3> {
        public float x;
        public float y;
        public float z;

        public vector_3(float x, float y, float z) {
            this.x = x;
            this.y = y;
            this.z = z;
        }

        public static vector_3 zero => default;
        public static vector_3 one => new(1, 1, 1);
        public static vector_3 right => new(1, 0, 0);
        public static vector_3 left => new(-1, 0, 0);
        public static vector_3 up => new(0, 1, 0);
        public static vector_3 down => new(0, -1, 0);
        public static vector_3 back => new(0, 0, 1);
        public static vector_3 forward => new(0, 0, -1);

        internal readonly Vector3 native => new(x, y, z);
        internal static vector_3 from(Vector3 v) => new(v.X, v.Y, v.Z);
        public readonly bool is_finite => float.IsFinite(x) && float.IsFinite(y) && float.IsFinite(z);
        public readonly bool is_zero => this == zero;

        /// <summary>The squared length can exceed the float range even when length is representable.</summary>
        public readonly float length_squared => native.LengthSquared();
        private readonly double length_double => Math.Sqrt(dot_double(this, this));

        public readonly float length {
            [MethodImpl(MethodImplOptions.AggressiveInlining)]
            get {
                float sq = length_squared;
                if (float.IsNormal(sq)) { return MathF.Sqrt(sq); }
                return is_zero ? 0f : (float)length_double;
            }
        }

        public readonly vector_3 normalized {
            get {
                float sq = length_squared;
                if (float.IsNormal(sq)) { return this / MathF.Sqrt(sq); }
                if (is_zero) { return zero; }
                // Keep the reciprocal in double even when the length itself exceeds float.MaxValue.
                return scaled(1.0 / length_double);
            }
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private readonly vector_3 scaled(double factor) => new((float)(x * factor), (float)(y * factor), (float)(z * factor));

        /// <summary>Per-component (L-infinity) test: the largest absolute component must be at most 10^(-decimal_places).</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public readonly bool is_nearly_zero(int decimal_places = 6) {
            float tolerance = mathf.zero_tolerance(decimal_places);
            return MathF.Abs(x) <= tolerance && MathF.Abs(y) <= tolerance && MathF.Abs(z) <= tolerance;
        }

        /// <summary>Returns a copy with each component of magnitude at most 10^(-decimal_places) set to zero.</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public readonly vector_3 to_zero_if_close(int decimal_places = 6) {
            float tolerance = mathf.zero_tolerance(decimal_places);
            return new vector_3(MathF.Abs(x) <= tolerance ? 0f : x,
                                MathF.Abs(y) <= tolerance ? 0f : y,
                                MathF.Abs(z) <= tolerance ? 0f : z);
        }

        /// <summary>Compares absolute differences per component, using the same tolerance as is_nearly_zero.</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public static bool approximately_equal(vector_3 a, vector_3 b, int decimal_places = 6) =>
            (a - b).is_nearly_zero(decimal_places);

        public static vector_3 operator +(vector_3 a, vector_3 b) => from(a.native + b.native);
        public static vector_3 operator -(vector_3 a, vector_3 b) => from(a.native - b.native);
        public static vector_3 operator -(vector_3 v) => from(-v.native);
        public static vector_3 operator *(vector_3 v, float scalar) => from(v.native * scalar);
        public static vector_3 operator *(float scalar, vector_3 v) => v * scalar;
        public static vector_3 operator /(vector_3 v, float scalar) => from(v.native / scalar);
        /// <summary>Component-wise product. Use dot for the scalar product.</summary>
        public static vector_3 operator *(vector_3 a, vector_3 b) => from(a.native * b.native);
        public static vector_3 operator /(vector_3 a, vector_3 b) => from(a.native / b.native);
        public readonly bool Equals(vector_3 other) => x.Equals(other.x) && y.Equals(other.y) && z.Equals(other.z);
        public override readonly bool Equals(object? obj) => obj is vector_3 other && Equals(other);
        public override readonly int GetHashCode() => HashCode.Combine(x, y, z);
        /// <summary>Exact component equality using float.Equals, including equal NaN components.</summary>
        public static bool operator ==(vector_3 a, vector_3 b) => a.Equals(b);
        public static bool operator !=(vector_3 a, vector_3 b) => !a.Equals(b);

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static double dot_double(vector_3 a, vector_3 b) =>
            (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;

        public static float dot(vector_3 a, vector_3 b) => (float)dot_double(a, b);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static (double x, double y, double z) cross_double(vector_3 a, vector_3 b) =>
            ((double)a.y * b.z - (double)a.z * b.y,
             (double)a.z * b.x - (double)a.x * b.z,
             (double)a.x * b.y - (double)a.y * b.x);

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static vector_3 cross(vector_3 a, vector_3 b) {
            var c = cross_double(a, b);
            return new vector_3((float)c.x, (float)c.y, (float)c.z);
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static float distance(vector_3 a, vector_3 b) {
            double dx = (double)b.x - a.x;
            double dy = (double)b.y - a.y;
            double dz = (double)b.z - a.z;
            return (float)Math.Sqrt(dx * dx + dy * dy + dz * dz);
        }

        /// <summary>Unsigned angle in [0, 180] degrees. Only an exactly zero input lacks a direction.</summary>
        public static float angle(vector_3 a, vector_3 b) {
            if (a.is_zero || b.is_zero) { return 0f; }
            var c = cross_double(a, b);
            double cross_length = Math.Sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
            return (float)(Math.Atan2(cross_length, dot_double(a, b)) * (180.0 / Math.PI));
        }

        public static vector_3 min(vector_3 a, vector_3 b) => from(Vector3.Min(a.native, b.native));
        public static vector_3 max(vector_3 a, vector_3 b) => from(Vector3.Max(a.native, b.native));
        /// <summary>Linear interpolation with t clamped to [0, 1].</summary>
        public static vector_3 lerp(vector_3 a, vector_3 b, float t) => from(Vector3.Lerp(a.native, b.native, mathf.clamp01(t)));

        public static vector_3 move_towards(vector_3 current, vector_3 target, float max_delta) {
            if (max_delta <= 0) { return current; }
            // Subtract in double: opposing finite endpoints can have an unrepresentable float delta.
            double dx = (double)target.x - current.x;
            double dy = (double)target.y - current.y;
            double dz = (double)target.z - current.z;
            double size = Math.Sqrt(dx * dx + dy * dy + dz * dz);
            if (size <= max_delta) { return target; }
            double step = max_delta / size;
            return new vector_3((float)(current.x + dx * step),
                                (float)(current.y + dy * step),
                                (float)(current.z + dz * step));
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static vector_3 clamp_magnitude(vector_3 v, float limit) {
            if (limit <= 0) { return zero; }
            // Square in double so even extreme finite limits remain representable.
            double sq = dot_double(v, v);
            return sq > (double)limit * limit ? v.scaled(limit / Math.Sqrt(sq)) : v;
        }

        private static double projection_factor(vector_3 v, vector_3 axis) =>
            axis.is_zero ? 0.0 : dot_double(v, axis) / dot_double(axis, axis);

        /// <summary>Projects onto an arbitrary axis. A zero axis returns zero.</summary>
        public static vector_3 project(vector_3 v, vector_3 axis) => axis.scaled(projection_factor(v, axis));

        // Narrow only after subtraction. Even a representable reflection can have a huge intermediate term.
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private readonly vector_3 subtract_scaled(vector_3 axis, double factor) =>
            new((float)(x - axis.x * factor),
                (float)(y - axis.y * factor),
                (float)(z - axis.z * factor));

        /// <summary>Removes the component along the normal. A zero normal leaves v unchanged.</summary>
        public static vector_3 project_on_plane(vector_3 v, vector_3 normal) =>
            v.subtract_scaled(normal, projection_factor(v, normal));

        /// <summary>Reflects across the plane. A zero normal leaves v unchanged.</summary>
        public static vector_3 reflect(vector_3 v, vector_3 normal) =>
            v.subtract_scaled(normal, 2.0 * projection_factor(v, normal));
    }
}
