module;
#include <toml++/toml.hpp>

module deren.application_configuration;
import deren.vstd;
import deren.utility.shared;

import deren.utility;

namespace deren::app_config {
    namespace {
        /// A TOML INTEGER IS 64-BIT and several settings fields are 32. `static_cast<std::int32_t>` is a modulo
        /// conversion, so 2^32 + 2 arrives at a later range check looking like a perfectly valid 2 - the value
        /// was out of range, but nothing downstream could see it. Saturating instead keeps an out-of-range
        /// integer out of range, where the rule that holds the range (the sanity clamp at the end of
        /// `load_settings` or its documented fallback) can reject it. Where no later rule holds a bound, validate
        /// the 64-bit value at the call site instead of saturating into a value nobody asked for (see
        /// `[render] window_width`).
        constexpr std::int32_t saturating_int32(std::int64_t const value) noexcept {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(value, std::numeric_limits<std::int32_t>::min(),
                                                                      std::numeric_limits<std::int32_t>::max()));
        }

        // The Subtilis page arena uses 64 KiB slots and 32-bit byte offsets in its page table.
        // Keep parsed budgets inside the range the arena can actually address.
        constexpr std::int64_t subtilis_page_slot_bytes = 64ll << 10;
        constexpr std::int64_t subtilis_page_arena_max_bytes =
            (std::int64_t{0xFFFFFFFF} / subtilis_page_slot_bytes + 1) * subtilis_page_slot_bytes;

        /// THREE NUMBERS OR NOTHING: parses a three-component vector or colour into a temporary and commits it
        /// only when every component is a finite number. Writing component by component would leave a
        /// half-applied value - this config's first number next to the default's second - which is a light
        /// direction or a colour nobody asked for, with nothing in the logs to say it happened.
        /// Append every key in @p table that is not in @p allowed. The prefix makes a nested report
        /// (`render.window_widht`) usable on its own, rather than forcing the reader back into the file to
        /// discover which table the key belonged to.
        void append_unknown_keys(toml::table const& table, std::string_view prefix,
                                 std::initializer_list<std::string_view> allowed, std::vector<std::string>& unknown) {
            for (auto const& [key, value] : table) {
                std::string_view const name = key.str();
                bool known = false;
                for (std::string_view const candidate : allowed) {
                    if (candidate == name) {
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    unknown.push_back(prefix.empty() ? std::string(name) : std::format("{}.{}", prefix, name));
                }
            }
        }

        [[nodiscard]] std::string join_keys(std::vector<std::string> const& keys) {
            std::string joined;
            for (std::size_t i = 0; i < keys.size(); ++i) {
                if (i != 0) {
                    joined += ", ";
                }
                joined += keys[i];
            }
            return joined;
        }

        /// The schema of a scene/config file. This is deliberately a separate list from the `get` calls
        /// below: the parser answers "what does this key mean", while this answers "did the author spell a
        /// key this build knows". Keeping the list here means a new setting cannot be parsed and forgotten
        /// by the validator without both appearing in the same review.
        void collect_unknown_scene_keys(toml::table const& table, std::vector<std::string>& unknown) {
            append_unknown_keys(table, "",
                                {"model", "asset", "paths", "render", "toon", "reflection_probe", "lighting", "gui", "scene",
                                 "debug", "experimental"},
                                unknown);

            if (auto const* paths = table.get_as<toml::table>("paths")) {
                append_unknown_keys(*paths, "paths", {"shaders_dir", "model_dir", "asset_library", "screenshot_dir"}, unknown);
            }
            if (auto const* render = table.get_as<toml::table>("render")) {
                // `camera_fit`, `animation_time`, `game_toon_copies` and `background_glb` are accepted but NOT
                // parsed here: older configs still spell them, and the managed host owns the behaviour they
                // used to select, so this module only keeps them legal in the schema (the same rule as
                // `[lighting] environment_hdr`). An old file therefore loads without an unknown-key warning.
                append_unknown_keys(*render, "render",
                                    {"window_width",
                                     "window_height",
                                     "window_title",
                                     "dark_window_frame",
                                     "borderless_window",
                                     "vsync",
                                     "max_fps",
                                     "clear_color",
                                     "exposure",
                                     "tone_mapping",
                                     "sun_intensity",
                                     "shadow",
                                     "rt_shadows",
                                     "rt_reflections",
                                     "rt_reflection_cloth",
                                     "rt_reflection_strength",
                                     "rt_reflection_samples",
                                     "rt_reflection_materials",
                                     "animation_time",
                                     "camera_fit",
                                     "shadow_cascades",
                                     "shadow_cascade_blend",
                                     "toon_shadow_softness",
                                     "shadow_bias_constant",
                                     "shadow_bias_slope",
                                     "clustered_lights",
                                     "shadow_map_size",
                                     "ssao",
                                     "ssao_radius",
                                     "ssao_intensity",
                                     "ssao_samples",
                                     "fxaa",
                                     "fxaa_subpixel",
                                     "fxaa_edge_threshold",
                                     "bloom",
                                     "bloom_intensity",
                                     "bloom_threshold",
                                     "render_scale",
                                     "upscale",
                                     "taa",
                                     "taa_blend_static",
                                     "taa_blend_min",
                                     "character_forward",
                                     "game_toon",
                                     "game_toon_copies",
                                     "background_glb",
                                     "offscreen"},
                                    unknown);
            }
            if (auto const* toon = table.get_as<toml::table>("toon")) {
                append_unknown_keys(*toon, "toon", {"profile"}, unknown);
            }
            if (auto const* probe = table.get_as<toml::table>("reflection_probe")) {
                append_unknown_keys(*probe, "reflection_probe",
                                    {"enabled", "asset", "position", "box_min", "box_max", "fade", "gain"}, unknown);
            }
            if (auto const* lighting = table.get_as<toml::table>("lighting")) {
                // `environment_hdr` is accepted but NOT parsed here: its value belongs to the managed host
                // (`source/scripting/managed/Api/project_config.cs` reads it and calls
                // `global_environment.try_set_hdr`), so this module only keeps the key legal in the schema.
                append_unknown_keys(
                    *lighting, "lighting",
                    {"sun_direction", "environment_hdr", "profile", "environment_background", "environment_color"}, unknown);
            }
            if (auto const* debug = table.get_as<toml::table>("debug")) {
                append_unknown_keys(*debug, "debug",
                                    {"grid_side", "furnace", "unlit", "gbuffer_debug", "gbuffer_channel", "rt_mask_bake",
                                     "rt_skin_bake", "gpu_timings", "validation_layers", "async_present", "demo_lights",
                                     "demo_light_radius", "demo_light_range"},
                                    unknown);
            }
            if (auto const* experimental = table.get_as<toml::table>("experimental")) {
                append_unknown_keys(*experimental, "experimental",
                                    {"visibility_buffer", "visibility_texture_streaming", "subtilis", "subtilis_error_px",
                                     "subtilis_hysteresis", "subtilis_gpu_cut", "subtilis_page_upload_bytes",
                                     "subtilis_resident_page_bytes", "software_raster", "software_raster_threshold_px"},
                                    unknown);
            }
            if (auto const* gui = table.get_as<toml::table>("gui")) {
                append_unknown_keys(*gui, "gui",
                                    {"show", "panel_width", "panel_height", "rml_document", "rml_font", "rml_fallback_font"},
                                    unknown);
            }
            if (auto const* scene = table.get_as<toml::table>("scene")) {
                append_unknown_keys(*scene, "scene", {"objects"}, unknown);
                if (auto const* objects = scene->get_as<toml::array>("objects")) {
                    for (auto const& element : *objects) {
                        if (auto const* object = element.as_table()) {
                            append_unknown_keys(*object, "scene.objects[]",
                                                {"name",
                                                 "model",
                                                 "asset",
                                                 "script",
                                                 "spawn_slot",
                                                 "position",
                                                 "rotation",
                                                 "scale",
                                                 "visible",
                                                 "cast_shadow",
                                                 "ray_tracing_shadow",
                                                 "ray_tracing_reflection",
                                                 "pipeline",
                                                 "environment",
                                                 "material_override",
                                                 "tint",
                                                 "metallic_scale",
                                                 "roughness_scale",
                                                 "emissive_scale",
                                                 "animation",
                                                 "animation_speed",
                                                 "animation_playing"},
                                                unknown);
                        }
                    }
                }
            }
        }

        void collect_unknown_project_keys(toml::table const& manifest, std::vector<std::string>& unknown) {
            append_unknown_keys(manifest, "", {"project", "paths", "scripts", "input", "game", "export"}, unknown);
            if (auto const* exported = manifest.get_as<toml::table>("export")) {
                append_unknown_keys(*exported, "export", {"include"}, unknown);
            }
            if (auto const* game = manifest.get_as<toml::table>("game")) {
                append_unknown_keys(*game, "game", {"scene"}, unknown);
            }
            if (auto const* project = manifest.get_as<toml::table>("project")) {
                append_unknown_keys(*project, "project", {"name", "main_scene"}, unknown);
            }
            if (auto const* paths = manifest.get_as<toml::table>("paths")) {
                append_unknown_keys(*paths, "paths", {"asset_library"}, unknown);
            }
            if (auto const* scripts = manifest.get_as<toml::table>("scripts")) {
                append_unknown_keys(*scripts, "scripts", {"assembly"}, unknown);
            }
            if (auto const* input = manifest.get_as<toml::table>("input")) {
                append_unknown_keys(*input, "input", {"actions"}, unknown);
            }
        }

        void read_finite_vec3(toml::table const& source, char const* key, deren::utility::vessel::array<float, 3>& target) {
            toml::node const* node = source.get(key);
            if (node == nullptr) {
                return;
            }
            toml::array const* values = node->as_array();
            if (values == nullptr || values->size() != target.size()) {
                return;
            }
            deren::utility::vessel::array<float, 3> parsed = {};
            for (std::size_t i = 0; i < values->size(); ++i) {
                std::optional<double> const component = (*values)[i].value<double>();
                if (!component || !std::isfinite(*component) || std::abs(*component) > std::numeric_limits<float>::max()) {
                    return;
                }
                parsed[i] = static_cast<float>(*component);
            }
            target = parsed;
        }

        /// A TOML FLOAT CAN BE `nan` OR `+inf`/`-inf` AND ALL OF THEM PARSE FINE, so every scalar reader
        /// has to say what it does with one. `std::clamp` is not that answer: every comparison against a
        /// NaN is false, so it hands the NaN straight back - and one reaching a frame UBO, a shader
        /// constant or a pacing divisor poisons everything that reads it. A non-finite number (or one
        /// that cannot narrow to float) therefore leaves the compiled-in default, like a missing key.
        std::optional<float> finite_scalar(toml::node const* node) {
            if (node == nullptr) {
                return std::nullopt;
            }
            std::optional<double> const value = node->value<double>();
            if (!value || !std::isfinite(*value) || std::abs(*value) > std::numeric_limits<float>::max()) {
                return std::nullopt;
            }
            return static_cast<float>(*value);
        }

        /// `finite_scalar` with the documented range enforced, IN DOUBLE SPACE (see the toon reader's
        /// `day_strength` remark: clamping before the narrowing means a finite number larger than float
        /// holds arrives as the bound instead of as the +inf a float clamp would then have to rescue).
        std::optional<float> finite_clamped(toml::node const* node, double lo, double hi) {
            std::optional<double> const value = node == nullptr ? std::nullopt : node->value<double>();
            if (!value || !std::isfinite(*value)) {
                return std::nullopt;
            }
            return static_cast<float>(std::clamp(*value, lo, hi));
        }

        /// Resolve a profile path named by a config: absolute paths are taken as written, relative ones are
        /// resolved against the config file's directory so a project stays relocatable (and so the answer does
        /// not depend on the process's current directory, which nothing here controls).
        std::filesystem::path resolve_profile_path(std::string_view const config_path, std::string_view const profile) {
            std::filesystem::path named{std::string(profile)};
            if (named.is_absolute()) {
                return named;
            }
            std::filesystem::path const config{std::string(config_path)};
            return config.has_parent_path() ? config.parent_path() / named : named;
        }
    } // namespace

