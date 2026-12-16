module deren.app.application;

import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.engine.runtime;
import deren.app.renderer;

namespace deren::app::bindings {
    namespace {
        // The former startup-only [render]/[lighting] knobs, now runtime state owned by the managed
        // game. The validation lives in deren::app::scripting; these callbacks only forward.
        auto set_managed_exposure(void* opaque, float exposure) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_exposure(exposure);
            return true;
        }

        auto set_managed_tone_mapping(void* opaque, std::int32_t mode) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_tone_mapping(mode);
            return true;
        }

        auto set_managed_bloom(void* opaque, float intensity, float threshold) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_bloom(intensity, threshold);
            return true;
        }

        auto set_managed_fxaa(void* opaque, bool enabled, float subpixel, float edge_threshold) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_fxaa(enabled, subpixel, edge_threshold);
            return true;
        }

        auto set_managed_taa(void* opaque, bool enabled, float blend_static, float blend_min) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.renderer == nullptr) {
                return false;
            }
            context->services.renderer->set_taa(enabled, blend_static, blend_min);
            return true;
        }

        auto set_managed_ssao(void* opaque, bool enabled, float radius, float intensity, std::uint32_t samples) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.renderer == nullptr) {
                return false;
            }
            context->services.renderer->set_ssao(enabled, radius, intensity, samples);
            return true;
        }

        auto set_managed_gbuffer_debug(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_gbuffer_debug(enabled);
            return true;
        }

        auto set_managed_visibility_buffer(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_visibility_buffer(enabled);
            return true;
        }

        auto set_managed_visibility_texture_streaming(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_visibility_texture_streaming(enabled);
            return true;
        }

        auto set_managed_subtilis(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis(enabled);
            return true;
        }

        auto set_managed_subtilis_error_px(void* opaque, float value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis_error_px(value);
            return true;
        }

        auto set_managed_subtilis_hysteresis(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis_hysteresis(enabled);
            return true;
        }

        auto set_managed_subtilis_gpu_cut(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis_gpu_cut(enabled);
            return true;
        }

        auto set_managed_subtilis_page_upload_bytes(void* opaque, std::uint64_t value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis_page_upload_bytes(value);
            return true;
        }

        auto set_managed_subtilis_resident_page_bytes(void* opaque, std::uint64_t value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_subtilis_resident_page_bytes(value);
            return true;
        }

        auto set_managed_software_raster(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_software_raster(enabled);
            return true;
        }

        auto set_managed_software_raster_threshold_px(void* opaque, float value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_software_raster_threshold_px(value);
            return true;
        }

        auto set_managed_rt_shadows(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_rt_shadows(enabled);
            return true;
        }

        auto set_managed_rt_reflections(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_rt_reflections(enabled);
            return true;
        }

        auto set_managed_rt_reflection_samples(void* opaque, std::uint32_t samples) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_rt_reflection_samples(samples);
            return true;
        }

        auto set_managed_rt_skin_bake(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_rt_skin_bake(enabled);
            return true;
        }

        auto query_managed_render_feature(void* opaque, std::uint32_t feature, std::uint8_t* requested,
                                          std::uint8_t* available) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || requested == nullptr ||
                available == nullptr) {
                return false;
            }
            auto& runtime = *context->services.runtime;
            bool requested_value = false;
            bool available_value = false;
            switch (feature) {
            case 0: // visibility_buffer
                requested_value = runtime.visibility_buffer_requested();
                available_value = runtime.visibility_available();
                break;
            case 1: // subtilis: only an admitted visibility session can run it
                requested_value = runtime.subtilis_enabled();
                available_value = runtime.visibility_available();
                break;
            case 2: // software_raster
                requested_value = runtime.software_raster_requested();
                available_value = runtime.software_raster_available();
                break;
            case 3: // ray_tracing_shadows
                requested_value = runtime.rt_shadows_requested();
                available_value = runtime.rt_shadows_available();
                break;
            case 4: // ray_tracing_reflections
                requested_value = runtime.rt_reflections_requested();
                available_value = runtime.rt_reflections_available();
                break;
            default:
                return false;
            }
            *requested = requested_value ? 1 : 0;
            *available = available_value ? 1 : 0;
            return true;
        }

        auto set_managed_upscale_filter(void* opaque, bool easu) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.renderer == nullptr) {
                return false;
            }
            context->services.renderer->set_upscale_filter(easu ? "easu" : "linear");
            return true;
        }

        auto set_managed_max_fps(void* opaque, double fps) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            // The runtime clamps a negative value to "uncapped", but a negative frame rate is a caller
            // error rather than policy, so the app-level validator has already refused it.
            context->services.runtime->set_max_fps(fps);
            return true;
        }

        auto reset_managed_temporal_history(void* opaque) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.renderer == nullptr) {
                return false;
            }
            context->services.renderer->reset_temporal_history();
            return true;
        }
    } // namespace

    void bind_rendering(managed_scene_host& host) {
        host.set_exposure = set_managed_exposure;
        host.set_tone_mapping = set_managed_tone_mapping;
        host.set_bloom = set_managed_bloom;
        host.set_fxaa = set_managed_fxaa;
        host.set_taa = set_managed_taa;
        host.set_ssao = set_managed_ssao;
        host.set_gbuffer_debug = set_managed_gbuffer_debug;
        host.set_visibility_buffer = set_managed_visibility_buffer;
        host.set_visibility_texture_streaming = set_managed_visibility_texture_streaming;
        host.set_subtilis = set_managed_subtilis;
        host.set_subtilis_error_px = set_managed_subtilis_error_px;
        host.set_subtilis_hysteresis = set_managed_subtilis_hysteresis;
        host.set_subtilis_gpu_cut = set_managed_subtilis_gpu_cut;
        host.set_subtilis_page_upload_bytes = set_managed_subtilis_page_upload_bytes;
        host.set_subtilis_resident_page_bytes = set_managed_subtilis_resident_page_bytes;
        host.set_software_raster = set_managed_software_raster;
        host.set_software_raster_threshold_px = set_managed_software_raster_threshold_px;
        host.set_rt_shadows = set_managed_rt_shadows;
        host.set_rt_reflections = set_managed_rt_reflections;
        host.set_rt_reflection_samples = set_managed_rt_reflection_samples;
        host.set_rt_skin_bake = set_managed_rt_skin_bake;
        host.query_render_feature = query_managed_render_feature;
        host.set_upscale_filter = set_managed_upscale_filter;
        host.set_max_fps = set_managed_max_fps;
        host.reset_temporal_history = reset_managed_temporal_history;
    }
} // namespace deren::app::bindings
