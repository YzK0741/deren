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
        host.set_max_fps = set_managed_max_fps;
        host.reset_temporal_history = reset_managed_temporal_history;
    }
} // namespace deren::app::bindings
