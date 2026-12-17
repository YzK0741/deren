using System;
using System.Globalization;
using deren.scripting;

namespace deren {
    /// <summary>Read-only request/capability state for one optional renderer lane.</summary>
    public readonly struct feature_status {
        public bool requested { get; init; }
        public bool available { get; init; }
    }

    /// <summary>The two independent ray-tracing lanes share the device and the acceleration structures.</summary>
    public readonly struct ray_tracing_status {
        public feature_status shadows { get; init; }
        public feature_status reflections { get; init; }
    }

    public sealed partial class render_settings {
        private const uint feature_visibility_buffer = 0;
        private const uint feature_subtilis = 1;
        private const uint feature_software_raster = 2;
        private const uint feature_ray_tracing_shadows = 3;
        private const uint feature_ray_tracing_reflections = 4;

        private static void report(script_status status, string what) {
            if (status == script_status.success) {
                return;
            }
            host_logger.write($"Game: {what} rejected ({status})");
        }

        private static bool try_get_feature(uint feature, string what, out feature_status value,
                                            out script_status status) {
            value = default;
            status = render_settings_api.query_render_feature(feature, out var requested, out var available);
            if (status != script_status.success) {
                report(status, what);
                return false;
            }
            value = new feature_status { requested = requested, available = available };
            return true;
        }

        /// <summary>Frame/post-processing knobs that already had runtime setters before render_settings.</summary>
        public static class post {
            /// <summary>Exposure scale, 0.05..20 (1.0 = unchanged).</summary>
            public static bool set_exposure(float exposure) => set_exposure(exposure, out _);

            public static bool set_exposure(float exposure, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_exposure(exposure)
                                                                         : render_settings_api.assign_exposure(exposure);
                report(status, "set_exposure");
                return status == script_status.success;
            }

            /// <summary>Tone mapping: 0 = linear/none, 1 = ACES, 2 = character-forward.</summary>
            public static bool set_tone_mapping(int mode) => set_tone_mapping(mode, out _);

            public static bool set_tone_mapping(int mode, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_tone_mapping(mode)
                                                                         : render_settings_api.assign_tone_mapping(mode);
                report(status, "set_tone_mapping");
                return status == script_status.success;
            }

            /// <summary>Bloom blend weight 0..4 (0 disables) and bright-pass threshold 0..0.75.</summary>
            public static bool set_bloom(float intensity, float threshold) =>
                set_bloom(intensity, threshold, out _);

            public static bool set_bloom(float intensity, float threshold, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_bloom(intensity, threshold)
                                                                         : render_settings_api.assign_bloom(intensity, threshold);
                report(status, "set_bloom");
                return status == script_status.success;
            }

            /// <summary>FXAA on/off with its two shader knobs (defaults match the shader: 0.75, 0.166).</summary>
            public static bool set_fxaa(bool enabled, float subpixel = 0.75f, float edge_threshold = 0.166f) =>
                set_fxaa(enabled, subpixel, edge_threshold, out _);

            public static bool set_fxaa(bool enabled, float subpixel, float edge_threshold,
                                        out script_status status) {
                status = render_settings_api.should_use_legacy_fallback
                             ? scene_api.assign_fxaa(enabled, subpixel, edge_threshold)
                             : render_settings_api.assign_fxaa(enabled, subpixel, edge_threshold);
                report(status, "set_fxaa");
                return status == script_status.success;
            }

            /// <summary>TAA on/off with its blend weights (defaults match deren.toml: 0.9, 0.5).</summary>
            public static bool set_taa(bool enabled, float blend_static = 0.9f, float blend_min = 0.5f) =>
                set_taa(enabled, blend_static, blend_min, out _);

            public static bool set_taa(bool enabled, float blend_static, float blend_min,
                                       out script_status status) {
                status = render_settings_api.should_use_legacy_fallback
                             ? scene_api.assign_taa(enabled, blend_static, blend_min)
                             : render_settings_api.assign_taa(enabled, blend_static, blend_min);
                report(status, "set_taa");
                return status == script_status.success;
            }

