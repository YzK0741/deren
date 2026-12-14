using System;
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
        public readonly float length_squared => native.LengthSquared();
        public readonly float length => native.Length();
        public readonly vector_2 normalized {
            get {
                float size = length;
                return size > 0 ? this / size : zero;
            }
        }

        public static vector_2 operator +(vector_2 a, vector_2 b) => from(a.native + b.native);
        public static vector_2 operator -(vector_2 a, vector_2 b) => from(a.native - b.native);
        public static vector_2 operator -(vector_2 v) => from(-v.native);
        public static vector_2 operator *(vector_2 v, float scalar) => from(v.native * scalar);
        public static vector_2 operator *(float scalar, vector_2 v) => v * scalar;
        public static vector_2 operator /(vector_2 v, float scalar) => from(v.native / scalar);
        public static vector_2 operator *(vector_2 a, vector_2 b) => from(a.native * b.native);
        public static vector_2 operator /(vector_2 a, vector_2 b) => from(a.native / b.native);
        public readonly bool Equals(vector_2 other) => x.Equals(other.x) && y.Equals(other.y);
        public override readonly bool Equals(object? obj) => obj is vector_2 other && Equals(other);
        public override readonly int GetHashCode() => HashCode.Combine(x, y);
        public static bool operator ==(vector_2 a, vector_2 b) => a.Equals(b);
        public static bool operator !=(vector_2 a, vector_2 b) => !a.Equals(b);

        public static float dot(vector_2 a, vector_2 b) => Vector2.Dot(a.native, b.native);
        public static float cross(vector_2 a, vector_2 b) => a.x * b.y - a.y * b.x;
        public static float distance(vector_2 a, vector_2 b) => (b - a).length;

        /// <summary>Unsigned angle in degrees. A zero vector has no direction and returns zero.</summary>
        public static float angle(vector_2 a, vector_2 b) {
            if (a == zero || b == zero) { return 0; }
            return MathF.Atan2(MathF.Abs(cross(a, b)), dot(a, b)) * mathf.rad_to_deg;
        }

        public static vector_2 min(vector_2 a, vector_2 b) => from(Vector2.Min(a.native, b.native));
        public static vector_2 max(vector_2 a, vector_2 b) => from(Vector2.Max(a.native, b.native));
        public static vector_2 lerp(vector_2 a, vector_2 b, float t) => from(Vector2.Lerp(a.native, b.native, mathf.clamp01(t)));

        public static vector_2 move_towards(vector_2 current, vector_2 target, float max_delta) {
            if (max_delta <= 0) { return current; }
            var delta = target - current;
            float size = delta.length;
            return size <= max_delta ? target : current + delta * (max_delta / size);
        }

        public static vector_2 clamp_magnitude(vector_2 v, float limit) {
            if (limit <= 0) { return zero; }
            float size = v.length;
            return size > limit ? v * (limit / size) : v;
        }

        public static vector_2 project(vector_2 v, vector_2 axis) {
            float denominator = axis.length_squared;
            return denominator > 0 ? axis * (dot(v, axis) / denominator) : zero;
        }

        public static vector_2 project_on_plane(vector_2 v, vector_2 normal) => v - project(v, normal);
        public static vector_2 reflect(vector_2 v, vector_2 normal) => v - 2 * project(v, normal);
    }
}
