using System;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    /// <summary>Four-component vector used by the matrix fourth-column and homogeneous transforms.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct vector_4 : IEquatable<vector_4> {
        public float x;
        public float y;
        public float z;
        public float w;

        public vector_4(float x, float y, float z, float w) {
            this.x = x;
            this.y = y;
            this.z = z;
            this.w = w;
        }

        public static vector_4 zero => default;
        public static vector_4 one => new(1, 1, 1, 1);

        internal readonly Vector4 native => new(x, y, z, w);
        internal static vector_4 from(Vector4 value) => new(value.X, value.Y, value.Z, value.W);

        public readonly bool is_finite => float.IsFinite(x) && float.IsFinite(y) && float.IsFinite(z) &&
                                          float.IsFinite(w);
        public readonly bool is_zero => this == zero;

        public readonly bool Equals(vector_4 other) =>
            x.Equals(other.x) && y.Equals(other.y) && z.Equals(other.z) && w.Equals(other.w);
        public override readonly bool Equals(object? obj) => obj is vector_4 other && Equals(other);
        private static int component_hash(float value) =>
            float.IsNaN(value) ? float.NaN.GetHashCode() : value == 0f ? 0 : value.GetHashCode();
        public override readonly int GetHashCode() =>
            HashCode.Combine(component_hash(x), component_hash(y), component_hash(z), component_hash(w));

        /// <summary>Exact component equality using float.Equals, including equal NaN components.</summary>
        public static bool operator ==(vector_4 a, vector_4 b) => a.Equals(b);
        public static bool operator !=(vector_4 a, vector_4 b) => !a.Equals(b);
    }
}
