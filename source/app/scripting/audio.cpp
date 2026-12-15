module deren.app.scripting;

import deren.vstd;
import deren.scripting.audio_host;

namespace deren::app {
    script_scene::module_table script_scene::get_audio_module() {
        return {.address = &scripting::audio_host::table(), .size = static_cast<std::uint32_t>(sizeof(scripting::audio_api))};
    }
} // namespace deren::app
