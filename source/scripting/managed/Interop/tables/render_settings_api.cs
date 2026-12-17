using System.Runtime.InteropServices;

namespace deren.scripting {
    /// <summary>
    /// Optional render_settings module (module id 12). It groups the existing runtime render knobs
    /// with the optional renderer feature lanes. Every entry is a function pointer and the table is
    /// optional: an older host that does not publish it leaves all calls at module_unavailable, while
    /// the existing scene_api entries remain the fallback for the older settings.
    /// </summary>
    internal static unsafe class render_settings_api {
        private static script_status initialization_status = script_status.module_unavailable;
        private static bool initialized;

        private static delegate* unmanaged<float, script_status> set_exposure;
        private static delegate* unmanaged<int, script_status> set_tone_mapping;
        private static delegate* unmanaged<float, float, int, float, float, float, float, script_status> set_environment;
        private static delegate* unmanaged<float, script_status> set_sun_intensity;
        private static delegate* unmanaged<float, float, script_status> set_bloom;
        private static delegate* unmanaged<byte, float, float, script_status> set_fxaa;
        private static delegate* unmanaged<byte, float, float, script_status> set_taa;
        private static delegate* unmanaged<byte, float, float, uint, script_status> set_ssao;
        private static delegate* unmanaged<byte, script_status> set_gbuffer_debug;
        private static delegate* unmanaged<byte, script_status> set_shadow_enabled;
        private static delegate* unmanaged<byte, script_status> set_clustered_lights;
        private static delegate* unmanaged<float, float, script_status> set_toon_shading;
        private static delegate* unmanaged<byte, script_status> set_visibility_buffer;
        private static delegate* unmanaged<byte, script_status> set_visibility_texture_streaming;
        private static delegate* unmanaged<byte, script_status> set_subtilis;
        private static delegate* unmanaged<float, script_status> set_subtilis_error_px;
        private static delegate* unmanaged<byte, script_status> set_subtilis_hysteresis;
        private static delegate* unmanaged<byte, script_status> set_subtilis_gpu_cut;
        private static delegate* unmanaged<ulong, script_status> set_subtilis_page_upload_bytes;
        private static delegate* unmanaged<ulong, script_status> set_subtilis_resident_page_bytes;
        private static delegate* unmanaged<byte, script_status> set_software_raster;
        private static delegate* unmanaged<float, script_status> set_software_raster_threshold_px;
        private static delegate* unmanaged<byte, script_status> set_rt_shadows;
        private static delegate* unmanaged<byte, script_status> set_rt_reflections;
        private static delegate* unmanaged<uint, script_status> set_rt_reflection_samples;
        private static delegate* unmanaged<byte, script_status> set_rt_skin_bake;
        private static delegate* unmanaged<uint, byte*, byte*, script_status> query_feature;
        private static delegate* unmanaged<byte, script_status> set_upscale_filter;

        [StructLayout(LayoutKind.Sequential)]
        internal unsafe struct render_settings_api_layout {
            public delegate* unmanaged<float, script_status> set_exposure;
            public delegate* unmanaged<int, script_status> set_tone_mapping;
            public delegate* unmanaged<float, float, int, float, float, float, float, script_status> set_environment;
            public delegate* unmanaged<float, script_status> set_sun_intensity;
            public delegate* unmanaged<float, float, script_status> set_bloom;
            public delegate* unmanaged<byte, float, float, script_status> set_fxaa;
            public delegate* unmanaged<byte, float, float, script_status> set_taa;
            public delegate* unmanaged<byte, float, float, uint, script_status> set_ssao;
            public delegate* unmanaged<byte, script_status> set_gbuffer_debug;
            public delegate* unmanaged<byte, script_status> set_shadow_enabled;
            public delegate* unmanaged<byte, script_status> set_clustered_lights;
            public delegate* unmanaged<float, float, script_status> set_toon_shading;
            public delegate* unmanaged<byte, script_status> set_visibility_buffer;
            public delegate* unmanaged<byte, script_status> set_visibility_texture_streaming;
            public delegate* unmanaged<byte, script_status> set_subtilis;
            public delegate* unmanaged<float, script_status> set_subtilis_error_px;
            public delegate* unmanaged<byte, script_status> set_subtilis_hysteresis;
            public delegate* unmanaged<byte, script_status> set_subtilis_gpu_cut;
            public delegate* unmanaged<ulong, script_status> set_subtilis_page_upload_bytes;
            public delegate* unmanaged<ulong, script_status> set_subtilis_resident_page_bytes;
            public delegate* unmanaged<byte, script_status> set_software_raster;
            public delegate* unmanaged<float, script_status> set_software_raster_threshold_px;
            public delegate* unmanaged<byte, script_status> set_rt_shadows;
            public delegate* unmanaged<byte, script_status> set_rt_reflections;
            public delegate* unmanaged<uint, script_status> set_rt_reflection_samples;
            public delegate* unmanaged<byte, script_status> set_rt_skin_bake;
            public delegate* unmanaged<uint, byte*, byte*, script_status> query_feature;
            public delegate* unmanaged<byte, script_status> set_upscale_filter;

