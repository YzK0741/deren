using System;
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
        public readonly float length_squared => native.LengthSquared();
        public readonly float length => native.Length();
        public readonly vector_3 normalized {
            get {
                float size = length;
                return size > 0 ? this / size : zero;
            }
        }

        public static vector_3 operator +(vector_3 a, vector_3 b) => from(a.native + b.native);
        public static vector_3 operator -(vector_3 a, vector_3 b) => from(a.native - b.native);
        public static vector_3 operator -(vector_3 v) => from(-v.native);
        public static vector_3 operator *(vector_3 v, float scalar) => from(v.native * scalar);
        public static vector_3 operator *(float scalar, vector_3 v) => v * scalar;
        public static vector_3 operator /(vector_3 v, float scalar) => from(v.native / scalar);
        public static vector_3 operator *(vector_3 a, vector_3 b) => from(a.native * b.native);
        public static vector_3 operator /(vector_3 a, vector_3 b) => from(a.native / b.native);
        public readonly bool Equals(vector_3 other) => x.Equals(other.x) && y.Equals(other.y) && z.Equals(other.z);
        public override readonly bool Equals(object? obj) => obj is vector_3 other && Equals(other);
        public override readonly int GetHashCode() => HashCode.Combine(x, y, z);
        public static bool operator ==(vector_3 a, vector_3 b) => a.Equals(b);
        public static bool operator !=(vector_3 a, vector_3 b) => !a.Equals(b);

        public static float dot(vector_3 a, vector_3 b) => Vector3.Dot(a.native, b.native);
        public static vector_3 cross(vector_3 a, vector_3 b) => from(Vector3.Cross(a.native, b.native));
        public static float distance(vector_3 a, vector_3 b) => (b - a).length;

        /// <summary>Unsigned angle in degrees. A zero vector has no direction and returns zero.</summary>
        public static float angle(vector_3 a, vector_3 b) {
            if (a == zero || b == zero) { return 0; }
            return MathF.Atan2(cross(a, b).length, dot(a, b)) * mathf.rad_to_deg;
        }

        public static vector_3 min(vector_3 a, vector_3 b) => from(Vector3.Min(a.native, b.native));
        public static vector_3 max(vector_3 a, vector_3 b) => from(Vector3.Max(a.native, b.native));
        public static vector_3 lerp(vector_3 a, vector_3 b, float t) => from(Vector3.Lerp(a.native, b.native, mathf.clamp01(t)));

        public static vector_3 move_towards(vector_3 current, vector_3 target, float max_delta) {
            if (max_delta <= 0) { return current; }
            var delta = target - current;
            float size = delta.length;
            return size <= max_delta ? target : current + delta * (max_delta / size);
        }

        public static vector_3 clamp_magnitude(vector_3 v, float limit) {
            if (limit <= 0) { return zero; }
            float size = v.length;
            return size > limit ? v * (limit / size) : v;
        }

        public static vector_3 project(vector_3 v, vector_3 axis) {
            float denominator = axis.length_squared;
            return denominator > 0 ? axis * (dot(v, axis) / denominator) : zero;
        }

        public static vector_3 project_on_plane(vector_3 v, vector_3 normal) => v - project(v, normal);
        public static vector_3 reflect(vector_3 v, vector_3 normal) => v - 2 * project(v, normal);
    }
}