            /// <summary>SSAO on/off with radius, intensity (0..1) and sample count (0..16).</summary>
            public static bool set_ssao(bool enabled, float radius = 0.5f, float intensity = 1.0f,
                                        uint samples = 8) =>
                set_ssao(enabled, radius, intensity, samples, out _);

            public static bool set_ssao(bool enabled, float radius, float intensity, uint samples,
                                        out script_status status) {
                status = render_settings_api.should_use_legacy_fallback
                             ? scene_api.assign_ssao(enabled, radius, intensity, samples)
                             : render_settings_api.assign_ssao(enabled, radius, intensity, samples);
                report(status, "set_ssao");
                return status == script_status.success;
            }

            /// <summary>The G-buffer diagnostic view (a debug switch, not a shading mode).</summary>
            public static bool set_gbuffer_debug(bool enabled) => set_gbuffer_debug(enabled, out _);

            public static bool set_gbuffer_debug(bool enabled, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_gbuffer_debug(enabled)
                                                                         : render_settings_api.assign_gbuffer_debug(enabled);
                report(status, "set_gbuffer_debug");
                return status == script_status.success;
            }

            /// <summary>
            /// Cel shading for the toon stages: the number of diffuse bands (0 keeps the shading smooth)
            /// and how soft each step is (0..1).
            /// </summary>
            public static bool set_toon_shading(float steps, float softness = 0.15f) =>
                set_toon_shading(steps, softness, out _);

            public static bool set_toon_shading(float steps, float softness, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_toon_shading(steps, softness)
                                                                         : render_settings_api.assign_toon_shading(steps, softness);
                report(status, "set_toon_shading");
                return status == script_status.success;
            }
        }

        /// <summary>Optional GPU-driven visibility raster and resolve lane.</summary>
        public static class visibility_buffer {
            public static bool set(bool enabled) => set(enabled, out _);

            public static bool set(bool enabled, out script_status status) {
                status = render_settings_api.assign_visibility_buffer(enabled);
                report(status, "set_visibility_buffer");
                return status == script_status.success;
            }

            public static bool set_texture_streaming(bool enabled) => set_texture_streaming(enabled, out _);

            public static bool set_texture_streaming(bool enabled, out script_status status) {
                status = render_settings_api.assign_visibility_texture_streaming(enabled);
                report(status, "set_visibility_texture_streaming");
                return status == script_status.success;
            }

            public static bool try_get_status(out feature_status value) => try_get_status(out value, out _);

            public static bool try_get_status(out feature_status value, out script_status status) =>
                try_get_feature(feature_visibility_buffer, "get_visibility_buffer_status", out value, out status);
        }

        public static class subtilis {
            public static bool set(bool enabled) => set(enabled, out _);

            public static bool set(bool enabled, out script_status status) {
                status = render_settings_api.assign_subtilis(enabled);
                report(status, "set_subtilis");
                return status == script_status.success;
            }

            public static bool set_error_px(float value) => set_error_px(value, out _);

            public static bool set_error_px(float value, out script_status status) {
                status = render_settings_api.assign_subtilis_error_px(value);
                report(status, "set_subtilis_error_px");
                return status == script_status.success;
            }

            public static bool set_hysteresis(bool enabled) => set_hysteresis(enabled, out _);

            public static bool set_hysteresis(bool enabled, out script_status status) {
                status = render_settings_api.assign_subtilis_hysteresis(enabled);
                report(status, "set_subtilis_hysteresis");
                return status == script_status.success;
            }

            public static bool set_gpu_cut(bool enabled) => set_gpu_cut(enabled, out _);

            public static bool set_gpu_cut(bool enabled, out script_status status) {
                status = render_settings_api.assign_subtilis_gpu_cut(enabled);
                report(status, "set_subtilis_gpu_cut");
                return status == script_status.success;
            }

            public static bool set_page_upload_bytes(ulong value) => set_page_upload_bytes(value, out _);

