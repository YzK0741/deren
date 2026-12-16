using deren.scripting;

namespace deren {
    /// <summary>
    /// The `[render]` keys whose value is a runtime knob rather than a startup/creation parameter:
    /// exposure, tone mapping, bloom, FXAA, TAA, SSAO, the G-buffer debug view and clustered light
    /// culling. The managed framework reads them from the project's scene file and applies them
    /// through the runtime setters before the project's initialize, so the game owns the look of its
    /// frame.
    ///
    /// The keys that describe the WINDOW or the FRAME'S SIZING (window_width/height/title, vsync,
    /// max_fps, clear_color, render_scale, upscale, offscreen) are creation parameters the native
    /// host must fix before the swapchain exists, so they stay native-only. Shadow cascades, shadow
    /// map size and depth bias are applied before the first scene set binds the layered image, and
    /// the GPU-driven paths (rt_*, visibility_buffer, subtilis, software_raster) are device
    /// features; neither is a per-frame knob here yet.
    ///
    /// Defaults match `source/configuration/configuration.cppm` exactly, so a file that omits a key
    /// behaves as it always did.
    ///
    /// The same type is the public runtime control surface as well: its static try_set_* methods
    /// move the render knobs between frames and expose the optional visibility, subtilis,
    /// software-raster and ray-tracing feature lanes. When the optional native render_settings
    /// module is absent, the older knobs fall back to scene_api and the feature lanes return
    /// module_unavailable; post_processing remains as a compatibility wrapper.
    /// </summary>
    public sealed class render_settings {
        private static void report(script_status status, string what) {
            if (status == script_status.success) {
                return;
            }
            host_logger.write($"Game: {what} rejected ({status})");
        }

        /// <summary>Exposure scale, 0.05..20 (1.0 = unchanged).</summary>
        public static bool try_set_exposure(float exposure) => try_set_exposure(exposure, out _);

        public static bool try_set_exposure(float exposure, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_exposure(exposure)
                                                    : scene_api.assign_exposure(exposure);
            report(status, "set_exposure");
            return status == script_status.success;
        }

        /// <summary>Tone mapping: 0 = linear/none, 1 = ACES, 2 = character-forward.</summary>
        public static bool try_set_tone_mapping(int mode) => try_set_tone_mapping(mode, out _);

        public static bool try_set_tone_mapping(int mode, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_tone_mapping(mode)
                                                    : scene_api.assign_tone_mapping(mode);
            report(status, "set_tone_mapping");
            return status == script_status.success;
        }

        /// <summary>
        /// IBL calibration: rotation in degrees (wraps), strength 0..64, background mode 0..3,
        /// background colour 0..1 per channel, blur 0..1.
        /// </summary>
        public static bool try_set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur) =>
            try_set_environment(rotation_degrees, strength, background, color_r, color_g, color_b, blur, out _);

