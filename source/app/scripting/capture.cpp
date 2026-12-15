module deren.app.scripting;

import deren.vstd;

namespace deren::app {
    scripting::script_status script_scene::request_screenshot() {
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.request_screenshot == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.request_screenshot(owner->host.context) ? scripting::script_status::success
                                                                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::set_capture_camera(std::uint8_t const enabled, float const position[3],
                                                              std::uint32_t const face, float const near_plane,
                                                              float const far_plane) {
        if (enabled > 1) {
            return scripting::script_status::invalid_argument;
        }
        if (enabled != 0) {
            // The cube faces are the engine's, and a camera with a broken frustum or a non-finite eye
            // would render six useless images rather than fail loudly.
            if (position == nullptr || face > 5 || !std::isfinite(position[0]) || !std::isfinite(position[1]) ||
                !std::isfinite(position[2]) || !std::isfinite(near_plane) || !std::isfinite(far_plane) || near_plane <= 0.0F ||
                far_plane <= near_plane) {
                return scripting::script_status::invalid_argument;
            }
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.set_capture_camera == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.set_capture_camera(owner->host.context, enabled, position, face, near_plane, far_plane)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }
    scripting::script_status script_scene::request_radiance_capture() {
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.request_radiance_capture == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        // A refused request means one capture is already armed: the caller asked for two frames' worth
        // of radiance and can only collect one image, which is a caller error rather than a failure.
        return owner->host.request_radiance_capture(owner->host.context) ? scripting::script_status::success
                                                                         : scripting::script_status::invalid_argument;
    }
    scripting::script_status script_scene::acquire_radiance_image(std::uint32_t* const width, std::uint32_t* const height,
                                                                  float* const rgba, std::uint32_t const float_count) {
        if (width == nullptr || height == nullptr || rgba == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.acquire_radiance_image == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.acquire_radiance_image(owner->host.context, *width, *height, rgba, float_count)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }
    scripting::script_status script_scene::reset_temporal_history() {
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.reset_temporal_history == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.reset_temporal_history(owner->host.context) ? scripting::script_status::success
                                                                       : scripting::script_status::script_failure;
    }
    scripting::script_status script_scene::write_radiance_cube(scripting::utf8_view const path, std::uint32_t const size,
                                                               float const* const pixels, std::uint32_t const float_count) {
        // The byte count is the caller's contract with the file format: six faces of size*size RGBA
        // floats. A mismatch would write a probe that decodes as garbage, so it is rejected here.
        std::uint64_t const expected = static_cast<std::uint64_t>(6) * size * size * 4;
        if (path.length == 0 || path.data == nullptr || pixels == nullptr || expected != float_count) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.write_radiance_cube == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.write_radiance_cube(owner->host.context, std::string_view(path.data, path.length), size, pixels,
                                               float_count)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }
} // namespace deren::app