            public static bool set_page_upload_bytes(ulong value, out script_status status) {
                status = render_settings_api.assign_subtilis_page_upload_bytes(value);
                report(status, "set_subtilis_page_upload_bytes");
                return status == script_status.success;
            }

            public static bool set_resident_page_bytes(ulong value) => set_resident_page_bytes(value, out _);

            public static bool set_resident_page_bytes(ulong value, out script_status status) {
                status = render_settings_api.assign_subtilis_resident_page_bytes(value);
                report(status, "set_subtilis_resident_page_bytes");
                return status == script_status.success;
            }

            public static bool try_get_status(out feature_status value) => try_get_status(out value, out _);

            public static bool try_get_status(out feature_status value, out script_status status) =>
                try_get_feature(feature_subtilis, "get_subtilis_status", out value, out status);
        }

        /// <summary>Optional per-tile software visibility producer and depth merge.</summary>
        public static class software_raster {
            public static bool set(bool enabled) => set(enabled, out _);

            public static bool set(bool enabled, out script_status status) {
                status = render_settings_api.assign_software_raster(enabled);
                report(status, "set_software_raster");
                return status == script_status.success;
            }

            public static bool set_threshold_px(float value) => set_threshold_px(value, out _);

            public static bool set_threshold_px(float value, out script_status status) {
                status = render_settings_api.assign_software_raster_threshold_px(value);
                report(status, "set_software_raster_threshold_px");
                return status == script_status.success;
            }

            public static bool try_get_status(out feature_status value) => try_get_status(out value, out _);

            public static bool try_get_status(out feature_status value, out script_status status) =>
                try_get_feature(feature_software_raster, "get_software_raster_status", out value, out status);
        }

        /// <summary>Ray-traced shadows and reflections, sharing one device capability and structure set.</summary>
        public static class ray_tracing {
            public static bool set_shadows(bool enabled) => set_shadows(enabled, out _);

            public static bool set_shadows(bool enabled, out script_status status) {
                status = render_settings_api.assign_rt_shadows(enabled);
                report(status, "set_rt_shadows");
                return status == script_status.success;
            }

            public static bool set_reflections(bool enabled) => set_reflections(enabled, out _);

            public static bool set_reflections(bool enabled, out script_status status) {
                status = render_settings_api.assign_rt_reflections(enabled);
                report(status, "set_rt_reflections");
                return status == script_status.success;
            }

            public static bool set_reflection_samples(uint samples) => set_reflection_samples(samples, out _);

            public static bool set_reflection_samples(uint samples, out script_status status) {
                status = render_settings_api.assign_rt_reflection_samples(samples);
                report(status, "set_rt_reflection_samples");
                return status == script_status.success;
            }

            public static bool set_skin_bake(bool enabled) => set_skin_bake(enabled, out _);

            public static bool set_skin_bake(bool enabled, out script_status status) {
                status = render_settings_api.assign_rt_skin_bake(enabled);
                report(status, "set_rt_skin_bake");
                return status == script_status.success;
            }

            public static bool try_get_status(out ray_tracing_status value) =>
                try_get_status(out value, out _);

            public static bool try_get_status(out ray_tracing_status value, out script_status status) {
                value = default;
                if (!try_get_feature(feature_ray_tracing_shadows, "get_rt_shadows_status", out var shadows,
                                     out status) ||
                    !try_get_feature(feature_ray_tracing_reflections, "get_rt_reflections_status", out var reflections,
                                     out status)) {
                    return false;
                }
                value = new ray_tracing_status { shadows = shadows, reflections = reflections };
                return true;
            }
        }

        /// <summary>
        /// FSR 1's EASU upscaler versus the linear reference. The render scale itself is a startup
        /// creation parameter; this switch only selects the filter once render_scale is below 1.
        /// </summary>
        public static class fsr {
            /// <summary>true selects EASU, false selects the bilinear reference.</summary>
            public static bool set(bool easu) => set(easu, out _);

