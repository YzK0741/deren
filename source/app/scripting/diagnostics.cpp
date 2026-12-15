module deren.app.scripting;

import deren.vstd;

namespace deren::app {
    scripting::script_status script_scene::query_counters(scripting::diagnostic_counters* const counters) {
        if (counters == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *counters = {};
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.counters == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->host.counters(owner->host.context, *counters) ? scripting::script_status::success
                                                                    : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::gpu_timing_summary(scripting::utf8_view* const text) {
        if (text == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *text = {};
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->host.gpu_timing_summary == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        std::string_view borrowed;
        if (!owner->host.gpu_timing_summary(owner->host.context, borrowed)) {
            return scripting::script_status::script_failure;
        }
        *text = {.data = borrowed.data(), .length = static_cast<std::uint32_t>(borrowed.size())};
        return scripting::script_status::success;
    }
} // namespace deren::app
