module deren.app.scripting;

import deren.vstd;
import :validation;

namespace deren::app {
    void script_scene::install_ui(managed_ui_host const& host) {
        this->ui_host = host;
    }

    namespace {
        // A combo is a menu, not a data set: the fixed cap keeps the conversion off the heap and turns an
        // absurd list into invalid_argument instead of a silent truncation.
        inline constexpr std::uint32_t combo_item_capacity = 64;
    } // namespace

    scripting::script_status script_scene::ui_begin_panel(scripting::utf8_view const title, float const default_width,
                                                          float const default_height) {
        if (!is_non_empty_string(title)) {
            return scripting::script_status::invalid_argument;
        }
        if (!std::isfinite(default_width) || !std::isfinite(default_height) || default_width < 0.0F || default_height < 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.begin_panel == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.begin_panel(owner->ui_host.context, std::string_view{title.data, title.length}, default_width,
                                          default_height)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_end_panel() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.end_panel == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.end_panel(owner->ui_host.context) ? scripting::script_status::success
                                                                : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_text(scripting::utf8_view const text) {
        if (!is_valid_string(text)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.text == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.text(owner->ui_host.context, std::string_view{text.data, text.length})
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_checkbox(scripting::utf8_view const label, std::uint8_t* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (!is_valid_string(label)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.checkbox == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.checkbox(owner->ui_host.context, std::string_view{label.data, label.length}, value)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_slider(scripting::utf8_view const label, float* const value, float const minimum,
                                                     float const maximum) {
        if (value == nullptr || !std::isfinite(minimum) || !std::isfinite(maximum) || minimum > maximum) {
            return scripting::script_status::invalid_argument;
        }
        if (!is_valid_string(label)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.slider == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.slider(owner->ui_host.context, std::string_view{label.data, label.length}, value, minimum,
                                     maximum)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_vec3(scripting::utf8_view const label, float* const value, float const speed) {
        if (value == nullptr || !std::isfinite(speed) || speed <= 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        if (!is_valid_string(label)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.vec3 == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.vec3(owner->ui_host.context, std::string_view{label.data, label.length}, value, speed)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_combo(scripting::utf8_view const label, scripting::utf8_view const* const items,
                                                    std::uint32_t const count, std::int32_t* const selected) {
        if (items == nullptr || count == 0 || selected == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (!is_valid_string(label)) {
            return scripting::script_status::invalid_argument;
        }
        if (count > combo_item_capacity) {
            return scripting::script_status::invalid_argument;
        }
        std::array<std::string_view, combo_item_capacity> labels{};
        for (std::uint32_t index = 0; index < count; ++index) {
            if (!is_valid_string(items[index])) {
                return scripting::script_status::invalid_argument;
            }
            labels[index] = std::string_view{items[index].data, items[index].length};
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.combo == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.combo(owner->ui_host.context, std::string_view{label.data, label.length}, labels.data(), count,
                                    selected)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_button(scripting::utf8_view const label, std::uint8_t* const pressed) {
        if (pressed == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (!is_valid_string(label)) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.button == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.button(owner->ui_host.context, std::string_view{label.data, label.length}, pressed)
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }

    scripting::script_status script_scene::ui_wants_mouse(std::uint8_t* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (owner->ui_host.wants_mouse == nullptr) {
            return scripting::script_status::module_unavailable;
        }
        return owner->ui_host.wants_mouse(owner->ui_host.context, value) ? scripting::script_status::success
                                                                         : scripting::script_status::script_failure;
    }

    script_scene::module_table script_scene::get_ui_module() {
        // The panel table exists even when no overlay is installed: the managed side then gets
        // module_unavailable from the first widget instead of a silently empty frame.
        static constexpr scripting::ui_api ui_api{
            .begin_panel = ui_begin_panel,
            .end_panel = ui_end_panel,
            .text = ui_text,
            .checkbox = ui_checkbox,
            .slider = ui_slider,
            .vec3 = ui_vec3,
            .combo = ui_combo,
            .button = ui_button,
            .wants_mouse = ui_wants_mouse,
        };
        return {.address = &ui_api, .size = static_cast<std::uint32_t>(sizeof(ui_api))};
    }
} // namespace deren::app