            public static bool set(bool easu, out script_status status) {
                status = render_settings_api.assign_upscale_filter(easu);
                report(status, "set_upscale_filter");
                return status == script_status.success;
            }
        }

        /// <summary>Lighting as runtime state: the sun, the optional area emitter and the punctual rig.</summary>
        public static class lighting {
            /// <summary>The largest set the engine's light UBO can hold; a longer rig is rejected, not truncated.</summary>
            public const int max_point_lights = 128;

            /// <summary>
            /// Points the sun: the vector goes FROM the surface TOWARD the sun and must be non-zero.
            /// The shadow frustum follows it, so the next frame relights.
            /// </summary>
            public static bool set_sun_direction(vector_3 to_sun) => set_sun_direction(to_sun, out _);

            public static bool set_sun_direction(vector_3 to_sun, out script_status status) {
                status = scene_api.assign_sun_direction(to_sun.x, to_sun.y, to_sun.z);
                report(status, "set_sun_direction");
                return status == script_status.success;
            }

            /// <summary>
            /// Places the square area emitter: centre, half side length (half &lt;= 0 clears it), the
            /// irradiance energy mode, the emitter's normal (axis) and the softness penumbra.
            /// </summary>
            public static bool set_area_light(vector_3 centre, float half, bool irradiance, vector_3 axis,
                                              float penumbra = 0.0f) =>
                set_area_light(centre, half, irradiance, axis, penumbra, out _);

            public static bool set_area_light(vector_3 centre, float half, bool irradiance, vector_3 axis,
                                              float penumbra, out script_status status) {
                status = scene_api.assign_area_light(centre.x, centre.y, centre.z, half, irradiance,
                                                     axis.x, axis.y, axis.z, penumbra);
                report(status, "set_area_light");
                return status == script_status.success;
            }

            /// <summary>Removes the area emitter (equivalent to a half length of zero).</summary>
            public static bool clear_area_light() => clear_area_light(out _);

            public static bool clear_area_light(out script_status status) {
                status = scene_api.assign_area_light(0.0f, 0.0f, 0.0f, 0.0f, false,
                                                     0.0f, 0.0f, 0.0f, 0.0f);
                report(status, "clear_area_light");
                return status == script_status.success;
            }

            /// <summary>Sun radiance scale, 0..3 (1.0 = unchanged).</summary>
            public static bool set_sun_intensity(float scale) => set_sun_intensity(scale, out _);

            public static bool set_sun_intensity(float scale, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_sun_intensity(scale)
                                                                         : render_settings_api.assign_sun_intensity(scale);
                report(status, "set_sun_intensity");
                return status == script_status.success;
            }

            /// <summary>
            /// Replaces the WHOLE punctual light set. An empty array (or null) clears every light.
            /// The host validates every field; a false return leaves the previous rig in place.
            /// </summary>
            public static bool set_point_lights(point_light[]? lights) =>
                set_point_lights(lights, out _);

            public static unsafe bool set_point_lights(point_light[]? lights, out script_status status) {
                var count = lights?.Length ?? 0;
                if (count > max_point_lights) {
                    status = script_status.invalid_argument;
                    report(status, "set_point_lights (too many lights)");
                    return false;
                }
                var records = stackalloc point_light_desc[count == 0 ? 1 : count];
                for (var index = 0; index < count; ++index) {
                    lights![index].write_to(&records[index]);
                }
                status = scene_api.assign_point_lights(records, (uint)count);
                report(status, "set_point_lights");
                return status == script_status.success;
            }

            /// <summary>Screen-tile clustered light culling on or off.</summary>
            public static bool set_clustered_lights(bool enabled) => set_clustered_lights(enabled, out _);

            public static bool set_clustered_lights(bool enabled, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_clustered_lights(enabled)
                                                                         : render_settings_api.assign_clustered_lights(enabled);
                report(status, "set_clustered_lights");
                return status == script_status.success;
            }

            /// <summary>The directional shadow pass on or off.</summary>
            public static bool set_shadow_enabled(bool enabled) => set_shadow_enabled(enabled, out _);

