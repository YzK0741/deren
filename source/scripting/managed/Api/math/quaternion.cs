#pragma warning disable CS8981 // Keep the public math API consistent with Deren naming.
using System;
using System.Numerics;
using System.Runtime.InteropServices;

namespace deren {
    /// <summary>Right-handed rotations. Forward is -Z. A * B applies B first.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public readonly struct quaternion {
        public readonly float x, y, z, w;

        public quaternion(float x, float y, float z, float w) {
            this.x = x;
            this.y = y;
            this.z = z;
            this.w = w;
        }

        public static quaternion identity => new(0, 0, 0, 1);

        // A default struct is all zeros. Interpret it as identity when used as a rotation.
        private Quaternion unit {
            get {
                var q = new Quaternion(x, y, z, w);
                if (float.IsNormal(q.LengthSquared())) { return Quaternion.Normalize(q); }
                double sq = (double)x * x + (double)y * y + (double)z * z + (double)w * w;
                if (sq == 0) { return Quaternion.Identity; }
                double inv = 1.0 / Math.Sqrt(sq);
                return new Quaternion((float)(x * inv), (float)(y * inv), (float)(z * inv), (float)(w * inv));
            }
        }

        private static quaternion from(Quaternion q) => new(q.X, q.Y, q.Z, q.W);
        internal Quaternion native_unit => unit;
        public quaternion normalized => from(unit);
        public static quaternion inverse(quaternion rotation) => from(Quaternion.Conjugate(rotation.unit));
        public static quaternion operator *(quaternion a, quaternion b) => from(Quaternion.Normalize(a.unit * b.unit));
        public static vector_3 operator *(quaternion q, vector_3 v) => vector_3.from(Vector3.Transform(v.native, q.unit));

        private static float reduced_radians(float degrees) {
            double reduced = Math.IEEERemainder(degrees, 360.0);
            return (float)(reduced * (Math.PI / 180.0));
        }

        /// <summary>Local Z, then X, then Y. All three arguments are degrees.</summary>
        public static quaternion euler(float x, float y, float z) =>
            from(Quaternion.CreateFromYawPitchRoll(reduced_radians(y), reduced_radians(x), reduced_radians(z)));

        public static quaternion euler(vector_3 degrees) => euler(degrees.x, degrees.y, degrees.z);

        /// <summary>Canonical Z-X-Y decomposition. At a pitch pole the roll is folded into yaw.</summary>
        public vector_3 euler_degrees {
            get {
                // Double intermediates preserve the small cosine terms near +/-90 degrees.
                var q = unit;
                double a = q.X, b = q.Y, c = q.Z, d = q.W;
                double pitch_sin = 2 * (d * a - b * c);
                double yaw_sin = 2 * (a * c + d * b);
                double yaw_cos = d * d + c * c - a * a - b * b;
                double pitch_cos = Math.Sqrt(yaw_sin * yaw_sin + yaw_cos * yaw_cos);
                double yaw, roll;
                if (pitch_cos > 1e-6) {
                    yaw = Math.Atan2(yaw_sin, yaw_cos);
                    roll = Math.Atan2(2 * (a * b + d * c), d * d + b * b - a * a - c * c);
                } else {
                    yaw = Math.Atan2(2 * (d * b - a * c), d * d + a * a - b * b - c * c);
                    roll = 0;
                }
                return new vector_3((float)Math.Atan2(pitch_sin, pitch_cos), (float)yaw, (float)roll) * mathf.rad_to_deg;
            }
        }

        public static quaternion angle_axis(float degrees, vector_3 axis) {
            var direction = axis.normalized;
            return direction == vector_3.zero ? identity :
                from(Quaternion.CreateFromAxisAngle(direction.native, reduced_radians(degrees)));
        }

        public static quaternion look_rotation(vector_3 forward) => look_rotation_core(forward, vector_3.up);

        /// <summary>Zero forward returns identity. A parallel up hint uses a stable orthogonal axis.</summary>
        public static quaternion look_rotation(vector_3 forward, vector_3 up) =>
            look_rotation_core(forward, up.normalized);

        private static quaternion look_rotation_core(vector_3 forward, vector_3 up) {
            var f = forward.normalized;
            if (f == vector_3.zero) { return identity; }
            var right = vector_3.cross(f, up);
            if (right.length_squared < 1e-12f) {
                right = vector_3.cross(f, MathF.Abs(f.y) < 0.99f ? vector_3.up : vector_3.back);
            }
            right = right.normalized;
            var top = vector_3.cross(right, f);
            var matrix = new Matrix4x4(right.x, right.y, right.z, 0,
                                       top.x, top.y, top.z, 0,
                                       -f.x, -f.y, -f.z, 0,
                                       0, 0, 0, 1);
            return from(Quaternion.CreateFromRotationMatrix(matrix)).normalized;
        }

        public static quaternion slerp(quaternion a, quaternion b, float t) =>
            from(Quaternion.Slerp(a.unit, b.unit, mathf.clamp01(t))).normalized;

        public static float angle(quaternion a, quaternion b) => unit_angle(a.unit, b.unit);

        private static float unit_angle(Quaternion a, Quaternion b) {
            var delta = Quaternion.Conjugate(a) * b;
            float sine = new Vector3(delta.X, delta.Y, delta.Z).Length();
            return 2 * MathF.Atan2(sine, MathF.Abs(delta.W)) * mathf.rad_to_deg;
        }

        public static quaternion rotate_towards(quaternion current, quaternion target, float max_degrees) {
            if (max_degrees <= 0) { return current.normalized; }
            var a = current.unit;
            var b = target.unit;
            float remaining = unit_angle(a, b);
            return remaining <= max_degrees ? from(b) : from(Quaternion.Slerp(a, b, max_degrees / remaining)).normalized;
        }
    }
}
