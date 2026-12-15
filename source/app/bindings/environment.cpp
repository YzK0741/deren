module deren.app.application;

import :bindings;
import deren.vstd;
import :environment_loader;
import deren.utility;
import deren.utility.shared;
import deren.engine.primitive;
import deren.engine.math;
import deren.engine.runtime;
import deren.app.renderer;

namespace deren::app::bindings {
    namespace {
        prepared_environment prepare(environment_state const& state, std::filesystem::path const& request,
                                     environment_cache_report& cache) {
            return prepare_environment_cached(request, state.cache_dir, state.sun_direction, environment_cubemap_size,
                                              environment_mip_count, environment_irradiance_size, 1.0f, &cache);
        }

        bool upload(managed_bind_context& context, std::uint32_t slot, prepared_environment const& prepared) {
            engine::ibl_input input{
                .prefiltered_env = prepared.environment,
                .irradiance = prepared.irradiance,
                .env_size = environment_cubemap_size,
                .env_mip_count = environment_mip_count,
                .irr_size = environment_irradiance_size,
            };
            // Only slot zero owns the LUT. Keep its storage alive while set_ibl reads the span.
            utility::vessel::vector<std::uint8_t> lut_bytes;
            if (slot == 0u) {
                auto const lut = engine::generate_brdf_lut(environment_brdf_lut_size);
                lut_bytes = engine::to_half_rg(lut);
                input.brdf_lut = lut_bytes;
                input.lut_size = environment_brdf_lut_size;
            }
            bool const applied = context.services.runtime->set_ibl(slot, input);
            context.services.renderer->reset_temporal_history();
            return applied;
        }
    } // namespace

    // Consume one request per slot between frames. Decoding and GPU waits stay outside script callbacks.
    void apply_environment_requests(managed_bind_context& context) {
        auto& state = context.environment;
        for (std::uint32_t environment_slot = 0; environment_slot < state.pending.size(); ++environment_slot) {
            auto& pending = state.pending[environment_slot];
            if (!pending) {
                continue;
            }
            std::filesystem::path request = std::move(*pending);
            pending.reset();
            auto const prepare_start = std::chrono::steady_clock::now();
            environment_cache_report cache;

            auto prepared = prepare(state, request, cache);
            if (!prepared.error.empty()) {
                deren::utility::log("environment slot {}: '{}' rejected: {} (keeping the slot's current IBL)", environment_slot,
                                    request.empty() ? "procedural sky" : request.string(), prepared.error.c_str());
            } else {

                bool const applied = upload(context, environment_slot, prepared);
                // a slot 0 request is the project's answer to "what is the environment", so the
                // fallback sky must never overwrite it later.
                if (environment_slot == 0u) {
                    state.slot0_environment_set = true;
                }
                deren::utility::log(
                    "environment slot {}: switched to '{}' in {:.1f} ms ({}){}", environment_slot,
                    request.empty() ? "procedural sky" : request.string(),
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - prepare_start).count(),
                    applied ? "uploaded" : "upload failed",
                    cache.hit            ? ", cache hit"
                    : cache.write_failed ? ", cache write failed"
                                         : ", cached");
            }
        }
    }

    void ensure_default_environment(managed_bind_context& context) {
        auto& state = context.environment;
        if (state.slot0_environment_set) {
            return;
        }
        // Try once, even if the fallback fails to bake.
        state.slot0_environment_set = true;
        auto const bake_start = std::chrono::steady_clock::now();
        environment_cache_report bake_cache;
        auto baked = prepare(state, {}, bake_cache);
        if (!baked.error.empty()) {
            deren::utility::log("fallback sky: rejected: {} (the frame keeps the furnace environment)", baked.error.c_str());
        } else {
            bool const bake_applied = upload(context, 0u, baked);
            deren::utility::log(
                "fallback sky: {} in {:.1f} ms, cache {} ({}{})", bake_applied ? "uploaded" : "upload failed",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bake_start).count(),
                bake_cache.hit ? "hit" : "miss", bake_cache.file.empty() ? "disabled" : bake_cache.file.string(),
                bake_cache.write_failed ? ", write failed" : "");
        }
    }
} // namespace deren::app::bindings