            public static bool set_shadow_enabled(bool enabled, out script_status status) {
                status = render_settings_api.should_use_legacy_fallback ? scene_api.assign_shadow_enabled(enabled)
                                                                         : render_settings_api.assign_shadow_enabled(enabled);
                report(status, "set_shadow_enabled");
                return status == script_status.success;
            }
        }

        /// <summary>Image-based lighting of a rendered scene, one environment slot at a time.</summary>
        public static class environment {
            /// <summary>The number of environment slots the renderer has (0 is the scene-wide one).</summary>
            public const int slot_count = 16;

            /// <summary>
            /// IBL calibration: rotation in degrees (wraps), strength 0..64, background mode 0..3,
            /// background colour 0..1 per channel, blur 0..1.
            /// </summary>
            public static bool set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur) =>
                set_environment(rotation_degrees, strength, background, color_r, color_g, color_b, blur, out _);

            public static bool set_environment(float rotation_degrees, float strength, int background,
                                               float color_r, float color_g, float color_b, float blur,
                                               out script_status status) {
                status = render_settings_api.should_use_legacy_fallback
                             ? scene_api.assign_environment(rotation_degrees, strength, background, color_r, color_g,
                                                            color_b, blur)
                             : render_settings_api.assign_environment(rotation_degrees, strength, background,
                                                                      color_r, color_g, color_b, blur);
                report(status, "set_environment");
                return status == script_status.success;
            }

            /// <summary>
            /// Replaces the SCENE-WIDE environment (slot 0) with the file at <paramref name="path"/>:
            /// a baked .ibl or an equirectangular .hdr, resolved against the executable directory when
            /// relative. An empty path returns that slot to the procedural sky.
            /// </summary>
            public static bool set_hdr(string? path) => set_hdr(path, out _);

            public static bool set_hdr(string? path, out script_status status) =>
                set_slot_hdr(0, path, out status);

            /// <summary>
            /// Replaces ONE environment slot with the file at <paramref name="path"/>: a baked .ibl or
            /// an equirectangular .hdr. An empty path loads the procedural sky into that slot.
            /// The host applies the change between frames; a later decode failure leaves the slot as it was.
            /// </summary>
            public static bool set_slot_hdr(int environment_slot, string? path) =>
                set_slot_hdr(environment_slot, path, out _);

            public static bool set_slot_hdr(int environment_slot, string? path, out script_status status) {
                if (environment_slot is < 0 or >= slot_count) {
                    status = script_status.invalid_argument;
                    host_logger.write(
                        $"Game: environment slot {environment_slot} is out of range (0..{slot_count - 1})");
                    return false;
                }
                path ??= string.Empty;
                try {
                    using var text = native_string.create(path);
                    status = scene_api.assign_environment_hdr(text.view, (uint)environment_slot);
                    if (status == script_status.success) {
                        return true;
                    }
                    host_logger.write(
                        $"Game: cannot set the environment of slot {environment_slot} '{path}' ({status})");
                    return false;
                } catch (Exception error) {
                    status = script_status.script_failure;
                    host_logger.write(
                        $"Game: environment slot {environment_slot} request failed: {error.GetBaseException().Message}");
                    return false;
                }
            }
        }

        /// <summary>Frame pacing knobs that belong to the renderer rather than the frame callback queue.</summary>
        public static class frame {
            /// <summary>0 runs uncapped; a positive value paces the loop.</summary>
            public static bool set_max_fps(double fps) => set_max_fps(fps, out _);

            public static bool set_max_fps(double fps, out script_status status) {
                status = scene_api.assign_max_fps(fps);
                host_logger.write(status == script_status.success
                    ? $"Game: max fps: {(fps > 0.0 ? fps.ToString("0.##", CultureInfo.InvariantCulture) : "uncapped")}"
                    : $"Game: max fps {fps} rejected ({status})");
                return status == script_status.success;
            }
        }
    }
}
