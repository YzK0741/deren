using deren.scripting;

namespace deren {
    /// <summary>
    /// Post-processing and environment calibration as runtime state.
    ///
    /// The public entry point is now <see cref="render_settings"/>; this class stays as the
    /// compatibility surface for existing scripts. Every call delegates to the same implementation.
    /// </summary>
    public static class post_processing {
        /// <summary>Exposure scale, 0.05..20 (1.0 = unchanged).</summary>
        public static bool try_set_exposure(float exposure) => render_settings.post.set_exposure(exposure);

        public static bool try_set_exposure(float exposure, out script_status status) =>
            render_settings.post.set_exposure(exposure, out status);

        /// <summary>Tone mapping: 0 = linear/none, 1 = ACES, 2 = character-forward.</summary>
        public static bool try_set_tone_mapping(int mode) => render_settings.post.set_tone_mapping(mode);

        public static bool try_set_tone_mapping(int mode, out script_status status) =>
            render_settings.post.set_tone_mapping(mode, out status);

        /// <summary>
        /// IBL calibration: rotation in degrees (wraps), strength 0..64, background mode 0..3,
        /// background colour 0..1 per channel, blur 0..1.
        /// </summary>
        public static bool try_set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur) =>
            render_settings.post.set_environment(rotation_degrees, strength, background, color_r, color_g, color_b,
                                                blur);

        public static bool try_set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur,
                                               out script_status status) =>
            render_settings.post.set_environment(rotation_degrees, strength, background, color_r, color_g, color_b,
                                                blur, out status);

        /// <summary>Sun radiance scale, 0..3 (1.0 = unchanged).</summary>
        public static bool try_set_sun_intensity(float scale) => render_settings.post.set_sun_intensity(scale);

        public static bool try_set_sun_intensity(float scale, out script_status status) =>
            render_settings.post.set_sun_intensity(scale, out status);

        /// <summary>Bloom blend weight 0..4 (0 disables) and bright-pass threshold 0..0.75.</summary>
        public static bool try_set_bloom(float intensity, float threshold) =>
            render_settings.post.set_bloom(intensity, threshold);

        public static bool try_set_bloom(float intensity, float threshold, out script_status status) =>
            render_settings.post.set_bloom(intensity, threshold, out status);

        /// <summary>FXAA on/off with its two shader knobs (defaults match the shader: 0.75, 0.166).</summary>
        public static bool try_set_fxaa(bool enabled, float subpixel = 0.75f, float edge_threshold = 0.166f) =>
            render_settings.post.set_fxaa(enabled, subpixel, edge_threshold);

        public static bool try_set_fxaa(bool enabled, float subpixel, float edge_threshold,
                                        out script_status status) =>
            render_settings.post.set_fxaa(enabled, subpixel, edge_threshold, out status);

        /// <summary>TAA on/off with its blend weights (defaults match deren.toml: 0.9, 0.5).</summary>
        public static bool try_set_taa(bool enabled, float blend_static = 0.9f, float blend_min = 0.5f) =>
            render_settings.post.set_taa(enabled, blend_static, blend_min);

        public static bool try_set_taa(bool enabled, float blend_static, float blend_min,
                                       out script_status status) =>
            render_settings.post.set_taa(enabled, blend_static, blend_min, out status);

        /// <summary>SSAO on/off with radius, intensity (0..1) and sample count (0..16).</summary>
        public static bool try_set_ssao(bool enabled, float radius = 0.5f, float intensity = 1.0f,
                                        uint samples = 8) =>
            render_settings.post.set_ssao(enabled, radius, intensity, samples);

        public static bool try_set_ssao(bool enabled, float radius, float intensity, uint samples,
                                        out script_status status) =>
            render_settings.post.set_ssao(enabled, radius, intensity, samples, out status);

        /// <summary>The G-buffer diagnostic view (a debug switch, not a shading mode).</summary>
        public static bool try_set_gbuffer_debug(bool enabled) => render_settings.post.set_gbuffer_debug(enabled);

        public static bool try_set_gbuffer_debug(bool enabled, out script_status status) =>
            render_settings.post.set_gbuffer_debug(enabled, out status);

        /// <summary>
        /// Cel shading for the toon stages: the number of diffuse bands (0 keeps the shading smooth)
        /// and how soft each step is (0..1). A band count outside 0..32 or a softness outside 0..1 is
        /// rejected by the host instead of being clamped.
        /// </summary>
        public static bool try_set_toon_shading(float steps, float softness = 0.15f) =>
            render_settings.post.set_toon_shading(steps, softness);

        public static bool try_set_toon_shading(float steps, float softness, out script_status status) =>
            render_settings.post.set_toon_shading(steps, softness, out status);
    }
}
