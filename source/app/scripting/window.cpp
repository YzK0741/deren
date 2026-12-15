module deren.app.scripting;

import deren.vstd;

namespace deren::app {
    scripting::script_status script_scene::set_scene_aspect(float const aspect) {
        // The game names the shape of the rectangle it shows the scene in. Zero is the explicit
        // "back to the window" value; everything else must be a usable aspect.
        if (aspect != 0.0F && (!std::isfinite(aspect) || aspect <= 0.0F)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.set_scene_aspect == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.set_scene_aspect(owner->host.context, aspect) ? scripting::script_status::success
                                                                         : scripting::script_status::script_failure;
    }

    // ABI 43: the request window controls. All five forward to the app's window; a missing host entry
    // or a host without a window (offscreen capture) is module_unavailable, so a managed UI can tell
    // "this project cannot move the window" apart from "the call failed".
    scripting::script_status script_scene::window_minimize() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.window_minimize == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.window_minimize(owner->host.context) ? scripting::script_status::success
                                                                : scripting::script_status::module_unavailable;
    }

    scripting::script_status script_scene::window_toggle_maximize() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.window_toggle_maximize == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.window_toggle_maximize(owner->host.context) ? scripting::script_status::success
                                                                       : scripting::script_status::module_unavailable;
    }

    scripting::script_status script_scene::window_is_maximized(std::uint8_t* const maximized) {
        if (maximized == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *maximized = 0;
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.window_is_maximized == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.window_is_maximized(owner->host.context, maximized) ? scripting::script_status::success
                                                                               : scripting::script_status::module_unavailable;
    }

    scripting::script_status script_scene::window_close() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.window_close == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.window_close(owner->host.context) ? scripting::script_status::success
                                                             : scripting::script_status::module_unavailable;
    }

    scripting::script_status script_scene::window_begin_drag() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.window_begin_drag == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        // The call blocks until the native move loop ends; a false answer means this platform has no
        // such loop, which is a capability gap rather than a failed request.
        return owner->host.window_begin_drag(owner->host.context) ? scripting::script_status::success
                                                                  : scripting::script_status::module_unavailable;
    }
} // namespace deren::app
