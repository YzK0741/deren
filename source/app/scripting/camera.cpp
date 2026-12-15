module deren.app.scripting;

import deren.vstd;
import :validation;

namespace deren::app {
    scripting::script_status script_scene::get_camera(scripting::camera_state* value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.get_camera == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.get_camera(owner->host.context, value) ? scripting::script_status::success
                                                                  : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::set_camera(scripting::camera_state const* value) {
        if (value == nullptr || !std::isfinite(value->yaw_degrees) || !std::isfinite(value->pitch_degrees) ||
            !std::isfinite(value->distance) || value->distance <= 0.0F || !is_finite(value->target)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_camera == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_camera(owner->host.context, value) ? scripting::script_status::success
                                                                  : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::viewport_size(std::uint32_t* const width, std::uint32_t* const height) {
        if (width == nullptr || height == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.viewport_size == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.viewport_size(owner->host.context, *width, *height) ? scripting::script_status::success
                                                                               : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::project_point(float const* const world, float* const screen) {
        if (world == nullptr || screen == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.project_point == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.project_point(owner->host.context, world, screen) ? scripting::script_status::success
                                                                             : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::screen_ray(float const x, float const y, float* const origin,
                                                      float* const direction) {
        if (origin == nullptr || direction == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.screen_ray == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.screen_ray(owner->host.context, x, y, origin, direction) ? scripting::script_status::success
                                                                                    : scripting::script_status::script_failure;
    }
} // namespace deren::app
