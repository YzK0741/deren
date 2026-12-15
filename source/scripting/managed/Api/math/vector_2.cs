using System;
using System.Runtime.CompilerServices;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    [StructLayout(LayoutKind.Sequential)]
    public struct vector_2 : IEquatable<vector_2> {
        public float x;
        public float y;

        public vector_2(float x, float y) {
            this.x = x;
            this.y = y;
        }

        public static vector_2 zero => default;
        public static vector_2 one => new(1, 1);
        public static vector_2 right => new(1, 0);
        public static vector_2 left => new(-1, 0);
        public static vector_2 up => new(0, 1);
        public static vector_2 down => new(0, -1);

        internal readonly Vector2 native => new(x, y);
        internal static vector_2 from(Vector2 v) => new(v.X, v.Y);
        public readonly bool is_finite => float.IsFinite(x) && float.IsFinite(y);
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

        public readonly vector_2 normalized {
            get {
                float sq = length_squared;
                if (float.IsNormal(sq)) { return this / MathF.Sqrt(sq); }
                if (is_zero) { return zero; }
                // Keep the reciprocal in double even when the length itself exceeds float.MaxValue.
                return scaled(1.0 / length_double);
            }
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private readonly vector_2 scaled(double factor) => new((float)(x * factor), (float)(y * factor));

        /// <summary>Per-component (L-infinity) test: the largest absolute component must be at most 10^(-decimal_places).</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public readonly bool is_nearly_zero(int decimal_places = 6) {
            float tolerance = mathf.zero_tolerance(decimal_places);
            return MathF.Abs(x) <= tolerance && MathF.Abs(y) <= tolerance;
        }

        /// <summary>Returns a copy with each component of magnitude at most 10^(-decimal_places) set to zero.</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public readonly vector_2 to_zero_if_close(int decimal_places = 6) {
            float tolerance = mathf.zero_tolerance(decimal_places);
            return new vector_2(MathF.Abs(x) <= tolerance ? 0f : x,
                                MathF.Abs(y) <= tolerance ? 0f : y);
        }

        /// <summary>Compares absolute differences per component, using the same tolerance as is_nearly_zero.</summary>
        /// <exception cref="ArgumentOutOfRangeException">Precision is negative.</exception>
        public static bool approximately_equal(vector_2 a, vector_2 b, int decimal_places = 6) =>
            (a - b).is_nearly_zero(decimal_places);

        public static vector_2 operator +(vector_2 a, vector_2 b) => from(a.native + b.native);
        public static vector_2 operator -(vector_2 a, vector_2 b) => from(a.native - b.native);
        public static vector_2 operator -(vector_2 v) => from(-v.native);
        public static vector_2 operator *(vector_2 v, float scalar) => from(v.native * scalar);
        public static vector_2 operator *(float scalar, vector_2 v) => v * scalar;
        public static vector_2 operator /(vector_2 v, float scalar) => from(v.native / scalar);
        /// <summary>Component-wise product. Use dot for the scalar product.</summary>
        public static vector_2 operator *(vector_2 a, vector_2 b) => from(a.native * b.native);
        public static vector_2 operator /(vector_2 a, vector_2 b) => from(a.native / b.native);
        public readonly bool Equals(vector_2 other) => x.Equals(other.x) && y.Equals(other.y);
        public override readonly bool Equals(object? obj) => obj is vector_2 other && Equals(other);
        public override readonly int GetHashCode() => HashCode.Combine(x, y);
        /// <summary>Exact component equality using float.Equals, including equal NaN components.</summary>
        public static bool operator ==(vector_2 a, vector_2 b) => a.Equals(b);
        public static bool operator !=(vector_2 a, vector_2 b) => !a.Equals(b);

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static double dot_double(vector_2 a, vector_2 b) =>
            (double)a.x * b.x + (double)a.y * b.y;

        public static float dot(vector_2 a, vector_2 b) => (float)dot_double(a, b);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private static double cross_double(vector_2 a, vector_2 b) => (double)a.x * b.y - (double)a.y * b.x;
        public static float cross(vector_2 a, vector_2 b) => (float)cross_double(a, b);

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static float distance(vector_2 a, vector_2 b) {
            double dx = (double)b.x - a.x;
            double dy = (double)b.y - a.y;
            return (float)Math.Sqrt(dx * dx + dy * dy);
        }

        /// <summary>Unsigned angle in [0, 180] degrees. Only an exactly zero input lacks a direction.</summary>
        public static float angle(vector_2 a, vector_2 b) {
            if (a.is_zero || b.is_zero) { return 0f; }
            double cross_length = Math.Abs(cross_double(a, b));
            return (float)(Math.Atan2(cross_length, dot_double(a, b)) * (180.0 / Math.PI));
        }

        public static vector_2 min(vector_2 a, vector_2 b) => from(Vector2.Min(a.native, b.native));
        public static vector_2 max(vector_2 a, vector_2 b) => from(Vector2.Max(a.native, b.native));
        /// <summary>Linear interpolation with t clamped to [0, 1].</summary>
        public static vector_2 lerp(vector_2 a, vector_2 b, float t) => from(Vector2.Lerp(a.native, b.native, mathf.clamp01(t)));

        public static vector_2 move_towards(vector_2 current, vector_2 target, float max_delta) {
            if (max_delta <= 0) { return current; }
            // Subtract in double: opposing finite endpoints can have an unrepresentable float delta.
            double dx = (double)target.x - current.x;
            double dy = (double)target.y - current.y;
            double size = Math.Sqrt(dx * dx + dy * dy);
            if (size <= max_delta) { return target; }
            double step = max_delta / size;
            return new vector_2((float)(current.x + dx * step),
                                (float)(current.y + dy * step));
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static vector_2 clamp_magnitude(vector_2 v, float limit) {
            if (limit <= 0) { return zero; }
            // Square in double so even extreme finite limits remain representable.
            double sq = dot_double(v, v);
            return sq > (double)limit * limit ? v.scaled(limit / Math.Sqrt(sq)) : v;
        }

        private static double projection_factor(vector_2 v, vector_2 axis) =>
            axis.is_zero ? 0.0 : dot_double(v, axis) / dot_double(axis, axis);

        /// <summary>Projects onto an arbitrary axis. A zero axis returns zero.</summary>
        public static vector_2 project(vector_2 v, vector_2 axis) => axis.scaled(projection_factor(v, axis));

        // Narrow only after subtraction. Even a representable reflection can have a huge intermediate term.
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private readonly vector_2 subtract_scaled(vector_2 axis, double factor) =>
            new((float)(x - axis.x * factor),
                (float)(y - axis.y * factor));

        /// <summary>Removes the component along the normal. A zero normal leaves v unchanged.</summary>
        public static vector_2 project_on_plane(vector_2 v, vector_2 normal) =>
            v.subtract_scaled(normal, projection_factor(v, normal));

        /// <summary>Reflects across the plane. A zero normal leaves v unchanged.</summary>
        public static vector_2 reflect(vector_2 v, vector_2 normal) =>
            v.subtract_scaled(normal, 2.0 * projection_factor(v, normal));
    }
}