            public readonly bool is_valid() {
                return set_exposure != null && set_tone_mapping != null && set_environment != null &&
                       set_sun_intensity != null && set_bloom != null && set_fxaa != null && set_taa != null &&
                       set_ssao != null && set_gbuffer_debug != null && set_shadow_enabled != null &&
                       set_clustered_lights != null && set_toon_shading != null &&
                       set_visibility_buffer != null && set_visibility_texture_streaming != null &&
                       set_subtilis != null && set_subtilis_error_px != null && set_subtilis_hysteresis != null &&
                       set_subtilis_gpu_cut != null && set_subtilis_page_upload_bytes != null &&
                       set_subtilis_resident_page_bytes != null && set_software_raster != null &&
                       set_software_raster_threshold_px != null && set_rt_shadows != null &&
                       set_rt_reflections != null && set_rt_reflection_samples != null && set_rt_skin_bake != null &&
                       query_feature != null && set_upscale_filter != null;
            }
        }

        internal static bool is_ready() {
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return false;
            }
            return initialized && initialization_status == script_status.success;
        }

        /// <summary>
        /// The legacy scene_api fallback is allowed only when the host truly does not publish the
        /// optional module. module_invalid, thread refusal and a shutdown table must never fall back.
        /// </summary>
        internal static bool should_use_legacy_fallback =>
            initialized && initialization_status == script_status.module_unavailable;

        /// <summary>
        /// The status an assign/query returns when is_ready() was false: the saved module status on
        /// a valid thread, and module_unavailable when the host call is refused by the thread guard.
        /// This does not note a second refusal.
        /// </summary>
        internal static script_status not_ready_status {
            get {
                if (!host_call_guard.host_calls_allowed) {
                    return script_status.module_unavailable;
                }
                return initialized ? initialization_status : script_status.module_unavailable;
            }
        }

        internal static void reset() {
            set_exposure = null;
            set_tone_mapping = null;
            set_environment = null;
            set_sun_intensity = null;
            set_bloom = null;
            set_fxaa = null;
            set_taa = null;
            set_ssao = null;
            set_gbuffer_debug = null;
            set_shadow_enabled = null;
            set_clustered_lights = null;
            set_toon_shading = null;
            set_visibility_buffer = null;
            set_visibility_texture_streaming = null;
            set_subtilis = null;
            set_subtilis_error_px = null;
            set_subtilis_hysteresis = null;
            set_subtilis_gpu_cut = null;
            set_subtilis_page_upload_bytes = null;
            set_subtilis_resident_page_bytes = null;
            set_software_raster = null;
            set_software_raster_threshold_px = null;
            set_rt_shadows = null;
            set_rt_reflections = null;
            set_rt_reflection_samples = null;
            set_rt_skin_bake = null;
            query_feature = null;
            set_upscale_filter = null;
            initialized = false;
            initialization_status = script_status.module_unavailable;
        }

        internal static script_status initialize(native_api* api) {
            reset();
            var status = native_module_resolver.resolve(api, native_module.render_settings,
                                                        (uint)sizeof(render_settings_api_layout),
                                                        out var table, out var byte_size);
            if (status != script_status.success) {
                initialized = true;
                initialization_status = status;
                return status;
            }
            if (byte_size != sizeof(render_settings_api_layout)) {
                host_logger.write(api,
                    $"Managed host: the render_settings module table is {byte_size} bytes, this build expects " +
                    $"{sizeof(render_settings_api_layout)}.");
                initialized = true;
                initialization_status = script_status.module_invalid;
                return script_status.module_invalid;
            }
            var resolved = *(render_settings_api_layout*)table;
            if (!resolved.is_valid()) {
                initialized = true;
                initialization_status = script_status.module_invalid;
                return script_status.module_invalid;
            }
            set_exposure = resolved.set_exposure;
            set_tone_mapping = resolved.set_tone_mapping;
            set_environment = resolved.set_environment;
            set_sun_intensity = resolved.set_sun_intensity;
            set_bloom = resolved.set_bloom;
            set_fxaa = resolved.set_fxaa;
            set_taa = resolved.set_taa;
            set_ssao = resolved.set_ssao;
            set_gbuffer_debug = resolved.set_gbuffer_debug;
            set_shadow_enabled = resolved.set_shadow_enabled;
            set_clustered_lights = resolved.set_clustered_lights;
            set_toon_shading = resolved.set_toon_shading;
            set_visibility_buffer = resolved.set_visibility_buffer;
            set_visibility_texture_streaming = resolved.set_visibility_texture_streaming;
            set_subtilis = resolved.set_subtilis;
            set_subtilis_error_px = resolved.set_subtilis_error_px;
            set_subtilis_hysteresis = resolved.set_subtilis_hysteresis;
            set_subtilis_gpu_cut = resolved.set_subtilis_gpu_cut;
            set_subtilis_page_upload_bytes = resolved.set_subtilis_page_upload_bytes;
            set_subtilis_resident_page_bytes = resolved.set_subtilis_resident_page_bytes;
            set_software_raster = resolved.set_software_raster;
            set_software_raster_threshold_px = resolved.set_software_raster_threshold_px;
            set_rt_shadows = resolved.set_rt_shadows;
            set_rt_reflections = resolved.set_rt_reflections;
            set_rt_reflection_samples = resolved.set_rt_reflection_samples;
            set_rt_skin_bake = resolved.set_rt_skin_bake;
            query_feature = resolved.query_feature;
            set_upscale_filter = resolved.set_upscale_filter;
            initialized = true;
            initialization_status = script_status.success;
            return script_status.success;
        }

