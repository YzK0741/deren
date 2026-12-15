module deren.app.scripting;

import deren.vstd;
import :validation;
import deren.engine.primitive;

namespace deren::app {
    scripting::script_status script_scene::set_sun_intensity(float const scale) {
        if (!in_range(scale, 0.0f, 3.0f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_sun_intensity == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_sun_intensity(owner->host.context, scale) ? scripting::script_status::success
                                                                         : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_sun_direction(float const x, float const y, float const z) {
        // The runtime silently ignores a zero or non-finite vector; a managed script gets told instead.
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || x * x + y * y + z * z <= 1e-12f) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_sun_direction == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_sun_direction(owner->host.context, x, y, z) ? scripting::script_status::success
                                                                           : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_area_light(float const centre_x, float const centre_y, float const centre_z,
                                                          float const half, std::uint8_t const irradiance, float const axis_x,
                                                          float const axis_y, float const axis_z, float const penumbra) {
        // half <= 0 clears the emitter, so the axis is only meaningful for a live one.
        if (!std::isfinite(centre_x) || !std::isfinite(centre_y) || !std::isfinite(centre_z) || !std::isfinite(half) ||
            !std::isfinite(penumbra) || penumbra < 0.0f) {
            return scripting::script_status::invalid_argument;
        }
        if (half > 0.0f && (!std::isfinite(axis_x) || !std::isfinite(axis_y) || !std::isfinite(axis_z) ||
                            axis_x * axis_x + axis_y * axis_y + axis_z * axis_z <= 1e-12f)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_area_light == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_area_light(owner->host.context, centre_x, centre_y, centre_z, half, irradiance != 0, axis_x,
                                          axis_y, axis_z, penumbra)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_point_lights(scripting::point_light_desc const* const lights,
                                                            std::uint32_t const count) {
        // The count is the caller's contract with the light UBO: the engine has a fixed array, and
        // silently truncating a rig would drop the lights the author put last. A null array with a
        // non-zero count is a broken span rather than an empty set, so it is rejected too.
        if (count > deren::engine::max_punctual_lights || (count != 0 && lights == nullptr)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_point_lights == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_point_lights(owner->host.context, lights, count) ? scripting::script_status::success
                                                                                : scripting::script_status::invalid_argument;
    }
} // namespace deren::app
