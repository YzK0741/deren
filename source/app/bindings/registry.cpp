module deren.app.application;

import :bindings;
import deren.app.scripting;

namespace deren::app::bindings {
    managed_scene_host make_scene_host(managed_bind_context& context) {
        managed_scene_host host{};
        host.context = &context;
        bind_scene(host);
        bind_window(host);
        bind_camera(host);
        bind_diagnostics(host);
        bind_lighting(host);
        bind_rendering(host);
        bind_toon(host);
        bind_capture(host);
        // script_scene::asset_face_frame reads the asset cache directly. Its host slot stays null.
        return host;
    }
} // namespace deren::app::bindings