        public static bool try_set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur,
                                               out script_status status) {
            status = render_settings_api.is_ready()
                         ? render_settings_api.assign_environment(rotation_degrees, strength, background, color_r,
                                                                  color_g, color_b, blur)
                         : scene_api.assign_environment(rotation_degrees, strength, background, color_r, color_g,
                                                        color_b, blur);
            report(status, "set_environment");
            return status == script_status.success;
        }

        /// <summary>Sun radiance scale, 0..3 (1.0 = unchanged).</summary>
        public static bool try_set_sun_intensity(float scale) => try_set_sun_intensity(scale, out _);

        public static bool try_set_sun_intensity(float scale, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_sun_intensity(scale)
                                                    : scene_api.assign_sun_intensity(scale);
            report(status, "set_sun_intensity");
            return status == script_status.success;
        }

        /// <summary>Bloom blend weight 0..4 (0 disables) and bright-pass threshold 0..0.75.</summary>
        public static bool try_set_bloom(float intensity, float threshold) =>
            try_set_bloom(intensity, threshold, out _);

        public static bool try_set_bloom(float intensity, float threshold, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_bloom(intensity, threshold)
                                                    : scene_api.assign_bloom(intensity, threshold);
            report(status, "set_bloom");
            return status == script_status.success;
        }

        /// <summary>FXAA on/off with its two shader knobs (defaults match the shader: 0.75, 0.166).</summary>
        public static bool try_set_fxaa(bool enabled, float subpixel = 0.75f, float edge_threshold = 0.166f) =>
            try_set_fxaa(enabled, subpixel, edge_threshold, out _);

        public static bool try_set_fxaa(bool enabled, float subpixel, float edge_threshold,
                                        out script_status status) {
            status = render_settings_api.is_ready()
                         ? render_settings_api.assign_fxaa(enabled, subpixel, edge_threshold)
                         : scene_api.assign_fxaa(enabled, subpixel, edge_threshold);
            report(status, "set_fxaa");
            return status == script_status.success;
        }

        /// <summary>TAA on/off with its blend weights (defaults match deren.toml: 0.9, 0.5).</summary>
        public static bool try_set_taa(bool enabled, float blend_static = 0.9f, float blend_min = 0.5f) =>
            try_set_taa(enabled, blend_static, blend_min, out _);

        public static bool try_set_taa(bool enabled, float blend_static, float blend_min,
                                       out script_status status) {
            status = render_settings_api.is_ready()
                         ? render_settings_api.assign_taa(enabled, blend_static, blend_min)
                         : scene_api.assign_taa(enabled, blend_static, blend_min);
            report(status, "set_taa");
            return status == script_status.success;
        }

        /// <summary>SSAO on/off with radius, intensity (0..1) and sample count (0..16).</summary>
        public static bool try_set_ssao(bool enabled, float radius = 0.5f, float intensity = 1.0f,
                                        uint samples = 8) =>
            try_set_ssao(enabled, radius, intensity, samples, out _);

        public static bool try_set_ssao(bool enabled, float radius, float intensity, uint samples,
                                        out script_status status) {
            status = render_settings_api.is_ready()
                         ? render_settings_api.assign_ssao(enabled, radius, intensity, samples)
                         : scene_api.assign_ssao(enabled, radius, intensity, samples);
            report(status, "set_ssao");
            return status == script_status.success;
        }

        /// <summary>The G-buffer diagnostic view (a debug switch, not a shading mode).</summary>
        public static bool try_set_gbuffer_debug(bool enabled) => try_set_gbuffer_debug(enabled, out _);

        public static bool try_set_gbuffer_debug(bool enabled, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_gbuffer_debug(enabled)
                                                    : scene_api.assign_gbuffer_debug(enabled);
            report(status, "set_gbuffer_debug");
            return status == script_status.success;
        }

        /// <summary>The directional shadow pass on or off.</summary>
        public static bool try_set_shadow_enabled(bool enabled) => try_set_shadow_enabled(enabled, out _);

        public static bool try_set_shadow_enabled(bool enabled, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_shadow_enabled(enabled)
                                                    : scene_api.assign_shadow_enabled(enabled);
            report(status, "set_shadow_enabled");
            return status == script_status.success;
        }

        /// <summary>Screen-tile clustered light culling on or off.</summary>
        public static bool try_set_clustered_lights(bool enabled) =>
            try_set_clustered_lights(enabled, out _);

        public static bool try_set_clustered_lights(bool enabled, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_clustered_lights(enabled)
                                                    : scene_api.assign_clustered_lights(enabled);
            report(status, "set_clustered_lights");
            return status == script_status.success;
        }

        /// <summary>
        /// Cel shading for the toon stages: the number of diffuse bands (0 keeps the shading smooth)
        /// and how soft each step is (0..1).
        /// </summary>
        public static bool try_set_toon_shading(float steps, float softness = 0.15f) =>
            try_set_toon_shading(steps, softness, out _);

        public static bool try_set_toon_shading(float steps, float softness, out script_status status) {
            status = render_settings_api.is_ready() ? render_settings_api.assign_toon_shading(steps, softness)
                                                    : scene_api.assign_toon_shading(steps, softness);
            report(status, "set_toon_shading");
            return status == script_status.success;
        }

        public static bool try_set_visibility_buffer(bool enabled) =>
            try_set_visibility_buffer(enabled, out _);

        public static bool try_set_visibility_buffer(bool enabled, out script_status status) {
            status = render_settings_api.assign_visibility_buffer(enabled);
            report(status, "set_visibility_buffer");
            return status == script_status.success;
        }

        public static bool try_set_visibility_texture_streaming(bool enabled) =>
            try_set_visibility_texture_streaming(enabled, out _);

        public static bool try_set_visibility_texture_streaming(bool enabled, out script_status status) {
            status = render_settings_api.assign_visibility_texture_streaming(enabled);
            report(status, "set_visibility_texture_streaming");
            return status == script_status.success;
        }

        public static bool try_set_subtilis(bool enabled) => try_set_subtilis(enabled, out _);

        public static bool try_set_subtilis(bool enabled, out script_status status) {
            status = render_settings_api.assign_subtilis(enabled);
            report(status, "set_subtilis");
            return status == script_status.success;
        }

        public static bool try_set_subtilis_error_px(float value) =>
            try_set_subtilis_error_px(value, out _);

        public static bool try_set_subtilis_error_px(float value, out script_status status) {
            status = render_settings_api.assign_subtilis_error_px(value);
            report(status, "set_subtilis_error_px");
            return status == script_status.success;
        }

        public static bool try_set_subtilis_hysteresis(bool enabled) =>
            try_set_subtilis_hysteresis(enabled, out _);

        public static bool try_set_subtilis_hysteresis(bool enabled, out script_status status) {
            status = render_settings_api.assign_subtilis_hysteresis(enabled);
            report(status, "set_subtilis_hysteresis");
            return status == script_status.success;
        }

        public static bool try_set_subtilis_gpu_cut(bool enabled) =>
            try_set_subtilis_gpu_cut(enabled, out _);

        public static bool try_set_subtilis_gpu_cut(bool enabled, out script_status status) {
            status = render_settings_api.assign_subtilis_gpu_cut(enabled);
            report(status, "set_subtilis_gpu_cut");
            return status == script_status.success;
        }

        public static bool try_set_subtilis_page_upload_bytes(ulong value) =>
            try_set_subtilis_page_upload_bytes(value, out _);

        public static bool try_set_subtilis_page_upload_bytes(ulong value, out script_status status) {
            status = render_settings_api.assign_subtilis_page_upload_bytes(value);
            report(status, "set_subtilis_page_upload_bytes");
            return status == script_status.success;
        }

        public static bool try_set_subtilis_resident_page_bytes(ulong value) =>
            try_set_subtilis_resident_page_bytes(value, out _);

        public static bool try_set_subtilis_resident_page_bytes(ulong value, out script_status status) {
            status = render_settings_api.assign_subtilis_resident_page_bytes(value);
            report(status, "set_subtilis_resident_page_bytes");
            return status == script_status.success;
        }

        public static bool try_set_software_raster(bool enabled) =>
            try_set_software_raster(enabled, out _);

        public static bool try_set_software_raster(bool enabled, out script_status status) {
            status = render_settings_api.assign_software_raster(enabled);
            report(status, "set_software_raster");
            return status == script_status.success;
        }

        public static bool try_set_software_raster_threshold_px(float value) =>
            try_set_software_raster_threshold_px(value, out _);

        public static bool try_set_software_raster_threshold_px(float value, out script_status status) {
            status = render_settings_api.assign_software_raster_threshold_px(value);
            report(status, "set_software_raster_threshold_px");
            return status == script_status.success;
        }

        public static bool try_set_ray_tracing_shadows(bool enabled) =>
            try_set_ray_tracing_shadows(enabled, out _);

        public static bool try_set_ray_tracing_shadows(bool enabled, out script_status status) {
            status = render_settings_api.assign_rt_shadows(enabled);
            report(status, "set_rt_shadows");
            return status == script_status.success;
        }

        public static bool try_set_ray_tracing_reflections(bool enabled) =>
            try_set_ray_tracing_reflections(enabled, out _);

        public static bool try_set_ray_tracing_reflections(bool enabled, out script_status status) {
            status = render_settings_api.assign_rt_reflections(enabled);
            report(status, "set_rt_reflections");
            return status == script_status.success;
        }

        public static bool try_set_ray_tracing_reflection_samples(uint samples) =>
            try_set_ray_tracing_reflection_samples(samples, out _);

        public static bool try_set_ray_tracing_reflection_samples(uint samples, out script_status status) {
            status = render_settings_api.assign_rt_reflection_samples(samples);
            report(status, "set_rt_reflection_samples");
            return status == script_status.success;
        }

        public static bool try_set_ray_tracing_skin_bake(bool enabled) =>
            try_set_ray_tracing_skin_bake(enabled, out _);

        public static bool try_set_ray_tracing_skin_bake(bool enabled, out script_status status) {
            status = render_settings_api.assign_rt_skin_bake(enabled);
            report(status, "set_rt_skin_bake");
            return status == script_status.success;
        }

        /// <summary>`[render] exposure`: the linear multiplier the tone mapping stage takes.</summary>
        public float exposure = 1.0f;

        /// <summary>`[render] tone_mapping`: 0 = none, 1 = ACES, 2 = the game-toon curve.</summary>
        public int tone_mapping = 0;

        /// <summary>`[render] bloom`: whether the four-level bright-pass chain records.</summary>
        public bool bloom = true;
        public float bloom_intensity = 1.0f;
        public float bloom_threshold = 0.75f;

        /// <summary>`[render] fxaa`: one extra fullscreen edge-adaptive pass.</summary>
        public bool fxaa = false;
        public float fxaa_subpixel = 0.75f;
        public float fxaa_edge_threshold = 0.166f;
        /// <summary>`[render] shadow`, applied by the native host before the scene is bound.</summary>
        public bool shadow = true;

        /// <summary>`[render] taa` plus its two history weights.</summary>
        public bool taa = false;
        public float taa_blend_static = 0.9f;
        public float taa_blend_min = 0.5f;

        /// <summary>`[render] ssao` plus the hemisphere the lighting stage traces.</summary>
        public bool ssao = true;
        public float ssao_radius = 0.5f;
        public float ssao_intensity = 1.0f;
        public int ssao_samples = 8;

        /// <summary>`[debug] gbuffer_debug`: draws the opaque scene into the G-buffer targets.</summary>
        public bool gbuffer_debug = false;

        /// <summary>`[render] clustered_lights`: the screen-tile light culling path.</summary>
        public bool clustered_lights = true;

        /// <summary>
        /// `[render] character_forward` / `game_toon`: the stage selection stays native (it must be
        /// fixed before the scene binds its layered pipelines); parsed here only because the
        /// game-toon frame forces the tone mapping curve through <see cref="effective_tone_mapping"/>.
        /// </summary>
        public bool character_forward = false;
        public bool game_toon = false;

        /// <summary>Reads the `[render]` table of one scene file.</summary>
        internal static render_settings from_document(toml_table document) {
            var result = new render_settings();
            if (document.table("render") is not { } render) {
                return result;
            }
            result.exposure = render.number("exposure") ?? result.exposure;
            result.tone_mapping = render.integer("tone_mapping") ?? result.tone_mapping;
            result.bloom = render.flag("bloom") ?? result.bloom;
            result.bloom_intensity = render.number("bloom_intensity") ?? result.bloom_intensity;
            result.bloom_threshold = render.number("bloom_threshold") ?? result.bloom_threshold;
            result.fxaa = render.flag("fxaa") ?? result.fxaa;
            result.fxaa_subpixel = render.number("fxaa_subpixel") ?? result.fxaa_subpixel;
            result.fxaa_edge_threshold = render.number("fxaa_edge_threshold") ?? result.fxaa_edge_threshold;
            result.shadow = render.flag("shadow") ?? result.shadow;
            result.taa = render.flag("taa") ?? result.taa;
            result.taa_blend_static = render.number("taa_blend_static") ?? result.taa_blend_static;
            result.taa_blend_min = render.number("taa_blend_min") ?? result.taa_blend_min;
            result.ssao = render.flag("ssao") ?? result.ssao;
            result.ssao_radius = render.number("ssao_radius") ?? result.ssao_radius;
            result.ssao_intensity = render.number("ssao_intensity") ?? result.ssao_intensity;
            result.ssao_samples = render.integer("ssao_samples") ?? result.ssao_samples;
            result.gbuffer_debug = document.table("debug")?.flag("gbuffer_debug") ?? result.gbuffer_debug;
            result.clustered_lights = render.flag("clustered_lights") ?? result.clustered_lights;
            result.character_forward = render.flag("character_forward") ?? result.character_forward;
            result.game_toon = render.flag("game_toon") ?? result.game_toon;
            // The shader maximum is 16 samples; the native loader clamps it the same way.
            result.ssao_samples = result.ssao_samples < 0 ? 0 : result.ssao_samples > 16 ? 16 : result.ssao_samples;
            return result;
        }

        internal render_settings copy() => (render_settings)MemberwiseClone();

        internal bool apply_post_processing() =>
            post_processing.try_set_exposure(exposure) &
            post_processing.try_set_tone_mapping(effective_tone_mapping()) &
            post_processing.try_set_bloom(bloom ? bloom_intensity : 0.0f, bloom_threshold) &
            post_processing.try_set_fxaa(fxaa, fxaa_subpixel, fxaa_edge_threshold) &
            post_processing.try_set_taa(taa, taa_blend_static, taa_blend_min) &
            post_processing.try_set_ssao(ssao, ssao_radius, ssao_intensity, (uint)ssao_samples);

        /// <summary>The tone mapping lane the frame ends up on: the game-toon model forces its curve.</summary>
        public int effective_tone_mapping() {
            return game_toon && character_forward ? 2 : tone_mapping;
        }
    }
}