    app_settings load_settings(std::string_view const path) {
        app_settings settings = {};

        // toml++ parses to a parse_result when exceptions are disabled; operator bool reports
        // success and error() carries the message
        toml::parse_result const parsed = toml::parse_file(path);
        if (!parsed) {
            deren::utility::log("app_config: cannot load '{}': {}", path, parsed.error().description());
            return settings; // config_file stays empty -> caller falls back to defaults
        }
        toml::table const& table = parsed.table();

        // Dump every key the file actually carried, so "which config was loaded and what did it say" is
        // answerable from the log alone. A key that is missing from this dump fell back to the compiled-in
        // default - which is precisely what made a frame-rate cap look like a no-op: the file that was
        // loaded (the one next to the executable, not the one being edited) simply had no max_fps key.
        {
            deren::utility::vessel::ostringstream dumped;
            dumped << table;
            deren::utility::log("app_config: '{}' contents:\n{}", path, dumped.str());
        }
        {
            std::vector<std::string> unknown;
            collect_unknown_scene_keys(table, unknown);
            if (!unknown.empty()) {
                deren::utility::log(
                    "app_config: '{}' has unknown key(s): {} (ignored; use the project command for strict validation)", path,
                    join_keys(unknown));
            }
        }

        settings.config_file = path;
        // read keys only when present: absent keys keep the struct defaults (an empty model /
        // grid_side = 0 also mean "not specified" to the caller)
        if (toml::node const* node = table.get("model")) {
            if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                settings.model = *value;
            }
        }
        if (toml::node const* node = table.get("asset")) {
            if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                settings.asset = *value;
            }
        }
        if (toml::table const* paths = table.get_as<toml::table>("paths")) {
            if (toml::node const* node = paths->get("shaders_dir")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.paths.shaders_dir = *value;
                }
            }
            if (toml::node const* node = paths->get("model_dir")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.paths.model_dir = *value;
                }
            }
            if (toml::node const* node = paths->get("asset_library")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.paths.asset_library = *value;
                }
            }

            if (toml::node const* node = paths->get("screenshot_dir")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.paths.screenshot_dir = *value;
                }
            }
        }

        if (toml::table const* render = table.get_as<toml::table>("render")) {
            if (toml::node const* node = render->get("window_width")) {
                // A SIZE THAT DOES NOT FIT int32 IS "NOT STATED": the field keeps the compiled default, the same
                // fallback the sanity clamp at the end of this function applies to a non-positive size. Checking
                // the 64-bit value before the narrowing is what stops 2^32 + 5000 from becoming a plausible 5000.
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>();
                    value && *value > 0 && *value <= std::numeric_limits<std::int32_t>::max()) {
                    settings.render.window_width = static_cast<std::int32_t>(*value);
                }
            }
            if (toml::node const* node = render->get("window_height")) {
                // See `window_width`: an oversized height keeps the default rather than panicking at creation.
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>();
                    value && *value > 0 && *value <= std::numeric_limits<std::int32_t>::max()) {
                    settings.render.window_height = static_cast<std::int32_t>(*value);
                }
            }
            settings.render.dark_window_frame = (*render)["dark_window_frame"].value_or(false);
            settings.render.borderless_window = (*render)["borderless_window"].value_or(false);
            if (toml::node const* node = render->get("window_title")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.render.window_title = *value;
                }
            }
            if (toml::node const* node = render->get("vsync")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.vsync = *value;
                }
            }
            if (toml::node const* node = render->get("max_fps")) {
                // TOML integers are not doubles: max_fps = 60 must work as written, so try both.
                // The second local is `integer_value`, not a second `value`: it would hide the one declared
                // in the first condition and MSVC /W4 reports that as C4456, an error under /WX.
                if (std::optional<double> const value = node->value<double>(); value && std::isfinite(*value)) {
                    settings.render.max_fps = *value;
                } else if (std::optional<std::int64_t> const integer_value = node->value<std::int64_t>()) {
                    settings.render.max_fps = static_cast<double>(*integer_value);
                }
            }
            if (toml::node const* node = render->get("clear_color")) {
                if (toml::array const* color = node->as_array()) {
                    // THE SLOT IS THE ELEMENT'S INDEX, not the count of channels accepted so far: a rejected
                    // (non-finite) channel used to leave `i` behind, so `[nan, 0.25, 0.3]` wrote 0.25 into red
                    // and shifted the whole colour. A poisoned channel now keeps its own default in place.
                    //
                    // A COLOUR IS THREE NUMBERS OR IT IS NOT A COLOUR. A 1- or 2-element array used to fill the
                    // channels it carried and leave the rest at the compiled default, so `clear_color = [0.5]`
                    // quietly produced a half-red background the user never described - and nothing in the log
                    // said the rest of the value came from somewhere else. The documented contract is RGB, so a
                    // wrong length now leaves the whole default, with one line saying why (the same rule
                    // `read_finite_vec3` applies to every other vector in this file).
                    if (color->size() != settings.render.clear_color.size()) {
                        deren::utility::log(
                            "app_config: clear_color needs exactly 3 channels (RGB), got {}; keeping the default",
                            color->size());
                    } else {
                        for (std::size_t i = 0; i < color->size(); ++i) {
                            // finite_clamped, not finite_scalar: the contract is "RGB in 0..1", so a value
                            // outside that range is outside the documented range and is clamped into it, the
                            // way `exposure` and `sun_intensity` are. A non-finite channel still keeps its own
                            // default (clamping cannot rescue a NaN: every comparison against one is false).
                            if (std::optional<float> const channel = finite_clamped(&(*color)[i], 0.0, 1.0)) {
                                settings.render.clear_color[i] = *channel;
                            }
                        }
                    }
                }
            }
            if (auto v = (*render)["exposure"].value<double>()) {
                settings.render.exposure = std::isfinite(*v) ? static_cast<float>(std::clamp(*v, 0.05, 20.0)) : 1.0f;
            }
            if (auto v = (*render)["tone_mapping"].value<std::int64_t>()) {
                settings.render.tone_mapping = (*v >= 0 && *v <= 2) ? static_cast<std::int32_t>(*v) : 0;
            }
            if (toml::node const* node = render->get("sun_intensity")) {
                if (std::optional<float> const value = finite_clamped(node, 0.0, 3.0)) {
                    settings.render.sun_intensity = *value;
                }
            }
            if (toml::node const* node = render->get("shadow")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.shadow = *value;
                }
            }
            if (toml::node const* node = render->get("rt_shadows")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.rt_shadows = *value;
                }
            }
            if (toml::node const* node = render->get("rt_reflections")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.rt_reflections = *value;
                }
            }
            if (toml::node const* node = render->get("rt_reflection_cloth")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.rt_reflection_cloth = *value;
                }
            }
            if (toml::node const* node = render->get("rt_reflection_strength")) {
                // clamp cannot reject a NaN (both comparisons are false), and a NaN would reach the
                // push-lane quantization as an undefined float-to-uint conversion: keep the default.
                if (std::optional<float> const value = finite_clamped(node, 0.0, 1.0)) {
                    settings.render.rt_reflection_strength = *value;
                }
            }
            if (toml::node const* node = render->get("rt_reflection_samples")) {
                // INTEGERS AND FLOATS: TOML authors write `2` and `2.0` for the same knob. Accept both, round
                // floats to the nearest whole ray, and clamp to the supported 1..4 range. The float clamp runs
                // IN DOUBLE SPACE, before `std::lround`, because `std::lround(1e300)` used to be a domain error
                // (the rounded result is unspecified outside `long long`'s range). A non-finite float is ignored
                // rather than converted, for the same reason as the strength lane above.
                if (node->is_floating_point()) {
                    if (std::optional<double> const value = node->value<double>(); value && std::isfinite(*value)) {
                        settings.render.rt_reflection_samples =
                            static_cast<std::uint32_t>(std::lround(std::clamp(*value, 1.0, 4.0)));
                    }
                } else if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    settings.render.rt_reflection_samples = static_cast<std::uint32_t>(std::clamp<std::int64_t>(*value, 1, 4));
                }
            }
            if (toml::node const* node = render->get("rt_reflection_materials")) {
                if (toml::array const* names = node->as_array()) {
                    deren::utility::vessel::string joined;
                    for (toml::node const& name : *names) {
                        if (std::optional<std::string_view> const value = name.value<std::string_view>()) {
                            if (!joined.empty()) {
                                joined.push_back(',');
                            }
                            joined.append(value->data(), value->size());
                        }
                    }
                    settings.render.rt_reflection_materials = std::move(joined);
                }
            }
            if (toml::node const* node = render->get("shadow_cascades")) {
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    // The 1..4 check (and its fallback log line) is at the end of this function; saturating
                    // keeps a 64-bit value out of range on the way there instead of wrapping it into a valid 2.
                    settings.render.shadow_cascades = saturating_int32(*value);
                }
            }
            if (toml::node const* node = render->get("shadow_cascade_blend")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.shadow_cascade_blend = *value;
                }
            }
            if (toml::node const* node = render->get("toon_shadow_softness")) {
                // FLOAT OR INTEGER: the five levels are a small ladder and both spellings read naturally in a
                // config file, while toml11 keeps integers and floats in separate types - so both are asked
                // for. Rounding and clamping happen in `analyse_config`, with the log line.
                if (std::optional<std::int64_t> const integral = node->value<std::int64_t>()) {
                    settings.render.toon_shadow_softness = static_cast<float>(*integral);
                } else if (std::optional<double> const real = node->value<double>()) {
                    // NOT `finite_scalar`: the ladder's analyser rounds and clamps this into 0..4 and turns a
                    // NaN into the shipped level, so an infinity is meant to land on an end of the ladder.
                    settings.render.toon_shadow_softness = static_cast<float>(*real);
                }
            }
            if (toml::node const* node = render->get("shadow_bias_constant")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.shadow_bias_constant = *value;
                }
            }
            if (toml::node const* node = render->get("shadow_bias_slope")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.shadow_bias_slope = *value;
                }
            }
            if (toml::node const* node = render->get("clustered_lights")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.clustered_lights = *value;
                }
            }
            if (toml::node const* node = render->get("shadow_map_size")) {
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    // Saturated before the narrowing, like grid_side: a raw cast is a modulo conversion, so
                    // `shadow_map_size = 4294969344` arrived at the 256..8192 check as a plausible 2048 and
                    // was accepted as if the file had said so. Saturation makes it a clearly out-of-range
                    // number, which the check rejects (and reports) below.
                    settings.render.shadow_map_size = saturating_int32(*value);
                }
            }
            if (toml::node const* node = render->get("ssao")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.ssao = *value;
                }
            }
            if (toml::node const* node = render->get("ssao_radius")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.ssao_radius = *value;
                }
            }
            if (toml::node const* node = render->get("ssao_intensity")) {
                if (std::optional<float> const value = finite_clamped(node, 0.0, 8.0)) {
                    settings.render.ssao_intensity = *value;
                }
            }
            if (toml::node const* node = render->get("ssao_samples")) {
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    // The 1..16 check (and its fallback log line) is at the end of this function; see
                    // `shadow_cascades`.
                    settings.render.ssao_samples = saturating_int32(*value);
                }
            }
            if (toml::node const* node = render->get("fxaa")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.fxaa = *value;
                }
            }
            if (toml::node const* node = render->get("bloom")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.bloom = *value;
                }
            }
            if (toml::node const* node = render->get("render_scale")) {
                // NO RANGE HERE: `clamp_render_scale` owns [0.1, 1.0] (render_layout.cppm), so a value
                // outside it still reports and corrects there instead of being silently rewritten twice.
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.render_scale = *value;
                }
            }
            if (toml::node const* node = render->get("upscale")) {
                if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                    settings.render.upscale = *value;
                }
            }
            if (toml::node const* node = render->get("taa")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.taa = *value;
                }
            }
            if (toml::node const* node = render->get("taa_blend_static")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.taa_blend_static = *value;
                }
            }
            if (toml::node const* node = render->get("taa_blend_min")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.render.taa_blend_min = *value;
                }
            }
            if (toml::node const* node = render->get("character_forward")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.character_forward = *value;
                }
            }
            // THE GAME-SHADER MODEL'S SELECTOR ([render] game_toon): the `.spv` the character stage's fragment
            // half comes from - see `deren::vulkan::runtime::game_toon_pipeline_name`. A plain boolean:
            // `node->value<bool>()` failing leaves the default.
            if (toml::node const* node = render->get("game_toon")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.render.game_toon = *value;
                }
            }
            if (toml::node const* node = render->get("offscreen")) {
                if (auto value = node->value<bool>()) {
                    settings.render.offscreen = *value;
                }
            }
        }

        // ---- THE DEBUG TABLE ([debug]) ----
        //
        // Developer instruments rather than preferences: repro knobs, verification modes and stress switches.
        // They live here so `[render]` stays "what a project would choose"; a missing key is the compiled
        // default, and a key of the wrong type leaves the default in place (the rule `[render]` follows).
        //
        // NO LEGACY PLACEMENT: these keys were moved out of `[render]` (and `grid_side` out of the top level)
        // deliberately, and the parser now agrees with the strict project schema - a debug key written in
        // `[render]` is not a debug key any more. Migrating a config is a one-line move into this table.
        toml::table const* const debug_table = table.get_as<toml::table>("debug");
        auto const debug_source = [&](char const* key) -> toml::node const* {
            return debug_table != nullptr ? debug_table->get(key) : nullptr;
        };
        {
            auto read_bool = [&](char const* key, bool& target) {
                if (toml::node const* node = debug_source(key)) {
                    if (std::optional<bool> const value = node->value<bool>()) {
                        target = *value;
                    }
                }
            };
            read_bool("furnace", settings.render.furnace);
            read_bool("unlit", settings.render.unlit);
            read_bool("gbuffer_debug", settings.render.gbuffer_debug);
            read_bool("rt_mask_bake", settings.render.rt_mask_bake);
            read_bool("rt_skin_bake", settings.render.rt_skin_bake);
            read_bool("gpu_timings", settings.render.gpu_timings);
            read_bool("validation_layers", settings.render.validation_layers);
            read_bool("async_present", settings.render.async_present);
            if (toml::node const* node = debug_source("gbuffer_channel")) {
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    // Saturated like grid_side: a modulo cast turns 2^32 + 1 into the valid-looking channel 1,
                    // which draws a real channel instead of the one the file asked for. The range itself is
                    // the pass's (gbuffer_debug_pass::set_channel clamps to its declared channel count), so
                    // this reader only has to stop inventing a plausible value.
                    settings.render.gbuffer_channel = saturating_int32(*value);
                }
            }
            if (toml::node const* grid_side_node = debug_source("grid_side")) {
                if (std::optional<std::int64_t> const value = grid_side_node->value<std::int64_t>()) {
                    // The documented range is 0..90 (the instancing stress test reserves side*side transforms) and
                    // the sanity clamp at the end of this function caps it; saturating here keeps 2^32 + 1 from
                    // narrowing to a plausible 1 before that cap runs.
                    settings.grid_side = saturating_int32(*value);
                }
            }
            if (toml::node const* node = debug_source("demo_lights")) {
                if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                    // Saturated for the same reason as grid_side: the 0..max_demo_lights clamp below runs on
                    // the narrowed value, so 2^32 used to arrive as a plausible 0 and 2^32 + 1 as 1.
                    settings.lighting.demo_lights = saturating_int32(*value);
                }
            }
            // The generated lights' geometry (see the struct's note): a radius and a range, both as
            // fractions of the scene radius, whose defaults are the helix this mode has always used.
            for (auto const& [key, target] : {
                     std::pair{"demo_light_radius", &settings.lighting.demo_light_radius},
                     std::pair{"demo_light_range", &settings.lighting.demo_light_range},
                 }) {
                if (toml::node const* node = debug_source(key)) {
                    if (std::optional<float> const value = finite_scalar(node)) {
                        *target = *value;
                    }
                }
            }
        }

        // ---- THE EXPERIMENTAL TABLE ([experimental]) ----
        //
        // The research lanes: visibility buffer, Subtilis and the software rasteriser. Bucketed apart from
        // `[render]` because they are not a shipped look but work in progress, and a config that carries them
        // is a measurement rather than a project's preferences. Like `[debug]`, the old `[render]` placement
        // is NOT honoured any more: the strict schema and the parser now agree on where a lane may be declared.
        toml::table const* const experimental_table = table.get_as<toml::table>("experimental");
        auto const experimental_source = [&](char const* key) -> toml::node const* {
            return experimental_table != nullptr ? experimental_table->get(key) : nullptr;
        };
        {
            auto read_bool = [&](char const* key, bool& target) {
                if (toml::node const* node = experimental_source(key)) {
                    if (std::optional<bool> const value = node->value<bool>()) {
                        target = *value;
                    }
                }
            };
            read_bool("visibility_buffer", settings.render.visibility_buffer);
            read_bool("visibility_texture_streaming", settings.render.visibility_texture_streaming);
            read_bool("subtilis", settings.render.subtilis);
            read_bool("subtilis_hysteresis", settings.render.subtilis_hysteresis);
            read_bool("subtilis_gpu_cut", settings.render.subtilis_gpu_cut);
            read_bool("software_raster", settings.render.software_raster);
            if (auto const* node = experimental_source("subtilis_error_px")) {
                if (auto value = node->value<double>(); value && std::isfinite(*value) && *value > 0 &&
                                                        *value <= std::numeric_limits<float>::max() &&
                                                        static_cast<float>(*value) > 0) {
                    settings.render.subtilis_error_px = static_cast<float>(*value);
                }
            }
            if (auto const* node = experimental_source("software_raster_threshold_px")) {
                if (auto value = node->value<double>(); value && std::isfinite(*value) && *value > 0 &&
                                                        *value <= std::numeric_limits<float>::max() &&
                                                        static_cast<float>(*value) > 0) {
                    settings.render.software_raster_threshold_px = static_cast<float>(*value);
                }
            }
            auto const read_subtilis_page_budget = [&](char const* key, std::uint64_t& target) {
                auto const* node = experimental_source(key);
                if (node == nullptr) {
                    return;
                }
                auto const value = node->value<std::int64_t>();
                if (!value || *value <= 0) {
                    return;
                }
                auto const clamped = std::clamp(*value, subtilis_page_slot_bytes, subtilis_page_arena_max_bytes);
                if (clamped != *value) {
                    deren::utility::log("app_config: {} {} is outside the Subtilis page arena range [{}, {}], clamping", key,
                                        *value, subtilis_page_slot_bytes, subtilis_page_arena_max_bytes);
                }
                target = static_cast<std::uint64_t>(clamped);
            };
            read_subtilis_page_budget("subtilis_page_upload_bytes", settings.render.subtilis_page_upload_bytes);
            read_subtilis_page_budget("subtilis_resident_page_bytes", settings.render.subtilis_resident_page_bytes);
        }

        // ---- THE TOON LIGHT RIG ([toon]) ----
        //
        // A separate TABLE rather than more keys under `[render]`, because these are the CHARACTER stage's art
        // direction rather than the frame's render settings - and because they belong together: they are the
        // lanes of one block (`deren::vulkan::toon_rig`), and a reader who moves one of them wants to see the others.
        // THE RIG COMES FROM A PROFILE FILE ([toon] profile): one key naming a TOML file whose top-level keys
        // are the lanes below. The lanes are NOT read from `[toon]` itself any more - the strict schema accepts
        // only `profile` there and the parser now agrees, so a rig is always one file that can be copied.
        std::optional<toml::table> toon_table;
        if (toml::table const* toon_section = table.get_as<toml::table>("toon")) {
            if (std::optional<std::string_view> const profile = (*toon_section)["profile"].value<std::string_view>()) {
                std::filesystem::path const profile_path = resolve_profile_path(path, *profile);
                toml::parse_result parsed_profile = toml::parse_file(profile_path.string());
                if (!parsed_profile) {
                    deren::utility::log("app_config: cannot load the toon profile '{}': {}", profile_path.string(),
                                        parsed_profile.error().description());
                } else {
                    toon_table.emplace(std::move(parsed_profile.table()));
                }
            }
        }
        if (toml::table const* toon = toon_table ? &*toon_table : nullptr) {
            for (auto const& [key, target] : {
                     std::pair{"head_light_day0", &settings.toon.head_light_day0},
                     std::pair{"head_light_day1", &settings.toon.head_light_day1},
                     std::pair{"env_strength", &settings.toon.env_strength},
                     std::pair{"env_rotation", &settings.toon.env_rotation},
                     std::pair{"specular_strength", &settings.toon.specular_strength},
                     std::pair{"diffuse_blend_effect", &settings.toon.diffuse_blend_effect},
                     std::pair{"rim_area", &settings.toon.rim_area},
                     std::pair{"rim_strength", &settings.toon.rim_strength},
                     std::pair{"rim_nolxz_strength", &settings.toon.rim_nolxz_strength},
                     std::pair{"backlight_strength", &settings.toon.backlight_strength},
                 }) {
                if (toml::node const* node = toon->get(key)) {
                    // A NON-FINITE NUMBER IS NOT A SCALE, and neither is a finite one too large for float:
                    // both would ride the rig's lanes into the shader, so the key keeps the compiled default.
                    if (std::optional<float> const value = finite_scalar(node)) {
                        *target = *value;
                    }
                }
            }
            // THE DAY STRENGTH IS CLAMPED rather than trusted, because it is a blend weight between two whole
            // shading outcomes: a value above 1 would extrapolate past the sun's state and a negative one
            // past the head light's, and neither is a look anybody asked for. Every other rig number is a scale
            // whose useful range is the artist's. The clamp runs in double space, BEFORE the narrowing, so a
            // finite number larger than float can hold arrives as 1 instead of as the +inf a float clamp would
            // then have to rescue; a non-finite one is not a weight at all and keeps the compiled default.
            if (std::optional<double> const value = (*toon)["day_strength"].value<double>(); value && std::isfinite(*value)) {
                settings.toon.day_strength = static_cast<float>(std::clamp(*value, 0.0, 1.0));
            }
            auto shape_control = [&](char const* key, float lo, float hi) {
                auto value = (*toon)[key].value<double>();
                return value && std::isfinite(*value)
                           ? static_cast<float>(std::clamp(*value, static_cast<double>(lo), static_cast<double>(hi)))
                           : 0.f;
            };
            settings.toon.nose_shadow_reduction = shape_control("nose_shadow_reduction", 0, 1);
            settings.toon.hair_highlight_width = shape_control("hair_highlight_width", 0, 1);
            settings.toon.hair_highlight_shift = shape_control("hair_highlight_shift", -1, 1);
            settings.toon.hair_masked_highlights = (*toon)["hair_masked_highlights"].is_boolean() &&
                                                   (*toon)["hair_masked_highlights"].value<bool>().value_or(false);
            settings.toon.face_angular_sdf =
                (*toon)["face_angular_sdf"].is_boolean() && (*toon)["face_angular_sdf"].value<bool>().value_or(false);
            // THE EMOTION TYPE IS AN ATLAS CELL INDEX, not a scale: 0 keeps the face's albedo and 1..3 pick
            // one of the other three `_EmotionMap` cells. The shader turns the number into a uv cell through
            // `frac`/`floor`, so a value outside 0..3 would sample outside the atlas instead of reading back as a
            // bad number; the documented range is enforced here, and a non-finite one keeps the default 0.
            if (std::optional<double> const value = (*toon)["emotion_type"].value<double>(); value && std::isfinite(*value)) {
                settings.toon.emotion_type = static_cast<float>(std::clamp(*value, 0.0, 3.0));
            }
            // THREE NUMBERS OR NOTHING, the rule the sun's direction already follows: a partly-specified colour
            // would mix this config's components with the default's, which is a colour nobody asked for.
            for (auto const& [key, target] : {
                     std::pair{"head_light_colour", &settings.toon.head_light_colour},
                     std::pair{"sun_dark_colour", &settings.toon.sun_dark_colour},
                 }) {
                read_finite_vec3(*toon, key, *target);
            }
        }
        if (auto const* probe = table.get_as<toml::table>("reflection_probe")) {
            auto& r = settings.reflection_probe;
            r.enabled = (*probe)["enabled"].value_or(false);
            if (auto v = (*probe)["asset"].value<std::string_view>()) {
                r.asset = *v;
            }
            auto vec = [&](char const* key, auto& target) {
                if (!probe->contains(key)) {
                    return;
                }
                // EVERY COMPONENT IS SANITISED, not just the first. The NaN sentinel is how an unusable
                // probe tells `set_local_probe` to refuse it, and a value that is not three finite numbers
                // must not leave a plausible half-vector behind: marking only `target[0]` left `[NaN, 0, 0]`
                // for a two-element array, and a non-finite component written explicitly (`[inf, 0, 0]`)
                // sailed through as an infinity because only the *missing* case was checked. Both are now
                // the same answer - three NaNs - so whatever reads a single channel (the log, a future
                // consumer, a test) cannot report a number the file never supplied.
                float const nan = std::numeric_limits<float>::quiet_NaN();
                deren::utility::vessel::array<float, 3> parsed = {nan, nan, nan};
                // A component list that parses part way must not leave the good prefix behind (a file that
                // said [1.0, inf, 2.0] is not "1.0, NaN, NaN"): one failure discards the whole array below.
                bool complete = true;
                if (toml::array const* values = probe->get_as<toml::array>(key);
                    values != nullptr && values->size() == parsed.size()) {
                    for (std::size_t i = 0; i < parsed.size(); ++i) {
                        std::optional<double> const component = (*values)[i].value<double>();
                        if (!component || !std::isfinite(*component) ||
                            std::abs(*component) > std::numeric_limits<float>::max()) {
                            complete = false;
                            break;
                        }
                        parsed[i] = static_cast<float>(*component);
                    }
                } else {
                    complete = false; // present, but not an array of three numbers
                }
                if (!complete) {
                    parsed = {nan, nan, nan};
                }
                target = parsed;
            };
            vec("position", r.position);
            vec("box_min", r.minimum);
            vec("box_max", r.maximum);
            // `fade`/`gain` take the same sentinel for a non-finite or non-numeric value: the defaults are
            // only used when the key is absent, so a stated-but-unusable number cannot silently become the
            // default and make a broken probe look like a deliberate one.
            auto scalar = [&](char const* key, float fallback) {
                if (!probe->contains(key)) {
                    return fallback;
                }
                std::optional<double> const value = (*probe)[key].value<double>();
                if (!value || !std::isfinite(*value) || std::abs(*value) > std::numeric_limits<float>::max()) {
                    return std::numeric_limits<float>::quiet_NaN();
                }
                return static_cast<float>(*value);
            };
            r.fade = scalar("fade", r.fade);
            r.gain = scalar("gain", r.gain);
        }
        // THE ENVIRONMENT AND AREA-LIGHT PROFILE ([lighting] profile): the numeric IBL knobs and the reference
        // package's area light are calibrated together, so they live in a TOML file named by one key. `[lighting]`
        // also permits project-local background overrides. The key `environment_hdr`, whose
        // value belongs to the managed host (see collect_unknown_scene_keys). Other calibration
        // values continue to come from the profile.
        toml::table const* const lighting_section = table.get_as<toml::table>("lighting");
        if (lighting_section != nullptr) {
            // Three numbers or nothing (see `read_finite_vec3`): a partly-specified direction would silently mix
            // this config's components with the default's, which is a light nobody asked for and no way to see it.
            read_finite_vec3(*lighting_section, "sun_direction", settings.lighting.sun_direction);
        }
        std::optional<toml::table> lighting_table;
        if (lighting_section != nullptr) {
            if (std::optional<std::string_view> const profile = (*lighting_section)["profile"].value<std::string_view>()) {
                std::filesystem::path const profile_path = resolve_profile_path(path, *profile);
                toml::parse_result parsed_profile = toml::parse_file(profile_path.string());
                if (!parsed_profile) {
                    deren::utility::log("app_config: cannot load the lighting profile '{}': {}", profile_path.string(),
                                        parsed_profile.error().description());
                } else {
                    lighting_table.emplace(std::move(parsed_profile.table()));
                }
            }
        }
        if (toml::table const* lighting = lighting_table ? &*lighting_table : nullptr) {
            // `environment_intensity` is deliberately NOT read: it was the bake-time multiplier for an
            // equirectangular `.hdr`, the bake left the app, and nothing consumed the value afterwards.
            // A profile that still carries the key parses fine - the key is simply ignored.
            if (auto v = (*lighting)["environment_rotation"].value<double>()) {
                settings.lighting.environment_rotation =
                    std::isfinite(*v) ? static_cast<float>(std::remainder(*v, 360.0)) : 0.0f;
            }
            if (auto v = (*lighting)["environment_strength"].value<double>()) {
                settings.lighting.environment_strength =
                    std::isfinite(*v) ? static_cast<float>(std::clamp(*v, 0.0, 64.0)) : 1.0f;
            }
            if (auto v = (*lighting)["environment_blur"].value<double>()) {
                settings.lighting.environment_blur = std::isfinite(*v) ? static_cast<float>(std::clamp(*v, 0.0, 1.0)) : 0.5f;
            }
            if (auto v = (*lighting)["environment_background"].value<std::int64_t>()) {
                settings.lighting.environment_background = *v >= 0 && *v <= 3 ? static_cast<std::int32_t>(*v) : 0;
            }
            // The area light (see the struct's note for the manifest these keys come from). The two vectors take
            // exactly the shape sun_direction takes, and for the same reason: three numbers or nothing, because a
            // partly-specified vector would mix this config's components with the default's and put a light
            // somewhere nobody asked for.
            auto const read_vec3 = [](toml::table const& source, char const* key,
                                      deren::utility::vessel::array<float, 3>& target) {
                if (toml::node const* node = source.get(key)) {
                    if (toml::array const* values = node->as_array(); values != nullptr && values->size() == target.size()) {
                        for (std::size_t i = 0; i < values->size(); ++i) {
                            if (std::optional<double> const component = (*values)[i].value<double>()) {
                                target[i] = static_cast<float>(*component);
                            }
                        }
                    }
                }
            };
            read_vec3(*lighting, "environment_color", settings.lighting.environment_color);
            for (auto& v : settings.lighting.environment_color) {
                v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.18f;
            }
            read_vec3(*lighting, "area_light_position", settings.lighting.area_light_position);
            read_vec3(*lighting, "area_light_target", settings.lighting.area_light_target);
            for (auto const& [key, target] : {
                     std::pair{"area_light_size", &settings.lighting.area_light_size},
                     std::pair{"area_light_power", &settings.lighting.area_light_power},
                     std::pair{"area_light_intensity", &settings.lighting.area_light_intensity},
                     std::pair{"area_light_softness", &settings.lighting.area_light_softness},
                 }) {
                if (toml::node const* node = lighting->get(key)) {
                    if (std::optional<float> const value = finite_scalar(node)) {
                        *target = *value;
                    }
                }
            }
            for (auto const& [key, target] : {
                     std::pair{"area_light_irradiance", &settings.lighting.area_light_irradiance},
                     std::pair{"area_light_shadow", &settings.lighting.area_light_shadow},
                 }) {
                if (toml::node const* node = lighting->get(key)) {
                    if (std::optional<bool> const value = node->value<bool>()) {
                        *target = *value;
                    }
                }
            }
        }

        if (lighting_section != nullptr) {
            if (auto const mode = (*lighting_section)["environment_background"].value<std::int64_t>();
                mode && *mode >= 0 && *mode <= 3) {
                settings.lighting.environment_background = static_cast<std::int32_t>(*mode);
            }
            read_finite_vec3(*lighting_section, "environment_color", settings.lighting.environment_color);
            for (auto& component : settings.lighting.environment_color) {
                component = std::clamp(component, 0.0f, 1.0f);
            }
        }

        if (toml::table const* gui = table.get_as<toml::table>("gui")) {
            if (auto value = (*gui)["rml_document"].value<std::string>()) {
                settings.gui.rml_document = *value;
            }
            if (auto value = (*gui)["rml_font"].value<std::string>()) {
                settings.gui.rml_font = *value;
            }
            if (auto value = (*gui)["rml_fallback_font"].value<std::string>()) {
                settings.gui.rml_fallback_font = *value;
            }

            if (toml::node const* node = gui->get("show")) {
                if (std::optional<bool> const value = node->value<bool>()) {
                    settings.gui.show = *value;
                }
            }
            // THE PANEL SIZE IS PIXELS, which are floats (ImGui takes them as such, and DPI scaling makes
            // 380.5 a meaningful size). Reading only `value<std::int64_t>()` silently ignored a fractional
            // size and kept the default, so a DPI-scaled config did not do what it said. finite_scalar takes
            // the numeric branch of the TOML node, so a plain integer still reads as before.
            if (toml::node const* node = gui->get("panel_width")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.gui.panel_width = *value;
                }
            }
            if (toml::node const* node = gui->get("panel_height")) {
                if (std::optional<float> const value = finite_scalar(node)) {
                    settings.gui.panel_height = *value;
                }
            }
        }

        if (toml::table const* scene = table.get_as<toml::table>("scene")) {
            // `[[scene.objects]]`: an ordered list of placements for the ONE loaded model. Absent or empty
            // keeps the historic single-object import; the list is capped because each entry builds a full
            // hierarchy in memory and draws its submeshes.
            if (toml::array const* objects = scene->get_as<toml::array>("objects")) {
                auto const read_vec3 = [](toml::table const& source, char const* key,
                                          deren::utility::vessel::array<float, 3>& target) {
                    if (toml::node const* node = source.get(key)) {
                        if (toml::array const* values = node->as_array();
                            values != nullptr && values->size() == target.size()) {
                            deren::utility::vessel::array<float, 3> parsed = target;
                            for (std::size_t i = 0; i < values->size(); ++i) {
                                std::optional<double> const component = (*values)[i].value<double>();
                                if (!component.has_value()) {
                                    return; // a partly numeric vector is not a vector: keep the default
                                }
                                parsed[i] = static_cast<float>(*component);
                            }
                            target = parsed;
                        }
                    }
                };
                for (toml::node const& element : *objects) {
                    if (static_cast<std::size_t>(settings.scene.objects.size()) >= max_scene_objects) {
                        deren::utility::log("app_config: more than {} [[scene.objects]] entries, ignoring the rest",
                                            max_scene_objects);
                        break;
                    }
                    toml::table const* source = element.as_table();
                    if (source == nullptr) {
                        deren::utility::log("app_config: [[scene.objects]] entry {} is not a table, ignored",
                                            settings.scene.objects.size());
                        continue;
                    }
                    scene_object_settings object = {};
                    if (toml::node const* node = source->get("name")) {
                        if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                            object.name = *value;
                        }
                    }
                    if (toml::node const* node = source->get("model")) {
                        if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                            object.model = *value;
                        }
                    }
                    if (toml::node const* node = source->get("asset")) {
                        if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                            object.asset = *value;
                        }
                    }
                    if (toml::node const* node = source->get("script")) {
                        object.script.emplace(node->value<std::string_view>().value_or(""));
                    }
                    if (toml::node const* node = source->get("spawn_slot")) {
                        object.spawn_slot = node->value<bool>().value_or(false);
                    }
                    read_vec3(*source, "position", object.position);
                    read_vec3(*source, "rotation", object.rotation);
                    read_vec3(*source, "scale", object.scale);
                    if (toml::node const* node = source->get("visible")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.visible = *value;
                        }
                    }
                    if (toml::node const* node = source->get("cast_shadow")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.cast_shadow = *value;
                        }
                    }
                    // Backward compatibility: an object that opted out of the shadow map was also absent from
                    // the RT structures before the two flags existed. Follow `cast_shadow` unless a key says
                    // otherwise, so an old config keeps its old RT presence while the keys can decouple them.
                    object.ray_tracing_shadow = object.cast_shadow;
                    object.ray_tracing_reflection = object.cast_shadow;
                    if (toml::node const* node = source->get("ray_tracing_shadow")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.ray_tracing_shadow = *value;
                        }
                    }
                    if (toml::node const* node = source->get("ray_tracing_reflection")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.ray_tracing_reflection = *value;
                        }
                    }
                    if (toml::node const* node = source->get("pipeline")) {
                        if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                            if (*value == "default") {
                                object.pipeline = 0;
                            } else if (*value == "pbr") {
                                object.pipeline = 1;
                            } else if (*value == "unlit") {
                                object.pipeline = 2;
                            } else if (*value == "game_toon") {
                                object.pipeline = 3;
                            } else if (*value == "gaussian") {
                                object.pipeline = 4;
                            } else {
                                deren::utility::log("app_config: [[scene.objects]] entry {} has unknown pipeline '{}' (default "
                                                    "| pbr | unlit | game_toon | gaussian), using default",
                                                    settings.scene.objects.size(), *value);
                            }
                        }
                    }
                    if (toml::node const* node = source->get("environment")) {
                        if (std::optional<std::string_view> const value = node->value<std::string_view>()) {
                            object.environment = *value;
                        }
                    }
                    if (toml::node const* node = source->get("material_override")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.material_override = *value;
                        }
                    }
                    read_vec3(*source, "tint", object.tint);
                    if (toml::node const* node = source->get("metallic_scale")) {
                        if (std::optional<float> const value = finite_scalar(node)) {
                            object.metallic_scale = *value;
                        }
                    }
                    if (toml::node const* node = source->get("roughness_scale")) {
                        if (std::optional<float> const value = finite_scalar(node)) {
                            object.roughness_scale = *value;
                        }
                    }
                    if (toml::node const* node = source->get("emissive_scale")) {
                        if (std::optional<float> const value = finite_scalar(node)) {
                            object.emissive_scale = *value;
                        }
                    }
                    if (toml::node const* node = source->get("animation")) {
                        if (std::optional<std::int64_t> const value = node->value<std::int64_t>()) {
                            // A clipping index, not a count: it is narrowed here and resolved against the
                            // imported clip list after the scene loads, so a wrapping cast could turn an
                            // absurd 64-bit number into a plausible index and play the wrong clip.
                            object.animation = saturating_int32(*value);
                        }
                    }
                    if (toml::node const* node = source->get("animation_speed")) {
                        if (std::optional<float> const value = finite_scalar(node)) {
                            object.animation_speed = *value;
                        }
                    }
                    if (toml::node const* node = source->get("animation_playing")) {
                        if (std::optional<bool> const value = node->value<bool>()) {
                            object.animation_playing = *value;
                        }
                    }
                    bool sanitised = false;
                    for (float& component : object.position) {
                        if (!std::isfinite(component)) {
                            component = 0.0f;
                            sanitised = true;
                        } else {
                            component = std::clamp(component, -1.0e5f, 1.0e5f);
                        }
                    }
                    for (float& component : object.rotation) {
                        if (!std::isfinite(component)) {
                            component = 0.0f;
                            sanitised = true;
                        } else {
                            component = std::clamp(component, -3.6e4f, 3.6e4f);
                        }
                    }
                    for (float& component : object.scale) {
                        if (!std::isfinite(component)) {
                            component = 1.0f;
                            sanitised = true;
                        } else {
                            component = std::clamp(component, 0.01f, 1000.0f);
                        }
                    }
                    for (float& component : object.tint) {
                        if (!std::isfinite(component)) {
                            component = 1.0f;
                            sanitised = true;
                        } else {
                            component = std::clamp(component, 0.0f, 4.0f);
                        }
                    }
                    auto const sanitise_scale = [&sanitised](float& value) {
                        if (!std::isfinite(value)) {
                            value = 1.0f;
                            sanitised = true;
                        } else {
                            value = std::clamp(value, 0.0f, 10.0f);
                        }
                    };
                    sanitise_scale(object.metallic_scale);
                    sanitise_scale(object.roughness_scale);
                    sanitise_scale(object.emissive_scale);
                    if (!std::isfinite(object.animation_speed)) {
                        object.animation_speed = 1.0f;
                        sanitised = true;
                    } else {
                        object.animation_speed = std::clamp(object.animation_speed, 0.0f, 8.0f);
                    }
                    object.animation = std::clamp(object.animation, 0, 255);
                    object.pipeline = std::clamp(object.pipeline, 0, 4);
                    if (object.spawn_slot) {
                        object.visible = false;
                        // The RT geometry set is built from the initial scene visibility.
                        // Keep reusable slots out of the RT instance masks.
                        object.ray_tracing_shadow = false;
                        object.ray_tracing_reflection = false;
                    }
                    if (sanitised) {
                        deren::utility::log("app_config: [[scene.objects]] entry {} had non-finite/out-of-range transform "
                                            "components, sanitised",
                                            settings.scene.objects.size());
                    }
                    deren::utility::log(
                        "app_config: scene object {} '{}' model '{}' asset '{}' position [{:.3f}, {:.3f}, {:.3f}], rotation "
                        "[{:.1f}, {:.1f}, {:.1f}] deg, scale [{:.3f}, {:.3f}, {:.3f}], visible {}, cast_shadow {}, "
                        "ray_tracing_shadow {}, ray_tracing_reflection {}, pipeline {}, environment '{}', material_override "
                        "{}, animation {}, speed {:.2f}, playing {}",
                        settings.scene.objects.size(), object.name, object.model, object.asset, object.position[0],
                        object.position[1], object.position[2], object.rotation[0], object.rotation[1], object.rotation[2],
                        object.scale[0], object.scale[1], object.scale[2], object.visible, object.cast_shadow,
                        object.ray_tracing_shadow, object.ray_tracing_reflection, object.pipeline, object.environment,
                        object.material_override, object.animation, object.animation_speed, object.animation_playing);
                    settings.scene.objects.push_back(object);
                }
            }
        }

        // Sanity-clamp numeric settings: negative/absurd values would break window/swapchain
        // creation or reserve huge buffers. Non-positive window sizes fall back to the defaults;
        // grid_side is capped (the instancing stress reserves side*side transforms).
        if (settings.render.window_width <= 0) {
            settings.render.window_width = 1080;
        }
        if (settings.render.window_height <= 0) {
            settings.render.window_height = 960;
        }
        settings.gui.panel_width = std::max(settings.gui.panel_width, 0.0f); // 0 = ImGui auto-size
        settings.gui.panel_height = std::max(settings.gui.panel_height, 0.0f);
        settings.grid_side = std::clamp(settings.grid_side, 0, 90);
        if (settings.render.shadow_cascades < 1 || settings.render.shadow_cascades > 4) {
            deren::utility::log("app_config: invalid shadow_cascades {} (use 1..4), falling back to 3",
                                settings.render.shadow_cascades);
            settings.render.shadow_cascades = 3;
        }
        if (settings.render.shadow_map_size < 256 || settings.render.shadow_map_size > 8192) {
            deren::utility::log("app_config: invalid shadow_map_size {} (use 256..8192), falling back to 2048",
                                settings.render.shadow_map_size);
            settings.render.shadow_map_size = 2048;
        }
        // THE TOON SHADOW SOFTNESS LADDER ([render] toon_shadow_softness, 0..4): rounded to the nearest level
        // and clamped into the range, with ONE log line whenever either happened - so a config that asks for
        // 2.4 or 7 renders as a level the user can read back, rather than silently. 0 is the shipped lookup
        // and the default; the value reaches the shader through `deren::vulkan::toon_rig`'s ninth lane, and the one
        // call site that reads it is the shadow lookup inside `toon_diffuse` (`source/shaders/toon/character_forward.slang`).
        //
        // NAN IS HANDLED HERE BECAUSE `std::clamp` CANNOT HANDLE IT, which is the whole reason this block is not
        // one line: clamp's comparison form returns its first argument unchanged when both comparisons are
        // false, and for NaN both ARE false - so `clamp(round(nan), 0, 4)` is still NaN. That NaN then rides
        // the rig lane into the shader's `int(clamp(floor(level + 0.5), 0.0, 4.0))`, and `int(NaN)` is
        // UNDEFINED in SPIR-V: it may land on any level, including one whose dynamic PCF loop is long enough to
        // hang the GPU. TOML can spell `nan`, so this is reachable rather than theoretical. A NaN is read as
        // "no level stated" (0, the shipped lookup) and gets its log line, kept distinct from the
        // round/clamp line so the two cannot be confused after the fact. THE INFINITIES ARE NOT FOLDED INTO
        // THAT CASE: `round(+inf)` stays `+inf` and clamps to the top of the ladder exactly as a very large
        // finite number would, and `-inf` clamps to the bottom.
        {
            float const requested = settings.render.toon_shadow_softness;
            bool const not_a_number = std::isnan(requested);
            float const clamped = std::clamp(not_a_number ? 0.0f : std::round(requested), 0.0f, 4.0f);
            if (not_a_number) {
                deren::utility::log("app_config: toon_shadow_softness is not a number (nan), using 0 (0 = shipped 3x3 PCF)");
            } else if (clamped != requested) {
                deren::utility::log(
                    "app_config: toon_shadow_softness {} -> {} (0 = shipped 3x3 PCF, 1..4 = wider soft kernels)", requested,
                    clamped);
            }
            settings.render.toon_shadow_softness = clamped;
        }
        if (settings.render.ssao_samples < 1 || settings.render.ssao_samples > 16) {
            deren::utility::log("app_config: invalid ssao_samples {} (use 1..16), falling back to 8",
                                settings.render.ssao_samples);
            settings.render.ssao_samples = 8;
        }
        settings.render.ssao_radius = std::clamp(settings.render.ssao_radius, 0.0f, 100.0f);
        settings.render.ssao_intensity = std::clamp(settings.render.ssao_intensity, 0.0f, 1.0f);
        // The area light's numbers. A negative size/power means "no such emitter" rather than a negative
        // one, a negative multiplier would give a negative radiance (a light that sucks photons out of the
        // frame), and a NaN or infinity in ANY of them travels straight into the light UBO and then into every
        // pixel - the same failure mode task-91 found for `toon_shadow_softness`. `!(x >= 0)` is the NaN test.
        if (!(settings.lighting.area_light_size >= 0.0f)) {
            deren::utility::log(
                "app_config: invalid area_light_size {} (use a finite value >= 0), falling back to 0 (no area light)",
                settings.lighting.area_light_size);
            settings.lighting.area_light_size = 0.0f;
        }
        if (!(settings.lighting.area_light_power >= 0.0f)) {
            deren::utility::log("app_config: invalid area_light_power {} (use a finite value >= 0), falling back to 0",
                                settings.lighting.area_light_power);
            settings.lighting.area_light_power = 0.0f;
        }
        if (!(settings.lighting.area_light_intensity >= 0.0f)) {
            deren::utility::log("app_config: invalid area_light_intensity {} (use a finite value >= 0), falling back to 1",
                                settings.lighting.area_light_intensity);
            settings.lighting.area_light_intensity = 1.0f;
        }
        if (!(settings.lighting.area_light_softness >= 0.0f)) {
            deren::utility::log(
                "app_config: invalid area_light_softness {} (use a finite value >= 0), falling back to 0 (automatic penumbra)",
                settings.lighting.area_light_softness);
            settings.lighting.area_light_softness = 0.0f;
        }
        for (auto const& [key, target] : {
                 std::pair{"area_light_position", &settings.lighting.area_light_position},
                 std::pair{"area_light_target", &settings.lighting.area_light_target},
             }) {
            for (std::size_t i = 0; i < target->size(); ++i) {
                if (!std::isfinite((*target)[i])) {
                    deren::utility::log("app_config: invalid {}[{}] (use finite numbers), falling back to 0", key, i);
                    (*target)[i] = 0.0f;
                }
            }
        }
        if (settings.lighting.area_light_size > 0.0f && !(settings.lighting.area_light_power > 0.0f)) {
            // Not an error (the user may be stripping the key light without deleting its geometry), but it is
            // never what someone means, and the symptom - a frame lit only by the environment - looks like a
            // broken area light rather than a zero power.
            deren::utility::log("app_config: area_light_size {} with area_light_power {}: the main light contributes nothing",
                                settings.lighting.area_light_size, settings.lighting.area_light_power);
        }
        if (settings.lighting.demo_lights < 0 || settings.lighting.demo_lights > static_cast<std::int32_t>(max_demo_lights)) {
            deren::utility::log("app_config: invalid demo_lights {} (use 0..{}), clamping", settings.lighting.demo_lights,
                                max_demo_lights);
            settings.lighting.demo_lights =
                std::clamp(settings.lighting.demo_lights, 0, static_cast<std::int32_t>(max_demo_lights));
        }
        return settings;
    }

    area_light_derived derive_area_light(lighting_settings const& lighting,
                                         deren::utility::vessel::array<float, 3> const& scene_origin) {
        constexpr float pi = 3.14159265358979323846f;
        area_light_derived derived = {};

        // size <= 0 is the OFF switch AND the byte-identical contract: nothing below runs, `derived` stays
        // zero-filled, the caller writes a zero light_ubo pair and leaves the sun exactly as configured.
        if (!(lighting.area_light_size > 0.0f)) {
            return derived;
        }

        // position/target are relative to the AUTHOR'S ORIGIN (the feet / the ground - see the key notes), so
        // world = scene_origin + key. That is what makes the reference package's numbers copyable verbatim.
        derived.world_centre = {
            scene_origin[0] + lighting.area_light_position[0],
            scene_origin[1] + lighting.area_light_position[1],
            scene_origin[2] + lighting.area_light_position[2],
        };
        deren::utility::vessel::array<float, 3> const world_target = {
            scene_origin[0] + lighting.area_light_target[0],
            scene_origin[1] + lighting.area_light_target[1],
            scene_origin[2] + lighting.area_light_target[2],
        };

        auto const normalised = [](deren::utility::vessel::array<float, 3> const& direction) {
            float const length_sq = direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2];
            if (!(length_sq > 0.0f)) {
                return deren::utility::vessel::array<float, 3>{0.0f, 0.0f, 0.0f};
            }
            float const inverse_length = 1.0f / std::sqrt(length_sq);
            return deren::utility::vessel::array<float, 3>{direction[0] * inverse_length, direction[1] * inverse_length,
                                                           direction[2] * inverse_length};
        };

        // The direction the frame's ONE light gets: from the author's origin towards the emitter. This is what
        // makes the reference package's soft box the sun - main.cpp hands it to runtime.set_sun_direction while
        // the emitter contributes energy (`area_light_irradiance`).
        deren::utility::vessel::array<float, 3> const origin_to_light = {
            derived.world_centre[0] - scene_origin[0],
            derived.world_centre[1] - scene_origin[1],
            derived.world_centre[2] - scene_origin[2],
        };
        // The emitter's normal, i.e. the side that emits: centre -> target. It is the penumbra's direction
        // (the second UBO lane's xyz) and the axis the shadow is offset along - see `calc_shadow_area`.
        deren::utility::vessel::array<float, 3> const to_target = {
            world_target[0] - derived.world_centre[0],
            world_target[1] - derived.world_centre[1],
            world_target[2] - derived.world_centre[2],
        };
        deren::utility::vessel::array<float, 3> const to_light = normalised(origin_to_light);
        deren::utility::vessel::array<float, 3> const axis = normalised(to_target);
        if ((to_light[0] == 0.0f && to_light[1] == 0.0f && to_light[2] == 0.0f) ||
            (axis[0] == 0.0f && axis[1] == 0.0f && axis[2] == 0.0f)) {
            // An emitter AT the author's origin (no direction to light) or aimed at itself (no emitting side).
            // There is no honest direction to hand the sun, so the area light stays off: a zero light_ubo pair
            // is the only answer that cannot invent a frame.
            deren::utility::log(
                "app_config: area light at [{}, {}, {}] with target [{}, {}, {}] has no usable direction, ignoring it",
                lighting.area_light_position[0], lighting.area_light_position[1], lighting.area_light_position[2],
                lighting.area_light_target[0], lighting.area_light_target[1], lighting.area_light_target[2]);
            return derived;
        }

        derived.half = 0.5f * lighting.area_light_size;
        derived.axis = axis;
        derived.to_light_dir = to_light;
        // The emitter's Lambertian radiance: its power over its emitting area, divided by pi because a
        // Lambertian emitter radiates into a hemisphere with a cosine falloff. 4000 W over a 30 m side = 1.41471.
        derived.radiance = lighting.area_light_intensity * lighting.area_light_power /
                           (pi * lighting.area_light_size * lighting.area_light_size);
        // The penumbra is a WORLD radius in metres, not an angle: a 30 m emitter 15.8 m away subtends most of a
        // hemisphere, so its shadow's edge is soft by metres. `0.05 * size / |position - target|` is the rough
        // heuristic v1 freezes (it grows with the source and shrinks with its distance); an explicit softness
        // replaces it, and area_light_shadow = false asks for a hard edge.
        //
        // THE DISTANCE IS MEASURED TO THE TARGET, NOT TO THE AUTHOR'S ORIGIN (spec 2:47, the F2 correction):
        // the heuristic is about how far the light travels to what it is AIMED at. The two agree for the
        // shipping keys, whose target is the origin itself (|[-3, 15, 4]| = 15.811388 => 0.094868 m), and part
        // company as soon as the emitter aims somewhere else.
        float const distance_to_target =
            std::sqrt(to_target[0] * to_target[0] + to_target[1] * to_target[1] + to_target[2] * to_target[2]);
        // An if/else rather than one nested conditional: `shadow ? (softness > 0 ? softness : heuristic) : 0`
        // is the same expression, but clang-tidy's readability-avoid-nested-conditional-operator rejects a
        // conditional used as a sub-expression of another under --warnings-as-errors. Found on the merge
        // commit (2026-10-02, CI run 36953918715): clang-tidy is the one gate the local loop does not run,
        // because it needs compile_commands.json and the MSYS2 clang-tidy. It is reproduced and fixed here.
        derived.penumbra = 0.0f;
        if (lighting.area_light_shadow) {
            derived.penumbra = lighting.area_light_softness > 0.0f
                                   ? lighting.area_light_softness
                                   : 0.05f * lighting.area_light_size / std::max(distance_to_target, 1e-3f);
        }
        derived.enabled = true;
        return derived;
    }

    bool wants_model_dialog(app_settings const& settings) {
        // the sentinel is compared in exactly one function on purpose (see the declaration's note)
        return settings.model == model_ask;
    }

    std::expected<void, std::string> validate_settings_file(std::string_view const path) {
        toml::parse_result const parsed = toml::parse_file(path);
        if (!parsed) {
            return std::unexpected(std::format("cannot parse configuration '{}': {}", path, parsed.error().description()));
        }
        std::vector<std::string> unknown;
        collect_unknown_scene_keys(parsed.table(), unknown);
        if (!unknown.empty()) {
            return std::unexpected(std::format("configuration '{}' has unknown key(s): {}", path, join_keys(unknown)));
        }
        return {};
    }

    std::expected<project_launch_settings, std::string> load_project_settings(std::filesystem::path const& directory) {
        namespace fs = std::filesystem;
        std::error_code error;
        auto const root = fs::absolute(directory, error).lexically_normal();
        if (directory.empty() || error || !fs::is_directory(root, error)) {
            return std::unexpected("project directory does not exist: " + directory.string());
        }
        auto const manifest_path = (root / "deren.toml").string();
        auto const manifest = toml::parse_file(manifest_path);
        if (!manifest) {
            return std::unexpected(
                std::format("cannot load project manifest '{}': {}", manifest_path, manifest.error().description()));
        }
        {
            std::vector<std::string> unknown;
            collect_unknown_project_keys(manifest.table(), unknown);
            if (!unknown.empty()) {
                return std::unexpected(
                    std::format("project manifest '{}' has unknown key(s): {}", manifest_path, join_keys(unknown)));
            }
        }
        if (auto const game = manifest.table()["game"]; game) {
            auto const startup_scene = game["scene"].value<std::string_view>();
            if (!startup_scene || startup_scene->empty()) {
                return std::unexpected(
                    std::format("project manifest '{}' needs a non-empty [game] scene string", manifest_path));
            }
        }
        auto const project = manifest.table()["project"];
        auto const name = project["name"].value<std::string_view>();
        auto const scene = project["main_scene"].value<std::string_view>();
        if (!name || name->empty() || !scene || scene->empty()) {
            return std::unexpected(std::format("project manifest '{}' needs [project] name and main_scene", manifest_path));
        }

        auto const scene_path = (root / fs::path(*scene)).lexically_normal();
        if (!fs::is_regular_file(scene_path, error)) {
            return std::unexpected("project entry scene does not exist: " + scene_path.string());
        }
        if (auto valid = validate_settings_file(scene_path.string()); !valid) {
            return std::unexpected(valid.error());
        }
        auto settings = load_settings(scene_path.string());
        if (settings.config_file.empty()) {
            return std::unexpected("cannot read project entry scene: " + scene_path.string());
        }
        if (auto const library = manifest.table()["paths"]["asset_library"]; library) {
            auto const path = library.value<std::string_view>();
            if (!path || path->empty()) {
                return std::unexpected(
                    std::format("project manifest '{}' needs a non-empty [paths] asset_library string", manifest_path));
            }
            settings.paths.asset_library = *path;
        }
        if (settings.gui.rml_document.empty() != settings.gui.rml_font.empty() ||
            (settings.gui.rml_document.empty() && !settings.gui.rml_fallback_font.empty())) {
            return std::unexpected(
                std::format("project '{}' requires gui.rml_document and gui.rml_font together; a fallback needs a document",
                            manifest_path));
        }
        fs::path script_assembly;
        if (auto const scripts = manifest.table()["scripts"]; scripts) {
            auto const assembly = scripts["assembly"].value<std::string_view>();
            if (!assembly || assembly->empty()) {
                return std::unexpected(
                    std::format("project manifest '{}' needs a non-empty [scripts] assembly string", manifest_path));
            }
            script_assembly = (root / fs::path(*assembly)).lexically_normal();
            if (!fs::is_regular_file(script_assembly, error)) {
                return std::unexpected("project script assembly does not exist: " + script_assembly.string());
            }
        }
        if (script_assembly.empty()) {
            return std::unexpected(
                std::format("project manifest '{}' needs [scripts] assembly; the C# game owns scene objects", manifest_path));
        }
        if (!settings.scene.objects.empty()) {
            return std::unexpected(
                std::format("project entry scene '{}' must not define [[scene.objects]]; the C# game owns scene objects",
                            scene_path.string()));
        }

        auto const resolve = [&](deren::utility::vessel::string& path) {
            if (!path.empty()) {
                path = (root / fs::path(path)).lexically_normal().string();
            }
        };
        resolve(settings.model);
        resolve(settings.paths.asset_library);
        resolve(settings.paths.model_dir);
        resolve(settings.paths.shaders_dir);
        resolve(settings.paths.screenshot_dir);
        resolve(settings.gui.rml_document);
        resolve(settings.gui.rml_font);
        resolve(settings.gui.rml_fallback_font);
        resolve(settings.reflection_probe.asset);
        deren::utility::vessel::vector<deren::input::action_binding> input_actions;
        auto const input = manifest.table()["input"];
        if (input && !input.is_table()) {
            return std::unexpected(std::format("project manifest '{}' needs an [input] table", manifest_path));
        }
        if (auto const actions = input["actions"]; actions) {
            auto const* action_table = actions.as_table();
            if (action_table == nullptr) {
                return std::unexpected(std::format("project manifest '{}' needs an [input.actions] table", manifest_path));
            }
            for (auto const& [action, value] : *action_table) {
                auto const* keys = value.as_array();
                if (action.str().empty() || keys == nullptr || keys->empty()) {
                    return std::unexpected(std::format("input action '{}' needs a non-empty key array", action.str()));
                }
                auto& binding = input_actions.emplace_back();
                binding.name = action.str();
                for (auto const& entry : *keys) {
                    auto const name = entry.value<std::string_view>().value_or("");
                    auto const key = deren::input::key_from_name(name);
                    if (key == deren::input::unknown) {
                        return std::unexpected(std::format("input action '{}' has an unknown key '{}'", action.str(), name));
                    }
                    binding.keys.push_back(key);
                }
            }
        }
        return project_launch_settings{std::string(*name), std::move(settings), std::move(script_assembly),
                                       std::move(input_actions)};
    }

    std::expected<void, std::string> validate_project_arguments(std::int32_t const argc, char const* const* const argv) {
        // THE ENGINE OWNS THE HEAD, THE PROJECT OWNS THE TAIL. `deren run <project-directory>` is the
        // whole engine-side contract; every argument after the directory is forwarded untouched to the
        // project's managed preinit, which is where the capture flags and selftest switches live. This
        // function used to reject all of them, which is exactly why it was never called from the launch
        // path: the shipped projects pass `--capture-frames`, `--check-project` and friends.
        if (argc < 3 || argv == nullptr || argv[0] == nullptr || argv[1] == nullptr || std::string_view(argv[1]) != "run") {
            return std::unexpected("usage: deren run <project-directory>");
        }
        if (argv[2] == nullptr || std::string_view(argv[2]).empty()) {
            return std::unexpected("usage: deren run <project-directory>");
        }
        return {};
    }

    app_settings resolve_from_argv(std::int32_t const argc, char const* const* const argv,
                                   deren::utility::vessel::string const& default_config_path) {
        // 1. Collect the non-option positional arguments (--config <path> / --config=<path>,
        //    --asset-library <dir> / --asset-library=<dir> and --asset <id> / --asset=<id> are
        //    consumed as options, not positionals), so model/grid positions stay stable regardless
        //    of where an option appears.
        deren::utility::vessel::string config_path = default_config_path;
        std::optional<std::string> asset_library_override;
        std::optional<std::string> asset_override;
        deren::utility::vessel::vector<std::string_view> positional;
        for (std::int32_t i = 1; i < argc; ++i) {
            std::string_view const arg(argv[i]);
            if (arg == "--config") {
                if (i + 1 < argc) {
                    config_path = argv[i + 1];
                }
                ++i; // skip the option's value
                continue;
            }
            if (arg.starts_with("--config=")) {
                config_path = deren::utility::vessel::string(arg.substr(9));
                continue;
            }
            if (arg == "--asset-library") {
                if (i + 1 < argc) {
                    asset_library_override = argv[++i];
                }
                continue;
            }
            if (arg.starts_with("--asset-library=")) {
                asset_library_override = std::string(arg.substr(16));
                continue;
            }
            if (arg == "--asset") {
                if (i + 1 < argc) {
                    asset_override = argv[++i];
                }
                continue;
            }
            if (arg.starts_with("--asset=")) {
                asset_override = std::string(arg.substr(8));
                continue;
            }
            positional.push_back(arg);
        }

        app_settings settings = {};
        std::error_code ec;
        if (!config_path.empty() && std::filesystem::is_regular_file(config_path, ec)) {
            settings = load_settings(config_path);
        } else if (!config_path.empty()) {
            std::error_code cwd_error;
            std::string const cwd = std::filesystem::current_path(cwd_error).string();
            deren::utility::log("app_config: config file '{}' not found (working directory '{}'); using defaults. "
                                "Pass --config <path> or put config.toml in the working directory.",
                                config_path, cwd);
        }
        // command-line options override the file but not the positional model/grid slots below
        if (asset_library_override) {
            settings.paths.asset_library = *asset_library_override;
        }
        if (asset_override) {
            settings.asset = *asset_override;
        }

        // 2. Positional argv overrides the file: [0] = model, [1] = grid side (numeric).
        if (!positional.empty() && !positional[0].empty()) {
            settings.model = deren::utility::vessel::string(positional[0]);
        } else if (asset_override) {
            // A command-line --asset is a model selector too, and argv outranks the file: without
            // this, a config.toml that still names `model` would silently win and --asset would be
            // dead. A positional model above still takes precedence over --asset.
            settings.model.clear();
        }
        if (positional.size() > 1 && !positional[1].empty()) {
            deren::utility::vessel::string const arg(positional[1]);
            char* end = nullptr;
            // `strtol` answers in `long`, whose width is the PLATFORM's (32 bits on Windows, 64 on Linux): the
            // conversion is explicit so the fixed-width type this file uses everywhere else is not narrowed by
            // whichever platform happened to compile it. THE CLAMP RUNS IN 64-BIT SPACE, BEFORE THAT NARROWING:
            // strtol saturates a long overflow to LONG_MAX, and casting that to int32 first would turn the
            // clamp into a rule about whatever the low 32 bits happened to be.
            std::int64_t const side = static_cast<std::int64_t>(std::strtol(arg.c_str(), &end, 10));
            if (end != arg.c_str() && *end == '\0') {
                // grid side: clamp instead of trusting the raw value - a huge argv number would
                // otherwise make the instancing stress reserve enormous buffers
                settings.grid_side = saturating_int32(std::clamp<std::int64_t>(side, 0, 90));
            } else {
                deren::utility::log("app_config: ignoring unrecognized positional argument '{}' (expected a numeric grid side)",
                                    arg);
            }
        }
        return settings;
    }

    app_settings resolve_from_argv(std::int32_t const argc, char const* const* const argv) {
        // no explicit default path: fall back to "config.toml" in the working directory
        return resolve_from_argv(argc, argv, "config.toml");
    }

    namespace {
        /// whether @p text ends with @p suffix, comparing ASCII case-insensitively (a path on a
        /// case-insensitive filesystem may spell its extension either way, and this runs before any open)
        bool has_suffix(std::string_view const text, std::string_view const suffix) noexcept {
            if (text.size() < suffix.size()) {
                return false;
            }
            std::string_view const tail = text.substr(text.size() - suffix.size());
            for (std::size_t i = 0; i < suffix.size(); ++i) {
                char const lower = tail[i] >= 'A' && tail[i] <= 'Z' ? static_cast<char>(tail[i] + 32) : tail[i];
                if (lower != suffix[i]) {
                    return false;
                }
            }
            return true;
        }
    } // namespace

    model_format model_format_of(std::string_view const path) noexcept {
        // THE EXTENSION DECIDES, and only the extension: see the declaration for why an absent or unknown one
        // is `unsupported` rather than a default, and why nothing is opened here.
        if (has_suffix(path, ".gltf") || has_suffix(path, ".glb")) {
            return model_format::gltf;
        }
        if (has_suffix(path, ".ply")) {
            return model_format::gaussian_ply;
        }
        return model_format::unsupported;
    }
} // namespace deren::app_config
