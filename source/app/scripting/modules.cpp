module;
#include <cstddef> // offsetof

module deren.app.scripting;

import deren.vstd;
import deren.scripting.managed_host;
import deren.scripting.rml_ui_api;

namespace deren::app {
    scripting::script_status script_scene::get_module(std::uint32_t const module, void const** const table,
                                                      std::uint32_t* const byte_size) {
        if (table == nullptr || byte_size == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *table = nullptr;
        *byte_size = 0;
        module_table published;
        switch (module) {
        case static_cast<std::uint32_t>(scripting::native_module::scene):
            published = get_scene_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::ui):
            published = get_ui_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::audio):
            published = get_audio_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::rml_ui):
        case static_cast<std::uint32_t>(scripting::native_module::rml_ui_extended):
            published = get_rml_ui_module(module);
            break;
        case static_cast<std::uint32_t>(scripting::native_module::node_bounds):
            published = get_node_bounds_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::node_transform):
            published = get_node_transform_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::collision):
            published = get_collision_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::asset_catalog):
            published = get_asset_catalog_module();
            break;
        case static_cast<std::uint32_t>(scripting::native_module::render_settings):
            published = get_render_settings_module();
            break;
        default:
            return scripting::script_status::module_unavailable;
        }
        if (published.status != scripting::script_status::success) {
            return published.status;
        }
        *table = published.address;
        *byte_size = published.size;
        return scripting::script_status::success;
    }

    script_scene::module_table script_scene::get_scene_module() {
        static constexpr scripting::scene_api scene_api{.get_transform = get_transform,
                                                        .set_transform = set_transform,
                                                        .try_spawn = try_spawn,
                                                        .try_despawn = try_despawn,
                                                        .create_scene_tree = create_scene_tree,
                                                        .activate_scene = activate_scene,
                                                        .get_active_scene = get_active_scene,
                                                        .deactivate_scene = deactivate_scene,
                                                        .destroy_scene_tree = destroy_scene_tree,
                                                        .create_node = create_node,
                                                        .destroy_node = destroy_node,
                                                        .get_node_transform = get_node_transform,
                                                        .set_node_transform = set_node_transform,
                                                        .set_node_visible = set_node_visible,
                                                        .list_asset = list_asset,
                                                        .load_asset = load_asset,
                                                        .release_asset = release_asset,
                                                        .bind_asset = bind_asset,
                                                        .get_camera = get_camera,
                                                        .set_camera = set_camera,
                                                        .set_environment_hdr = set_environment_hdr,
                                                        .asset_pipeline_count = asset_pipeline_count,
                                                        .asset_pipeline = asset_pipeline,
                                                        .asset_default_pipeline = asset_default_pipeline,
                                                        .set_pipeline = set_pipeline,
                                                        .set_exposure = set_exposure,
                                                        .set_tone_mapping = set_tone_mapping,
                                                        .set_environment = set_environment,
                                                        .set_sun_intensity = set_sun_intensity,
                                                        .set_bloom = set_bloom,
                                                        .set_fxaa = set_fxaa,
                                                        .set_taa = set_taa,
                                                        .set_ssao = set_ssao,
                                                        .set_gbuffer_debug = set_gbuffer_debug,
                                                        .set_sun_direction = set_sun_direction,
                                                        .set_area_light = set_area_light,
                                                        .set_clustered_lights = set_clustered_lights,
                                                        .set_point_lights = set_point_lights,
                                                        .set_material_override = set_material_override,
                                                        .set_max_fps = set_max_fps,
                                                        .set_toon_shading = set_toon_shading,
                                                        .set_shadow_enabled = set_shadow_enabled,
                                                        .asset_face_frame = asset_face_frame,
                                                        .set_head_basis = set_head_basis,
                                                        .set_capture_camera = set_capture_camera,
                                                        .request_radiance_capture = request_radiance_capture,
                                                        .acquire_radiance_image = acquire_radiance_image,
                                                        .reset_temporal_history = reset_temporal_history,
                                                        .write_radiance_cube = write_radiance_cube,
                                                        .get_animation_state = get_animation_state,
                                                        .animation_playable_count = animation_playable_count,
                                                        .animation_playable_name = animation_playable_name,
                                                        .select_animation = animation_select,
                                                        .set_animation_playing = animation_set_playing,
                                                        .set_animation_speed = animation_set_speed,
                                                        .set_animation_time = animation_set_time,
                                                        .node_child_count = node_child_count,
                                                        .node_child = node_child,
                                                        .node_name = node_name,
                                                        .get_node_flags = get_node_flags,
                                                        .set_node_flags = set_node_flags,
                                                        .reparent_node = reparent_node,
                                                        .viewport_size = viewport_size,
                                                        .project_point = project_point,
                                                        .screen_ray = screen_ray,
                                                        .query_counters = query_counters,
                                                        .gpu_timing_summary = gpu_timing_summary,
                                                        .set_toon_rig = set_toon_rig,
                                                        .get_toon_rig = get_toon_rig,
                                                        .set_node_name = set_node_name,
                                                        .set_scene_aspect = set_scene_aspect,
                                                        .window_minimize = window_minimize,
                                                        .window_toggle_maximize = window_toggle_maximize,
                                                        .window_is_maximized = window_is_maximized,
                                                        .window_close = window_close,
                                                        .window_begin_drag = window_begin_drag,
                                                        .cross_fade_animation = animation_cross_fade,
                                                        .destroy_children = destroy_children,
                                                        .destroy_children_range = destroy_children_range,
                                                        .destroy_roots = destroy_roots};
        return {.address = &scene_api, .size = static_cast<std::uint32_t>(sizeof(scene_api))};
    }

    script_scene::module_table script_scene::get_render_settings_module() {
        static constexpr scripting::render_settings_api settings{
            .set_exposure = set_exposure,
            .set_tone_mapping = set_tone_mapping,
            .set_environment = set_environment,
            .set_sun_intensity = set_sun_intensity,
            .set_bloom = set_bloom,
            .set_fxaa = set_fxaa,
            .set_taa = set_taa,
            .set_ssao = set_ssao,
            .set_gbuffer_debug = set_gbuffer_debug,
            .set_shadow_enabled = set_shadow_enabled,
            .set_clustered_lights = set_clustered_lights,
            .set_toon_shading = set_toon_shading,
            .set_visibility_buffer = set_visibility_buffer,
            .set_visibility_texture_streaming = set_visibility_texture_streaming,
            .set_subtilis = set_subtilis,
            .set_subtilis_error_px = set_subtilis_error_px,
            .set_subtilis_hysteresis = set_subtilis_hysteresis,
            .set_subtilis_gpu_cut = set_subtilis_gpu_cut,
            .set_subtilis_page_upload_bytes = set_subtilis_page_upload_bytes,
            .set_subtilis_resident_page_bytes = set_subtilis_resident_page_bytes,
            .set_software_raster = set_software_raster,
            .set_software_raster_threshold_px = set_software_raster_threshold_px,
            .set_rt_shadows = set_rt_shadows,
            .set_rt_reflections = set_rt_reflections,
            .set_rt_reflection_samples = set_rt_reflection_samples,
            .set_rt_skin_bake = set_rt_skin_bake,
            .query_feature = query_render_feature,
            .set_upscale_filter = set_upscale_filter};
        return {.address = &settings, .size = static_cast<std::uint32_t>(sizeof(settings))};
    }

    script_scene::module_table script_scene::get_rml_ui_module(std::uint32_t const module) {
        auto const* owner = current_owner();
        if (!owner || !owner->document_ui) {
            return {.status = scripting::script_status::module_unavailable};
        }
        constexpr auto extended = static_cast<std::uint32_t>(scripting::native_module::rml_ui_extended);
        return {.address = owner->document_ui,
                .size = module == extended ? static_cast<std::uint32_t>(sizeof(scripting::rml_ui_api))
                                           : static_cast<std::uint32_t>(offsetof(scripting::rml_ui_api, set_markup))};
    }
} // namespace deren::app