        internal static script_status assign_exposure(float exposure) =>
            is_ready() ? set_exposure(exposure) : not_ready_status;

        internal static script_status assign_tone_mapping(int mode) =>
            is_ready() ? set_tone_mapping(mode) : not_ready_status;

        internal static script_status assign_environment(float rotation_degrees, float strength, int background,
                                                         float color_r, float color_g, float color_b, float blur) =>
            is_ready() ? set_environment(rotation_degrees, strength, background, color_r, color_g, color_b, blur)
                       : not_ready_status;

        internal static script_status assign_sun_intensity(float scale) =>
            is_ready() ? set_sun_intensity(scale) : not_ready_status;

        internal static script_status assign_bloom(float intensity, float threshold) =>
            is_ready() ? set_bloom(intensity, threshold) : not_ready_status;

        internal static script_status assign_fxaa(bool enabled, float subpixel, float edge_threshold) =>
            is_ready() ? set_fxaa(enabled ? (byte)1 : (byte)0, subpixel, edge_threshold)
                       : not_ready_status;

        internal static script_status assign_taa(bool enabled, float blend_static, float blend_min) =>
            is_ready() ? set_taa(enabled ? (byte)1 : (byte)0, blend_static, blend_min)
                       : not_ready_status;

        internal static script_status assign_ssao(bool enabled, float radius, float intensity, uint samples) =>
            is_ready() ? set_ssao(enabled ? (byte)1 : (byte)0, radius, intensity, samples)
                       : not_ready_status;

        internal static script_status assign_gbuffer_debug(bool enabled) =>
            is_ready() ? set_gbuffer_debug(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_shadow_enabled(bool enabled) =>
            is_ready() ? set_shadow_enabled(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_clustered_lights(bool enabled) =>
            is_ready() ? set_clustered_lights(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_toon_shading(float steps, float softness) =>
            is_ready() ? set_toon_shading(steps, softness) : not_ready_status;

        internal static script_status assign_visibility_buffer(bool enabled) =>
            is_ready() ? set_visibility_buffer(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_visibility_texture_streaming(bool enabled) =>
            is_ready() ? set_visibility_texture_streaming(enabled ? (byte)1 : (byte)0)
                       : not_ready_status;

        internal static script_status assign_subtilis(bool enabled) =>
            is_ready() ? set_subtilis(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_subtilis_error_px(float value) =>
            is_ready() ? set_subtilis_error_px(value) : not_ready_status;

        internal static script_status assign_subtilis_hysteresis(bool enabled) =>
            is_ready() ? set_subtilis_hysteresis(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_subtilis_gpu_cut(bool enabled) =>
            is_ready() ? set_subtilis_gpu_cut(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_subtilis_page_upload_bytes(ulong value) =>
            is_ready() ? set_subtilis_page_upload_bytes(value) : not_ready_status;

        internal static script_status assign_subtilis_resident_page_bytes(ulong value) =>
            is_ready() ? set_subtilis_resident_page_bytes(value) : not_ready_status;

        internal static script_status assign_software_raster(bool enabled) =>
            is_ready() ? set_software_raster(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_software_raster_threshold_px(float value) =>
            is_ready() ? set_software_raster_threshold_px(value) : not_ready_status;

        internal static script_status assign_rt_shadows(bool enabled) =>
            is_ready() ? set_rt_shadows(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_rt_reflections(bool enabled) =>
            is_ready() ? set_rt_reflections(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status assign_rt_reflection_samples(uint samples) =>
            is_ready() ? set_rt_reflection_samples(samples) : not_ready_status;

        internal static script_status assign_rt_skin_bake(bool enabled) =>
            is_ready() ? set_rt_skin_bake(enabled ? (byte)1 : (byte)0) : not_ready_status;

        internal static script_status query_render_feature(uint feature, out bool requested, out bool available) {
            requested = false;
            available = false;
            if (!is_ready()) {
                return not_ready_status;
            }
            byte requested_value = 0;
            byte available_value = 0;
            var status = query_feature(feature, &requested_value, &available_value);
            if (status == script_status.success) {
                requested = requested_value != 0;
                available = available_value != 0;
            }
            return status;
        }

        internal static script_status assign_upscale_filter(bool easu) =>
            is_ready() ? set_upscale_filter(easu ? (byte)1 : (byte)0) : not_ready_status;

        internal static void shutdown() {
            reset();
        }
    }
}
