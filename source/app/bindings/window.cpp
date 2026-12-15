module deren.app.application;

import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.app.glfw;

namespace deren::app::bindings {
    namespace {
        // Offscreen captures have a GLFW wrapper without a native handle.
        glfw_window* active_window(void* opaque) {
            auto* context = static_cast<managed_bind_context*>(opaque);
            auto* window = context ? context->services.window : nullptr;
            return window && window->native_handle() ? window : nullptr;
        }

        auto set_managed_window_minimize(void* opaque) -> bool {
            auto* const window = active_window(opaque);
            if (window == nullptr) {
                return false;
            }
            window->minimize_window();
            return true;
        }

        auto set_managed_window_toggle_maximize(void* opaque) -> bool {
            auto* const window = active_window(opaque);
            if (window == nullptr) {
                return false;
            }
            window->toggle_maximize_window();
            return true;
        }

        auto get_managed_window_is_maximized(void* opaque, std::uint8_t* maximized) -> bool {
            auto* const window = active_window(opaque);
            if (window == nullptr || maximized == nullptr) {
                return false;
            }
            *maximized = window->is_maximized_window() ? 1 : 0;
            return true;
        }

        auto set_managed_window_close(void* opaque) -> bool {
            auto* const window = active_window(opaque);
            if (window == nullptr) {
                return false;
            }
            window->request_close();
            return true;
        }

        auto set_managed_window_begin_drag(void* opaque) -> bool {
            auto* const window = active_window(opaque);
            if (window == nullptr) {
                return false;
            }
            return window->begin_window_drag();
        }
    } // namespace

    void bind_window(managed_scene_host& host) {
        host.window_minimize = set_managed_window_minimize;
        host.window_toggle_maximize = set_managed_window_toggle_maximize;
        host.window_is_maximized = get_managed_window_is_maximized;
        host.window_close = set_managed_window_close;
        host.window_begin_drag = set_managed_window_begin_drag;
    }
} // namespace deren::app::bindings
