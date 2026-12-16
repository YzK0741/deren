module deren.app.scripting;

import deren.vstd;
import :validation;
import deren.engine.render_layout;
import deren.engine.primitive;
import deren.engine.subtilis.upload;

namespace deren::app {
    scripting::script_status script_scene::set_environment_hdr(scripting::utf8_view const path,
                                                               std::uint32_t const environment_slot) {
        constexpr std::uint32_t max_path_bytes = 4096;
        if (path.length > max_path_bytes || !is_valid_string(path)) {
            return scripting::script_status::invalid_argument;
        }
        // The slot index is the engine's, not this module's: 0 is the scene-wide lane and 1..3 are the
        // per-material lanes, so the capacity comes from the layout that owns the heap slots.
        if (environment_slot >= deren::engine::render_layout::heap_environment_capacity) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_environment_hdr == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        // The host answers with the real reason (no renderer, bad slot, missing file) so managed
        // code can report it; collapsing every refusal into asset_not_found hid a missing host.
        return owner->host.set_environment_hdr(owner->host.context, std::string_view{path.data, path.length}, environment_slot);
    }

    scripting::script_status script_scene::set_exposure(float const exposure) {
        if (!in_range(exposure, 0.05f, 20.0f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_exposure == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_exposure(owner->host.context, exposure) ? scripting::script_status::success
                                                                       : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_tone_mapping(std::int32_t const mode) {
        if (mode < 0 || mode > 2) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_tone_mapping == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_tone_mapping(owner->host.context, mode) ? scripting::script_status::success
                                                                       : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_environment(float const rotation_degrees, float const strength,
                                                           std::int32_t const background, float const color_r,
                                                           float const color_g, float const color_b, float const blur) {
        if (!std::isfinite(rotation_degrees) || !in_range(strength, 0.0f, 64.0f) || background < 0 || background > 3 ||
            !in_range(color_r, 0.0f, 1.0f) || !in_range(color_g, 0.0f, 1.0f) || !in_range(color_b, 0.0f, 1.0f) ||
            !in_range(blur, 0.0f, 1.0f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_environment == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_environment(owner->host.context, rotation_degrees, strength, background, color_r, color_g,
                                           color_b, blur)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_bloom(float const intensity, float const threshold) {
        if (!in_range(intensity, 0.0f, 4.0f) || !in_range(threshold, 0.0f, 0.75f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_bloom == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_bloom(owner->host.context, intensity, threshold) ? scripting::script_status::success
                                                                                : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_fxaa(std::uint8_t const enabled, float const subpixel,
                                                    float const edge_threshold) {
        if (!in_range(subpixel, 0.0f, 1.0f) || !in_range(edge_threshold, 0.0f, 1.0f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_fxaa == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_fxaa(owner->host.context, enabled != 0, subpixel, edge_threshold)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_taa(std::uint8_t const enabled, float const blend_static,
                                                   float const blend_min) {
        if (!in_range(blend_static, 0.0f, 0.99f) || !in_range(blend_min, 0.0f, blend_static)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_taa == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_taa(owner->host.context, enabled != 0, blend_static, blend_min)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_ssao(std::uint8_t const enabled, float const radius, float const intensity,
                                                    std::uint32_t const samples) {
        if (!std::isfinite(radius) || radius < 0.0f || !in_range(intensity, 0.0f, 1.0f) || samples > 16) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_ssao == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_ssao(owner->host.context, enabled != 0, radius, intensity, samples)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_gbuffer_debug(std::uint8_t const enabled) {
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_gbuffer_debug == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_gbuffer_debug(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                                : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_clustered_lights(std::uint8_t const enabled) {
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_clustered_lights == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_clustered_lights(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_max_fps(double const fps) {
        // 0 is the documented "uncapped" value, so anything below it (and NaN, which would slip through
        // a plain comparison) is a caller error rather than a policy.
        if (!std::isfinite(fps) || fps < 0.0) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_max_fps == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_max_fps(owner->host.context, fps) ? scripting::script_status::success
                                                                 : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_toon_shading(float const steps, float const softness) {
        // The shader computes its bands from these two floats: a negative count has no meaning, and a
        // count past 32 would quantize into noise, so both are refused instead of clamped.
        if (!std::isfinite(steps) || !std::isfinite(softness) || steps < 0.0F || steps > 32.0F || softness < 0.0F ||
            softness > 1.0F) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_toon_shading == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_toon_shading(owner->host.context, steps, softness) ? scripting::script_status::success
                                                                                  : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_shadow_enabled(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_shadow_enabled == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_shadow_enabled(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                                 : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_visibility_buffer(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_visibility_buffer == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_visibility_buffer(owner->host.context, enabled != 0)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_visibility_texture_streaming(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_visibility_texture_streaming == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_visibility_texture_streaming(owner->host.context, enabled != 0)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                           : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis_error_px(float const value) {
        if (!std::isfinite(value) || value <= 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis_error_px == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis_error_px(owner->host.context, value) ? scripting::script_status::success
                                                                             : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis_hysteresis(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis_hysteresis == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis_hysteresis(owner->host.context, enabled != 0)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis_gpu_cut(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis_gpu_cut == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis_gpu_cut(owner->host.context, enabled != 0)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis_page_upload_bytes(std::uint64_t const value) {
        auto constexpr minimum = static_cast<std::uint64_t>(deren::engine::subtilis::page_arena_pool::slot_bytes);
        if (value < minimum || value > deren::engine::subtilis::page_arena_pool::max_bytes) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis_page_upload_bytes == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis_page_upload_bytes(owner->host.context, value)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_subtilis_resident_page_bytes(std::uint64_t const value) {
        auto constexpr minimum = static_cast<std::uint64_t>(deren::engine::subtilis::page_arena_pool::slot_bytes);
        if (value < minimum || value > deren::engine::subtilis::page_arena_pool::max_bytes) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_subtilis_resident_page_bytes == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_subtilis_resident_page_bytes(owner->host.context, value)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_software_raster(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_software_raster == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_software_raster(owner->host.context, enabled != 0)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_software_raster_threshold_px(float const value) {
        if (!std::isfinite(value) || value <= 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_software_raster_threshold_px == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_software_raster_threshold_px(owner->host.context, value)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_rt_shadows(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_rt_shadows == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_rt_shadows(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                              : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_rt_reflections(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_rt_reflections == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_rt_reflections(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                                  : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_rt_reflection_samples(std::uint32_t const samples) {
        if (samples < 1u || samples > 4u) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_rt_reflection_samples == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_rt_reflection_samples(owner->host.context, samples)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_rt_skin_bake(std::uint8_t const enabled) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_rt_skin_bake == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_rt_skin_bake(owner->host.context, enabled != 0) ? scripting::script_status::success
                                                                                : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::query_render_feature(std::uint32_t const feature,
                                                               std::uint8_t* const requested,
                                                               std::uint8_t* const available) {
        if (requested == nullptr || available == nullptr ||
            feature > static_cast<std::uint32_t>(scripting::render_feature::ray_tracing_reflections)) {
            return scripting::script_status::invalid_argument;
        }
        *requested = 0;
        *available = 0;
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.query_render_feature == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.query_render_feature(owner->host.context, feature, requested, available)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_upscale_filter(std::uint8_t const easu) {
        if (easu > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_upscale_filter == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_upscale_filter(owner->host.context, easu != 0) ? scripting::script_status::success
                                                                              : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_head_basis(std::uint32_t const index,
                                                          scripting::head_basis_desc const* const value) {
        if (value == nullptr || index >= deren::engine::max_game_toon_characters) {
            return scripting::script_status::invalid_argument;
        }
        auto const length_squared = [](float const(&vector)[3]) {
            return vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2];
        };
        // A frame with a null or a degenerate axis cannot be normalised, and the shader would divide by its
        // length: that is a caller error, not a value to clamp.
        if (!is_finite(value->front, 3) || !is_finite(value->right, 3) || !is_finite(value->up, 3) ||
            !is_finite(value->center, 3) || length_squared(value->front) < 1.0e-12F ||
            length_squared(value->right) < 1.0e-12F || value->captured > 1 || value->has_center > 1) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_head_basis == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_head_basis(owner->host.context, index, *value) ? scripting::script_status::success
                                                                              : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_toon_rig(scripting::toon_rig_desc const* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        scripting::toon_rig_desc rig = *value;
        // THE RIG IS ART DIRECTION, SO A NON-FINITE LANE IS A CALLER ERROR rather than a value to
        // clamp: it would ride the block into every character's shading and cannot be reasoned about
        // afterwards. The two RESERVED lanes are refused for the same reason - a caller that writes
        // them believes they do something.
        auto const finite_lanes = is_finite(rig.day, 4) && is_finite(rig.other_light, 4) && is_finite(rig.other_colour, 4) &&
                                  is_finite(rig.main_dark, 4) && is_finite(rig.rim, 4) && is_finite(rig.sss, 4) &&
                                  is_finite(rig.env, 4) && is_finite(rig.misc, 4) && is_finite(rig.shadow_softness, 4) &&
                                  is_finite(rig.reference_modes, 4);
        if (!finite_lanes || rig.reference_modes[2] != 0.0F || rig.reference_modes[3] != 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        // THE TWO CLAMPED LANES ARE THE CONFIG PARSER'S RULES (`[toon]` profile and
        // `[render] toon_shadow_softness`): the day strength is a blend weight between two whole
        // shading outcomes, the expression index selects a painted face, and the shadow ladder is a
        // discrete 0..4. The two flags are booleans the managed side may hand over as 0/1 or any
        // non-zero; both spell the same thing here. Every other lane is an artist's scale.
        rig.day[0] = std::clamp(rig.day[0], 0.0F, 1.0F);
        rig.other_colour[3] = std::clamp(rig.other_colour[3], 0.0F, 3.0F);
        rig.shadow_softness[0] = std::clamp(std::round(rig.shadow_softness[0]), 0.0F, 4.0F);
        rig.reference_modes[0] = rig.reference_modes[0] != 0.0F ? 1.0F : 0.0F;
        rig.reference_modes[1] = rig.reference_modes[1] != 0.0F ? 1.0F : 0.0F;
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.set_toon_rig == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.set_toon_rig(owner->host.context, rig) ? scripting::script_status::success
                                                                  : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::get_toon_rig(scripting::toon_rig_desc* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *value = {};
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.get_toon_rig == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.get_toon_rig(owner->host.context, *value) ? scripting::script_status::success
                                                                     : scripting::script_status::script_failure;
    }
} // namespace deren::app
