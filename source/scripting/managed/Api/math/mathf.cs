#pragma warning disable CS8981 // Keep the public math API consistent with Deren naming.
using System;

namespace deren {
    /// <summary>Game interpolation helpers. Angles are degrees and interpolation factors are clamped.</summary>
    public static class mathf {
        public const float pi = MathF.PI;
        public const float deg_to_rad = pi / 180f;
        public const float rad_to_deg = 180f / pi;

        internal static float zero_tolerance(int decimal_places) {
            ArgumentOutOfRangeException.ThrowIfNegative(decimal_places);
            return decimal_places == 6 ? 1e-6f : (float)Math.Pow(10, -decimal_places);
        }

        public static float clamp(float value, float min, float max) => Math.Clamp(value, min, max);
        public static float clamp01(float value) => Math.Clamp(value, 0f, 1f);
        public static float lerp(float a, float b, float t) => float.Lerp(a, b, clamp01(t));
        public static float inverse_lerp(float a, float b, float value) => a == b ? 0 : clamp01((value - a) / (b - a));

        public static bool approximately(float a, float b, float tolerance = 1e-6f) =>
            a == b || (float.IsFinite(a) && float.IsFinite(b) &&
                       MathF.Abs(a - b) <= tolerance * MathF.Max(1, MathF.Max(MathF.Abs(a), MathF.Abs(b))));

        public static float move_towards(float current, float target, float max_delta) {
            if (max_delta <= 0) { return current; }
            float difference = target - current;
            return MathF.Abs(difference) <= max_delta ? target : current + MathF.CopySign(max_delta, difference);
        }

        public static float repeat(float value, float length) {
            if (length <= 0) { return 0; }
            float remainder = value % length;
            return remainder < 0 ? remainder + length : remainder;
        }

        public static float ping_pong(float value, float length) =>
            length <= 0 ? 0 : length - MathF.Abs(repeat(value, 2 * length) - length);

        public static float delta_angle(float current, float target) {
            float difference = repeat(target - current, 360);
            return difference > 180 ? difference - 360 : difference;
        }

        public static float lerp_angle(float a, float b, float t) => a + delta_angle(a, b) * clamp01(t);

        public static float move_towards_angle(float current, float target, float max_delta) =>
            current + move_towards(0, delta_angle(current, target), max_delta);

        /// <summary>Exact critically damped step for a constant target. Keep velocity between calls.</summary>
        public static float smooth_damp(float current, float target, ref float velocity, float smooth_time, float dt) {
            if (dt <= 0) { return current; }
            if (smooth_time <= 0 || current == target) {
                velocity = 0;
                return target;
            }
            double omega = 2.0 / smooth_time;
            double offset = (double)current - target;
            double change = (velocity + omega * offset) * dt;
            double decay = Math.Exp(-omega * dt);
            if ((offset + change) * offset <= 0) {
                velocity = 0;
                return target;
            }
            velocity = (float)((velocity - omega * change) * decay);
            return (float)(target + (offset + change) * decay);
        }
    }
}
