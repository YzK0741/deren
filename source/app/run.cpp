module;

// GLFW is confined to the deren.app.glfw module; this translation unit only names its wrapper types.
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
module deren.app.application;

import :animation_state;
import :bindings;
import :capture;
import :environment_loader;
import :startup_splash;

import deren.ui.rml_document;
import deren.ui.rml_overlay;
import deren.ui.rml_scripting;
import deren.app.window_ime;
import deren.vstd;
import deren.utility.shared;
import deren.utility; // re-exports frame_clock / frame_stats / bvh / vessel / thread_pool / data_block
import deren.asset_library;
import deren.application_configuration;

import deren.app.config;
import deren.app.glfw;
import deren.app.pipelines;
import deren.app.renderer;
import deren.app.scripting;

import deren.engine.backend_loader;
import deren.engine.lighting.reflection_probe;
import deren.engine.math;
import deren.engine.primitive;
import deren.engine.render_layout;

import deren.engine.runtime;
import deren.gltf_loader;
import deren.promise.gui;
import deren.promise.rhi;
import deren.scripting.managed_host;

namespace deren::app {

    int run(int argc, char** argv) {
        static_cast<void>(deren::utility::diagnostics::install_crash_handler());
        // CPU-only authoring/verification commands run without a window or Vulkan.
        if (argc == 4 && std::string_view(argv[1]) == "--bake-environment") {
            std::string error;
            if (!bake_environment_ibl(argv[2], argv[3], environment_cubemap_size, environment_mip_count,
                                      environment_irradiance_size, environment_brdf_lut_size, 1.0f, error)) {
                deren::utility::println(stderr, "environment bake failed: {}", error);
                return 2;
            }
            deren::utility::println("baked environment written to '{}'", argv[3]);
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--skeleton-hash") {
            auto model = deren::gltf::load_model(argv[2]);
            if (!model) {
                deren::utility::println("cannot load skeleton model");
                return 2;
            }
            auto hash = deren::gltf::skeleton_fingerprint(*model);
            if (!hash) {
                deren::utility::println("{}", hash.error());
                return 2;
            }
            deren::utility::println("skeleton_hash={}", *hash);
            return 0;
        }
        if (argc == 4 && std::string_view(argv[1]) == "--verify-motion") {
            auto model = deren::gltf::load_model(argv[2]);
            if (!model) {
                deren::utility::println("cannot load skeleton model");
                return 2;
            }
            auto result = deren::gltf::load_motion(*model, argv[3]);
            if (!result) {
                deren::utility::println("motion verification failed: {}", result.error());
                return 2;
            }
            deren::utility::println("motion verified: {} clip(s)", *result);
            return 0;
        }
        // --version: print the version (single source: project(VERSION) in CMakeLists.txt, injected
        // as DEREN_VERSION_*) and exit before any config / Vulkan init.
        for (std::int32_t i = 1; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--version") {
                deren::utility::println("deren {}.{}.{}", DEREN_VERSION_MAJOR, DEREN_VERSION_MINOR, DEREN_VERSION_PATCH);
                return 0;
            }
        }

        // An exported executable launches the project beside it on double-click. Normalize that
        // invocation to the same managed entry used by the explicit run command.
        char run_command[] = "run";
        char bundled_project[] = "project";
        char* bundled_arguments[]{argv[0], run_command, bundled_project, nullptr};
        if (argc == 1) {
            auto const executable_dir = deren::utility::executable_directory();
            std::error_code error;
            if (std::filesystem::is_regular_file(executable_dir / bundled_project / "deren.toml", error)) {
                std::filesystem::current_path(executable_dir, error);
                if (error) {
                    deren::utility::println(stderr, "cannot open the bundled game directory: {}", error.message());
                    return 2;
                }
                argc = 3;
                argv = bundled_arguments;
            }
        }

        auto const fail_project = [](std::string_view message) {
            deren::utility::println(stderr, "{}", message);
            deren::utility::error(message);
            deren::utility::wait_log_all();
            return 2;
        };
        // THE ENGINE OWNS THE HEAD OF THE COMMAND (`deren run <project-directory>`); whatever follows
        // the directory belongs to the managed project's preinit. This used to scan argv for "run" and
        // take the next entry as the project, so `deren --config other.toml run proj` was accepted with
        // the option silently ignored.
        if (auto const project_arguments = deren::app_config::validate_project_arguments(argc, argv); !project_arguments) {
            return fail_project(project_arguments.error());
        }
        auto project = deren::app_config::load_project_settings(argv[2]);
        if (!project) {
            return fail_project(project.error());
        }
        deren::utility::log("project: launching '{}' ({})", project->name, project->settings.config_file);
        std::filesystem::path const script_assembly = std::move(project->script_assembly);
        if (script_assembly.empty()) {
            return fail_project("the project names no managed assembly; every launch needs one ([scripts] assembly)");
        }
        deren::utility::vessel::vector<deren::input::action_binding> project_actions = std::move(project->input_actions);
        deren::app_config::app_settings launch_settings = std::move(project->settings);
        if (launch_settings.gui.rml_document.empty() != launch_settings.gui.rml_font.empty()) {
            return fail_project("gui.rml_document and gui.rml_font must be configured together");
        }
        deren::app::script_scene script_scene;
        capture::options capture{};
        auto startup = script_scene.preinit(script_assembly, argc, argv);
        if (!startup) {
            deren::utility::error("{}", startup.error());
            deren::utility::wait_log_all();
            return 2;
        }
        capture.frames = startup->capture_frames;
        capture.windowed = startup->capture_windowed != 0;
        if (startup->camera_set != 0) {
            capture.camera = deren::utility::vessel::array<float, 3>{
                startup->camera_yaw_degrees, startup->camera_pitch_degrees, startup->camera_distance};
            if (startup->target_set != 0) {
                capture.target = glm::vec3{startup->target.x, startup->target.y, startup->target.z};
            }
        }
        capture.sweep_yaw_deg_per_frame = startup->sweep_yaw_deg_per_frame;
        capture.animation_seconds_per_frame = startup->animation_seconds_per_frame;
        deren::app::startup_config config = deren::app::analyse_config(launch_settings);
        auto& settings = config.settings;
        if (startup->check_project != 0) {
            auto const checked = script_scene.start(script_assembly, {}, settings.paths.asset_library, {}, true);
            if (!checked) {
                deren::utility::error("{}", checked.error());
            }
            script_scene.stop();
            deren::utility::wait_log_all();
            return checked ? 0 : 2;
        }
        std::filesystem::path const& shaders_dir = config.shaders_dir;
        // Keep the splash younger than its GLFW window, including early-exit teardown.
        bool const offscreen = settings.render.offscreen || (capture.frames > 0 && !capture.windowed);
        glfw_window window{settings.render.window_width, settings.render.window_height,
                           settings.render.window_title.c_str(), capture.frames == 0, offscreen,
                           settings.render.dark_window_frame, settings.render.borderless_window};
        std::span<deren::input::action_binding const> const actions{project_actions.data(), project_actions.size()};
        deren::input::action_state action_state{actions};
        deren::app::startup_splash splash{capture.frames == 0 && !settings.render.offscreen};
        splash.attach_window(window.native_handle());

        // startup banner: version (single source: project(VERSION) in CMakeLists.txt)
        deren::utility::log("deren {}.{}.{}", DEREN_VERSION_MAJOR, DEREN_VERSION_MINOR, DEREN_VERSION_PATCH);

        // Environment preparation is deferred until scripts have populated the first frame.
        auto const startup_start = std::chrono::steady_clock::now();

        // 5. THE APPLICATION ACQUIRES THE DEVICE ROOT, THEN BUILDS THE RENDERER FROM IT. The loader is
        //    the app's decision (which backend, from where, with which search rules, and what a
        //    failure means for startup) and the runtime is the renderer, which loads nothing and
        //    refuses an empty root loudly. THE TYPE IS THE RHI CONTRACT'S, and it is the ONLY creation
        //    structure there is: the program fills `deren::promise::rhi::create_info`, hands it to
        //    `deren::engine::load_api_core()` and then hands BOTH the root and the same structure to
        //    the runtime.
        deren::promise::rhi::create_info core_options = {};
        core_options.window_width = settings.render.window_width;
        core_options.window_height = settings.render.window_height;
        // the title is a REFERENCED `char const*`: it has to outlive the core's construction, and
        // `settings` lives to the end of main, so this `.c_str()` is valid for the whole run.
        core_options.window_title = settings.render.window_title.c_str();
        core_options.vsync = settings.render.vsync;
        core_options.validation_layers = settings.render.validation_layers;
        // the render scale is a CREATION option and not a runtime setter, because it decides the extent
        // every render target is created with (see create_info::render_scale).
        core_options.render_scale = settings.render.render_scale;
        // A scripted capture gets no visible window: the screenshot is a read-back of the swapchain
        // image, not a capture of the window.
        core_options.window_visible = capture.frames == 0;
        // the pointer the application created above (and keeps valid for the whole run) selects the
        // core's caller-window branch: it binds to that window and destroys none.
        core_options.native_window = window.native_handle();
        deren::promise::rhi::shared_object<deren::promise::rhi::api_core> core = deren::engine::load_api_core(core_options);
        if (core == nullptr) {
            deren::utility::error("startup: no device root was acquired, so there is no renderer to run "
                                  "(see the backend_loader diagnosis above)");
            return 1;
        }
        deren::engine::runtime runtime{std::move(core), core_options};
        runtime.background_color = glm::vec3(settings.render.clear_color[0], settings.render.clear_color[1], settings.render.clear_color[2]);
        runtime.set_gpu_timings(settings.render.gpu_timings);
        runtime.set_async_present(settings.render.async_present);
        // [render] max_fps: 0 keeps the loop uncapped (what a throughput measurement needs). The key has
        // been parsed all along; without this call the frame pacing ignored it.
        runtime.set_max_fps(settings.render.max_fps);
        // Shadow cascades: applied BEFORE the first scene set binds the layered image.
        runtime.set_shadow_cascades(static_cast<std::uint32_t>(settings.render.shadow_cascades));
        runtime.set_shadow_cascade_blend(settings.render.shadow_cascade_blend);
        runtime.set_shadow_depth_bias(settings.render.shadow_bias_constant, settings.render.shadow_bias_slope, 0.0f);
        runtime.set_shadow_map_size(static_cast<std::uint32_t>(settings.render.shadow_map_size));
        // [render] shadow: the raster shadow term itself. Applied before the first scene set, so the
        // first frame already renders (or skips) the cascaded shadow maps.
        runtime.set_shadow_enabled(settings.render.shadow);
        // THE ACTION SEAM IS INSTALLED AFTER THE RUNTIME, ON PURPOSE: the runtime's constructor
        // registers the orbit camera's cursor/button/scroll callbacks, and installing this seam
        // first let the runtime overwrite it - every mouse event then reached the camera and none
        // reached the UI (a hover never happened, so no click ever fired). Constructing it here
        // makes it capture the camera's handlers as the previous ones and forward every event back
        // (see glfw_action_input's constructor), so both readers see the mouse.
        glfw_action_input action_input{&window, action_state};
        deren::app::window_ime ime_seam;
        if (!ime_seam.install(window.native_window_handle())) {
            deren::utility::log("ime: the IME seam could not be installed (handle {}); typing falls back to raw characters",
                                window.native_window_handle());
        }
        ime_seam.set_sink(
            +[](void* opaque, deren::app::ime_event const& event) {
                auto& actions = *static_cast<deren::app::glfw_action_input*>(opaque);
                switch (event.type) {
                case deren::app::ime_event_type::commit: {
                    std::string_view const text{event.text};
                    for (std::size_t offset = 0; offset < text.size();) {
                        unsigned char const lead = static_cast<unsigned char>(text[offset]);
                        std::size_t const length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : 4;
                        unsigned codepoint = 0;
                        if (length == 1) {
                            codepoint = lead;
                        } else if (length == 2) {
                            codepoint = static_cast<unsigned>(lead & 0x1F) << 6;
                            codepoint |= static_cast<unsigned char>(text[offset + 1]) & 0x3F;
                        } else if (length == 3) {
                            codepoint = static_cast<unsigned>(lead & 0x0F) << 12;
                            codepoint |= (static_cast<unsigned char>(text[offset + 1]) & 0x3F) << 6;
                            codepoint |= static_cast<unsigned char>(text[offset + 2]) & 0x3F;
                        } else {
                            codepoint = static_cast<unsigned>(lead & 0x07) << 18;
                            codepoint |= (static_cast<unsigned char>(text[offset + 1]) & 0x3F) << 12;
                            codepoint |= (static_cast<unsigned char>(text[offset + 2]) & 0x3F) << 6;
                            codepoint |= static_cast<unsigned char>(text[offset + 3]) & 0x3F;
                        }
                        actions.type_character(codepoint);
                        offset += length;
                    }
                    break;
                }
                default:
                    break;
                }
            },
            &action_input);
        auto const runtime_ready = std::chrono::steady_clock::now();
        deren::utility::log("vulkan runtime initialized: {:.1f} ms (no environment baked yet)", std::chrono::duration<double, std::milli>(runtime_ready - startup_start).count());

        // 6. Pipelines up front (deren::app::setup_pipeline): the standard PBR pipeline and the
        //    directional shadow pass.
        deren::app::setup_pipeline(runtime, shaders_dir);
        // THIS APPLICATION'S WIRING: its passes are fed by `deren.app.renderer`, which finds them in
        // the chain the runtime keeps and answers the frame's per-stage questions.
        deren::app::app_renderer app_renderer;
        static_cast<void>(app_renderer.attach(runtime)); // builds this app's chain and hands it over
        // ... and the CREATE step runs over that chain (the shaders above are registered by now).
        runtime.create_passes();
        runtime.set_furnace(settings.render.furnace);
        runtime.set_rt_shadows(settings.render.rt_shadows);
        runtime.set_rt_reflections(settings.render.rt_reflections);
        runtime.set_rt_reflection_whitelist(settings.render.rt_reflection_cloth,
                                            settings.render.rt_reflection_strength,
                                            settings.render.rt_reflection_materials);
        runtime.set_rt_reflection_samples(settings.render.rt_reflection_samples);
        runtime.set_rt_mask_bake(settings.render.rt_mask_bake);
        runtime.set_rt_skin_bake(settings.render.rt_skin_bake);
        runtime.set_visibility_buffer(settings.render.visibility_buffer);
        runtime.set_visibility_texture_streaming(settings.render.visibility_texture_streaming);
        runtime.set_subtilis(settings.render.subtilis);
        runtime.set_subtilis_error_px(settings.render.subtilis_error_px);
        runtime.set_subtilis_hysteresis(settings.render.subtilis_hysteresis);
        runtime.set_subtilis_gpu_cut(settings.render.subtilis_gpu_cut);
        runtime.set_subtilis_page_upload_bytes(settings.render.subtilis_page_upload_bytes);
        runtime.set_subtilis_resident_page_bytes(settings.render.subtilis_resident_page_bytes);
        runtime.set_software_raster(settings.render.software_raster);
        runtime.set_software_raster_threshold_px(settings.render.software_raster_threshold_px);

        // 7. THE BASE IBL IS NOT UPLOADED HERE. Slot 0 is whatever the project names on its first
        //    frame; when it names nothing, the analytic sky is baked as a fallback just before that
        //    frame is recorded (`bake_fallback_sky` below). What the renderer holds until then is the
        //    furnace/1x1 cube it already creates, which is what a frame without an environment is.
        // THE LOOK OF THE FRAME IS THE MANAGED PROJECT'S: the environment, sun, exposure, tone
        // mapping, bloom, FXAA, TAA, SSAO, the G-buffer debug view and clustered light culling are
        // parsed by the managed framework from the same project files and applied before the
        // project's initialize (see deren::project_config), so the C# game owns them and can move
        // them any frame. What stays native is what must exist before the project's scripts run:
        // the swapchain and its creation parameters, the shadow cascade/map sizing, the GPU-driven
        // paths, the render scale, the upscale filter that resolves it, and the pipeline / toon stage
        // selection below.
        runtime.set_default_pipeline(settings.render.unlit ? "unlit" : "pbr");
        app_renderer.set_unlit(settings.render.unlit);
        app_renderer.set_gbuffer_channel(settings.render.gbuffer_channel);
        // THE FILTER THAT RESOLVES THE SCALED CHAIN ([render] upscale). The key is documented and the
        // pass has always taken a filter, but nothing ever handed the config's value over, so the frame
        // was always resolved with EASU no matter what the file said - a setting that selected nothing.
        app_renderer.set_upscale_filter(settings.render.upscale);
        runtime.set_character_forward(settings.render.character_forward);
        runtime.set_game_toon(settings.render.game_toon);

        // THE TOON LIGHT RIG ([toon] profile -> deren::engine::toon_rig), published ONCE before the
        // first frame: nothing rewrites that block while a frame is in flight (see
        // core::heap_slots::toon_rig), which is the contract that makes a write from here safe - and
        // the reason it cannot move into the frame loop. Without this block every lane keeps the
        // struct's construction value, and the character stage's day/head/rim/environment shading
        // (plus the shadow softness ladder and the face/hair shaping switches) is flat.
        // What the managed get_toon_rig answers before its first set: the rig the config published.
        deren::scripting::toon_rig_desc startup_toon_rig{};
        static_assert(sizeof(deren::engine::toon_rig) == sizeof(deren::scripting::toon_rig_desc));
        {
            deren::engine::toon_rig rig = {};
            rig.day.x = settings.toon.day_strength;
            rig.other_light.x = settings.toon.head_light_day0;
            rig.other_light.y = settings.toon.head_light_day1;
            rig.other_colour = glm::vec4(settings.toon.head_light_colour[0], settings.toon.head_light_colour[1],
                                         settings.toon.head_light_colour[2], 0.0f);
            rig.reference_modes.x = settings.toon.hair_masked_highlights ? 1.0f : 0.0f;
            rig.reference_modes.y = settings.toon.face_angular_sdf ? 1.0f : 0.0f;
            rig.main_dark.x = settings.toon.sun_dark_colour[0];
            rig.main_dark.y = settings.toon.sun_dark_colour[1];
            rig.main_dark.z = settings.toon.sun_dark_colour[2];
            rig.env.x = settings.toon.env_strength;
            rig.env.y = settings.toon.env_rotation;
            rig.env.z = settings.toon.specular_strength;
            rig.env.w = settings.toon.diffuse_blend_effect;
            rig.rim.x = settings.toon.rim_area;
            rig.rim.y = settings.toon.rim_strength;
            rig.rim.z = settings.toon.rim_nolxz_strength;
            rig.misc.x = settings.toon.backlight_strength;
            // the face's expression index rides the head light's colour block's fourth lane
            rig.other_colour.w = settings.toon.emotion_type;
            // the shadow softness ladder ([render] toon_shadow_softness) plus the three shape lanes
            rig.shadow_softness.x = settings.render.toon_shadow_softness;
            rig.shadow_softness.y = settings.toon.nose_shadow_reduction;
            rig.shadow_softness.z = settings.toon.hair_highlight_width;
            rig.shadow_softness.w = settings.toon.hair_highlight_shift;
            runtime.set_toon_rig(rig);
            std::memcpy(&startup_toon_rig, &rig, sizeof(rig));
            deren::utility::log("toon: light rig published - day strength {:.3f}, head light {:.2f} at day 1 of {:.2f} at day 0, env strength {:.2f}, shadow softness {}",
                                rig.day.x, rig.other_light.y, rig.other_light.x, rig.env.x,
                                static_cast<int>(rig.shadow_softness.x));
        }

        // 8. The local reflection probe, when the config names one (a scene-authored calibration; the
        //    probe is uploaded once, before the first frame, and the global IBL is used when it fails).
        if (settings.reflection_probe.enabled) {
            auto const& r = settings.reflection_probe;
            auto vec = [](auto const& a) { return glm::vec3(a[0], a[1], a[2]); };
            auto path = std::filesystem::path(r.asset.c_str());
            if (path.is_relative()) {
                path = deren::utility::executable_directory() / path;
            }
            std::error_code ec;
            auto const length = std::filesystem::file_size(path, ec);
            std::optional<deren::engine::probe_detail::asset> asset;
            if (!ec && length <= 32 + static_cast<std::uint64_t>(6) * 512 * 512 * 8 * 2) {
                std::vector<std::byte> bytes(length);
                std::ifstream file(path, std::ios::binary);
                if (file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
                    asset = deren::engine::probe_detail::decode(bytes);
                }
            }
            if (!asset || !runtime.set_local_probe(asset->half, asset->size, asset->mips, vec(r.position), vec(r.minimum), vec(r.maximum), r.fade, r.gain)) {
                deren::utility::log("local probe: invalid asset/config/upload; using global IBL ({})", path.string());
            } else {
                deren::utility::log("local probe loaded: {} ({}px, {} mips), position ({},{},{})", path.string(), asset->size, asset->mips, r.position[0], r.position[1], r.position[2]);
            }
        }
        auto const startup_done = std::chrono::steady_clock::now();
        deren::utility::log("startup window (runtime + pipelines + probe, no IBL): {:.1f} ms", std::chrono::duration<double, std::milli>(startup_done - startup_start).count());

        // The scene, asset and UI callbacks share state until script_session stops the game.
        managed_bind_context managed_binding{runtime, app_renderer, window, startup_toon_rig, settings.lighting.sun_direction};

        // ---- ABI 31: THE MANAGED DEBUG PANEL -----------------------------------------------
        // THE PLUGIN IS LOADED ONLY WHEN THE PROJECT ASKS FOR IT: `enable_debug_gui()` resolves
        // `deren_gui_<api>.dll` and returns false when the device cannot present a window or no plugin
        // answers. A project with `[gui] show = false` keeps the ui module published as well, so the
        // game's panel calls report `module_unavailable` and the game can say so in its log - a null
        // table would look like a bug in the game instead of a setting in the project.
        std::optional<deren::ui::rml_overlay> game_ui;
        struct ui_input_context {
            deren::ui::rml_overlay* overlay;
            glfw_window* window;
            deren::input::action_state* actions;
            deren::engine::runtime* renderer;
            bool debug_keyboard_owner = false;
        };
        ui_input_context ui_input{};
        std::optional<deren::ui::rml_scripting> document_ui_holder;
        game_ui.emplace(runtime.rhi_face());
        if (!game_ui->initialize(shaders_dir)) {
            return fail_project("RmlUi could not load its shaders");
        }
        document_ui_holder.emplace(game_ui->content());
        script_scene.install_document_ui(&deren::ui::rml_scripting::table());
        // Destruct before document_ui/game_ui, on early returns as well as normal shutdown.
        struct script_session_guard {
            deren::app::script_scene& scene;
            ~script_session_guard() {
                this->scene.stop();
            }
        } script_session{script_scene};
        if (game_ui) {
            if (!settings.gui.rml_document.empty() &&
                !game_ui->content().open(settings.gui.rml_document, settings.gui.rml_font, settings.gui.rml_fallback_font)) {
                return fail_project("RmlUi could not load its document or font");
            }
            runtime.set_output_overlay(&*game_ui, &deren::ui::rml_overlay::record);
            ui_input = {&*game_ui, &window, &action_state, &runtime};
            action_input.set_event_filter(+[](void* opaque, window_event const& event) -> bool {
                auto& host = *static_cast<ui_input_context*>(opaque);
                auto& document = host.overlay->content();
                using type = window_event_type;
                bool const pointer = event.type == type::mouse_move || event.type == type::mouse_button || event.type == type::scroll;
                bool const keyboard = event.type == type::key || event.type == type::character;
                bool const debug_mouse = host.renderer->debug_gui_wants_mouse() && !document.has_mouse_capture();
                if (event.type == type::focus_lost) {
                    host.debug_keyboard_owner = false;
                }
                if (event.type == type::mouse_button && event.down) {
                    host.debug_keyboard_owner = debug_mouse;
                    if (debug_mouse) {
                        document.input({.type = deren::ui::input_type::focus_lost});
                        host.actions->release_keys();
                    }
                }
                if (pointer && debug_mouse) {
                    document.input({.type = deren::ui::input_type::mouse_leave});
                    return true;
                }
                if (keyboard && host.debug_keyboard_owner) {
                    return true;
                }
                deren::ui::input_event input{};
                switch (event.type) {
                case type::mouse_move: {
                    input.type = deren::ui::input_type::move;
                    int w = 0, h = 0, fw = 0, fh = 0;
                    host.window->window_size(w, h);
                    host.window->framebuffer_size(fw, fh);
                    input.x = w > 0 ? static_cast<int>(event.x * fw / w) : 0;
                    input.y = h > 0 ? static_cast<int>(event.y * fh / h) : 0;
                    break;
                }
                case type::mouse_button:
                    input.type = deren::ui::input_type::button;
                    input.button = event.button;
                    break;
                case type::scroll:
                    input.type = deren::ui::input_type::wheel;
                    input.wheel = event.wheel;
                    break;
                case type::character:
                    input.type = deren::ui::input_type::character;
                    input.codepoint = event.codepoint;
                    break;
                case type::focus_lost:
                    input.type = deren::ui::input_type::focus_lost;
                    break;
                case type::key:
                    input.type = deren::ui::input_type::key;
                    input.key = ui_key(event.key);
                    break;
                }
                input.down = event.down;
                input.modifiers = ((event.modifiers & 1) ? 2 : 0) | ((event.modifiers & 2) ? 1 : 0) | (event.modifiers & 12);
                bool const consumed = host.overlay->content().input(input);
                if (host.overlay->content().wants_keyboard()) {
                    host.actions->release_keys();
                }
                return consumed; }, &ui_input);
        }
        // ABI 31: THE WINDOW'S EVENTS BECOME THE GAME'S EVENTS. The action layer forwards every
        // raw event here (it keeps its own named-action map untouched); this seam only renames the
        // fields into the scripting ABI's flat record, so the app owns no input state either.
        glfw_action_input::event_sink forward_window_event = +[](void const*, deren::app::window_event const& source) {
            deren::scripting::input_event event{};
            switch (source.type) {
            case deren::app::window_event_type::mouse_move:
                event.type = deren::scripting::input_event_type::mouse_move;
                break;
            case deren::app::window_event_type::mouse_button:
                event.type = deren::scripting::input_event_type::mouse_button;
                break;
            case deren::app::window_event_type::scroll:
                event.type = deren::scripting::input_event_type::scroll;
                break;
            case deren::app::window_event_type::key:
                event.type = deren::scripting::input_event_type::key;
                break;
            case deren::app::window_event_type::character:
                event.type = deren::scripting::input_event_type::character;
                break;
            case deren::app::window_event_type::focus_lost:
                event.type = deren::scripting::input_event_type::focus_lost;
                break;
            }
            event.button = source.button;
            event.down = source.down ? 1U : 0U;
            event.key = source.key;
            event.x = source.x;
            event.y = source.y;
            event.dx = source.dx;
            event.dy = source.dy;
            event.wheel = source.wheel;
            event.codepoint = source.codepoint;
            event.modifiers = static_cast<std::uint8_t>(source.modifiers);
            event.repeated = source.repeated ? 1U : 0U;
            script_scene::publish_input_event(event);
        };
        action_input.set_event_sink(forward_window_event, nullptr);
        managed_binding.ui.available = settings.gui.show && runtime.enable_debug_gui();
        if (managed_binding.ui.available) {
            deren::utility::log("gui: managed debug panel enabled (default {}x{})", settings.gui.panel_width,
                                settings.gui.panel_height);
            // `[gui] panel_width/panel_height` is the size a panel gets when the game asks for none: the
            // ABI's zero means "the project's default", not "no size".
            managed_binding.ui.default_width = settings.gui.panel_width;
            managed_binding.ui.default_height = settings.gui.panel_height;
            // One begin/end pair at a time. Each title keeps its own position and widget list.
            auto ui_begin_panel = +[](void* opaque, std::string_view title, float width, float height) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || title.empty() || context.ui.panel_open) {
                    return false;
                }
                auto& overlay = context.services.runtime->debug_gui();
                auto& window = context.ui.windows[std::string{title}];
                if (window.panel == nullptr) {
                    window.panel = &overlay.add_panel(deren::utility::vessel::string{title});
                }
                window.submitted = true;
                if (!window.panel->open()) {
                    return false;
                }
                context.ui.panel = window.panel;
                {
                    // A zero side means "the project's `[gui]` size", so a game can size one axis only.
                    auto const panel_width = width > 0.0F ? width : context.ui.default_width;
                    auto const panel_height = height > 0.0F ? height : context.ui.default_height;
                    context.ui.panel->set_default_size(panel_width, panel_height);
                }
                context.ui.panel->clear();
                context.ui.panel_open = true;
                return true;
            };
            auto ui_end_panel = +[](void* opaque) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open) {
                    return false;
                }
                context.ui.panel_open = false;
                context.ui.panel = nullptr;
                return true;
            };
            auto ui_text = +[](void* opaque, std::string_view text) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open) {
                    return false;
                }
                context.ui.panel->add_label(deren::utility::vessel::string{text});
                return true;
            };
            auto ui_checkbox = +[](void* opaque, std::string_view label, std::uint8_t* value) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open || value == nullptr) {
                    return false;
                }
                // THE MANAGED SIDE'S BYTE IS THE WIDGET'S BOOL: the plugin binds ImGui's `bool*`, and one
                // byte holding 0 or 1 is what both sides mean by a switch. The static_assert is the whole
                // platform assumption this reinterpretation rests on.
                static_assert(sizeof(bool) == 1, "the managed checkbox hands over one byte");
                // A byte outside {0, 1} read through `bool*` is undefined behaviour inside the widget, so
                // the value is normalised before the panel is handed a pointer to it.
                *value = *value != 0 ? std::uint8_t{1} : std::uint8_t{0};
                context.ui.panel->add_checkbox(deren::utility::vessel::string{label}, reinterpret_cast<bool*>(value));
                return true;
            };
            auto ui_slider = +[](void* opaque, std::string_view label, float* value, float minimum, float maximum) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open || value == nullptr) {
                    return false;
                }
                context.ui.panel->add_slider(deren::utility::vessel::string{label}, value, minimum, maximum);
                return true;
            };
            auto ui_vec3 = +[](void* opaque, std::string_view label, float* value, float speed) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open || value == nullptr) {
                    return false;
                }
                context.ui.panel->add_vec3(deren::utility::vessel::string{label}, value, speed);
                return true;
            };
            auto ui_combo = +[](void* opaque, std::string_view label, std::string_view const* items, std::uint32_t count,
                                std::int32_t* selected) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open || items == nullptr || selected == nullptr || count == 0) {
                    return false;
                }
                deren::utility::vessel::vector<deren::utility::vessel::string> names;
                names.reserve(count);
                for (std::uint32_t index = 0; index < count; ++index) {
                    names.emplace_back(items[index]);
                }
                context.ui.panel->add_combo(deren::utility::vessel::string{label}, std::move(names), selected);
                return true;
            };
            auto ui_button = +[](void* opaque, std::string_view label, std::uint8_t* pressed) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || !context.ui.panel_open || pressed == nullptr) {
                    return false;
                }
                // THE PRESS IS A ONE-SHOT BYTE the game reads on its next frame and clears itself; the
                // callback runs while the overlay draws, which is after the managed update of this frame.
                *pressed = 0;
                context.ui.panel->add_button(deren::utility::vessel::string{label}, [pressed] { *pressed = 1; });
                return true;
            };
            auto ui_wants_mouse = +[](void* opaque, std::uint8_t* value) -> bool {
                auto& context = *static_cast<managed_bind_context*>(opaque);
                if (!context.ui.available || value == nullptr) {
                    return false;
                }
                *value = context.services.runtime->debug_gui_wants_mouse() ? 1U : 0U;
                return true;
            };
            // INSTALLED BEFORE start(): the game may build its first panel inside initialize(), and a ui
            // table published afterwards would report module_unavailable for that first frame.
            script_scene.install_ui(deren::app::managed_ui_host{
                .context = &managed_binding,
                .begin_panel = ui_begin_panel,
                .end_panel = ui_end_panel,
                .text = ui_text,
                .checkbox = ui_checkbox,
                .slider = ui_slider,
                .vec3 = ui_vec3,
                .combo = ui_combo,
                .button = ui_button,
                .wants_mouse = ui_wants_mouse});
        }
        auto const started = script_scene.start(script_assembly, bindings::make_scene_host(managed_binding),
                                                settings.paths.asset_library, bindings::make_asset_binder(managed_binding));
        if (!started) {
            deren::utility::println(stderr, "{}", started.error());
            deren::utility::error("{}", started.error());
            deren::utility::wait_log_all();
            return 2;
        }
        // Game scripts bind assets during update as well as initialize. The context outlives the session.
        managed_binding.starting = false;
        // The scene the game built is only visible through the log once; dumping it here is the last
        // point where "what the game imported" and "what the renderer holds" are the same thing.
        runtime.log_scene_tree();
        // One line naming every optional feature the device could not create. Restored from the
        // pre-managed application, which printed it before its first frame for the same reason.
        runtime.log_feature_status();

        // 10. Scripted capture: apply the camera override LAST, so nothing in the game's setup can win
        //     over the requested view.
        if (capture.camera) {
            runtime.camera.yaw = glm::radians((*capture.camera)[0]);
            runtime.camera.pitch = glm::radians((*capture.camera)[1]);
            runtime.camera.distance = (*capture.camera)[2];
            if (capture.target) {
                runtime.camera.target = *capture.target;
            }
            deren::utility::log("capture camera: yaw {:.1f} deg, pitch {:.1f} deg, distance {:.2f}, target ({:.2f}, {:.2f}, {:.2f})",
                                (*capture.camera)[0], (*capture.camera)[1], (*capture.camera)[2],
                                runtime.camera.target.x, runtime.camera.target.y, runtime.camera.target.z);
        }
        float const sweep_base_yaw = runtime.camera.yaw;

        // Per-frame cheap clock: stamp() once per presented frame on this (the presentation) thread.
        deren::utility::frame_clock frame_clock;
        // FPS statistics (deren.utility:frame_stats): a rolling one-second window of frame gaps.
        deren::utility::frame_stats frame_stats;
        std::int32_t captured_frames = 0; // presented frames so far (scripted capture)
        // capture-only transition probe: exercise progressive restoration while uploads are in flight.
        auto* disable_streaming_text = std::getenv("DEREN_BENCH_DISABLE_STREAMING_FRAME");
        int const disable_streaming_frame = disable_streaming_text ? std::atoi(disable_streaming_text) : -1;
        // Opt-in benchmark trace: keep timestamps in memory and write only after rendering ends.
        char const* const frame_trace_path = std::getenv("DEREN_BENCH_FRAME_TRACE");
        deren::utility::vessel::vector<std::pair<double, double>> frame_trace;
        auto trace_previous = std::chrono::steady_clock::now();
        auto const trace_origin = trace_previous;
        double const trace_unix_ms = std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count(); // NOLINT
        if (frame_trace_path) {
            frame_trace.reserve(4096);
        }
        // Resource queries walk allocator metadata: enable only in separate memory captures.
        char const* const resource_trace_path = std::getenv("DEREN_BENCH_RESOURCE_TRACE");
        struct memory_sample {
            std::uint64_t frame;
            deren::promise::rhi::resource_memory_statistics gpu;
            deren::utility::memory::allocation_statistics cpu;
        };
        deren::utility::vessel::vector<memory_sample> resource_trace;
        std::uint64_t resource_frame = 0;
        auto sample_resources = [&] {
            auto gpu = runtime.rhi_face().resources->memory_statistics();
            auto cpu = deren::utility::vessel::memory_statistics();
            resource_trace.push_back({resource_frame, gpu, cpu});
        };
        if (resource_trace_path) {
            resource_trace.reserve(128);
            sample_resources();
        }
        // ONE place that turns the live pose into the six numbers `--capture-camera` takes: the screenshot
        // prints it (so a bug report carries its camera) and so does the exit below.
        auto const log_camera_pose = [&runtime](char const* const why) {
            deren::utility::log("camera pose ({}): {:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f}   -> --capture-camera {:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f}",
                                why,
                                glm::degrees(runtime.camera.yaw),
                                glm::degrees(runtime.camera.pitch),
                                runtime.camera.distance,
                                runtime.camera.target.x,
                                runtime.camera.target.y,
                                runtime.camera.target.z,
                                glm::degrees(runtime.camera.yaw),
                                glm::degrees(runtime.camera.pitch),
                                runtime.camera.distance,
                                runtime.camera.target.x,
                                runtime.camera.target.y,
                                runtime.camera.target.z);
        };

        // A FAILED FRAME ENDS THE SESSION WITH A NON-ZERO CODE: a renderer that could not record,
        // submit or present must not look like a clean exit to a script or CI job. `closed` is the
        // ordinary way out (window closed, ESC) and keeps the exit code it had.
        int exit_code = 0;
        auto const ends_session = [&exit_code](deren::engine::frame_status status) {
            if (status == deren::engine::frame_status::closed) {
                return true;
            }
            if (deren::engine::is_failure(status)) {
                exit_code = 4;
                return true;
            }
            return false;
        };

        // begin_frame() answers nullopt only when the previous frame was begun but never finished.
        // The first occurrence is worth one line; a per-frame line would bury it.
        bool input_frame_reuse_logged = false;

        while (true) {
            if (capture.frames > 0 && captured_frames == disable_streaming_frame) {
                runtime.set_visibility_texture_streaming(false);
            }
            // Phase 1: poll window events (ESC / native close -> closed, minimized -> skipped)
            deren::engine::frame_status const polled = runtime.poll_events(true);
            if (ends_session(polled)) {
                break;
            }
            if (polled == deren::engine::frame_status::skipped) {
                frame_stats.on_skipped();
                // A MINIMIZED WINDOW IS NOT A BUSY WAIT. poll_events() left was_minimized set, so the
                // first frame after the restore rebuilds the swapchain below; until then there is no
                // work at all, and yielding in a tight loop burned an entire core for as long as the
                // window stayed minimized.
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                continue;
            }
            runtime.recreate_if_minimized();
            // dt: the wall clock, clamped - UNLESS the capture asked for a frame-indexed clock.
            float const dt = capture.animation_seconds_per_frame != 0.0f
                                 ? capture.animation_seconds_per_frame
                                 : static_cast<float>(std::min(frame_clock.delta_seconds(), 0.25));
            // the managed game drives the scene here: node transforms, spawns, script ticks
            if (auto const input_frame = action_state.begin_frame(); input_frame.has_value()) {
                if (!script_scene.update(dt, *input_frame)) {
                    // A failed script frame still owes the log file its flush and the audio session
                    // its teardown, so leave through the loop's single exit instead of returning.
                    exit_code = 2;
                    break;
                }
                bindings::finish_script_frame(managed_binding);
            } else if (!input_frame_reuse_logged) {
                input_frame_reuse_logged = true;
                deren::utility::error("input: the action state was begun and never finished; frames are skipped");
            }
            bindings::prepare_frame(managed_binding);
            // Scripted capture: the camera sweep, advanced by the number of PRESENTED frames - a frame
            // index, not a clock reading, so two runs of one sweep are byte-identical. It has to happen
            // before pace_and_acquire(), which is the phase that writes the camera UBO.
            if (capture.sweep_yaw_deg_per_frame != 0.0f) {
                runtime.camera.yaw = sweep_base_yaw + glm::radians(capture.sweep_yaw_deg_per_frame) * static_cast<float>(captured_frames);
            }
            runtime.require_scene_color(game_ui && game_ui->content().uses_scene_texture());
            // Phase 2: pace + acquire the next frame slot.
            deren::engine::frame_status const paced = runtime.pace_and_acquire();
            if (ends_session(paced)) {
                break;
            }
            if (paced == deren::engine::frame_status::skipped) {
                frame_stats.on_skipped();
                // THE MANAGED TICK ALREADY RAN THIS ITERATION: begin_frame() refuses to hand out a
                // second input frame until finish_frame() closes this one, so a skip that forgot it
                // would stop the game's update() for the rest of the session.
                action_state.finish_frame();
                std::this_thread::yield();
                continue;
            }
            // Animation writes to the acquired slot before recording begins.
            bindings::update_animation(managed_binding.animation, dt);
            // Phase 3: record + submit + present the paced frame
            // The before-frame boundary lives here, past every skip path, so before and after are
            // always handed out as a pair. The cost: the camera UBO was already written by
            // pace_and_acquire(), so a before-frame task that moves the camera shows the move one
            // frame later.
            if (!script_scene.signal_before_frame()) {
                // Same reason as the failed script frame: the after-loop teardown still has to run.
                exit_code = 3;
                break;
            }
            deren::engine::frame_status const rec = runtime.begin_recording();
            if (ends_session(rec)) {
                break;
            }
            if (game_ui) {
                auto* image = runtime.rhi_face().frames->frame_image();
                auto const extent = image->extent();
                // The document is authored in density-independent pixels: on a 150%/200% window the
                // framebuffer is larger than the window, and the ratio is what keeps the HUD the
                // authored size instead of shrinking it. Headless windows report 0 and use 1.
                int window_width = 0;
                int window_height = 0;
                window.window_size(window_width, window_height);
                float const framebuffer_ratio =
                    window_width > 0 && window_height > 0
                        ? static_cast<float>(extent.width) / static_cast<float>(window_width)
                        : 1.0F;
                float const monitor_ratio = window.content_scale();
                float const pixel_ratio = monitor_ratio > framebuffer_ratio ? monitor_ratio : framebuffer_ratio;
                // A document may show the 3D scene itself (`deren://scene`): hand the frame's resolved color
                // image over so the overlay samples it instead of an atlas. The image exists only on frames
                // a resolve finishes (FXAA/upscale); on the others the viewport element draws nothing.
                auto const scene_color = runtime.current_scene_color();
                deren::ui::scene_texture const scene_texture{.image = scene_color.image};
                if (!game_ui->prepare(extent.width, extent.height, image->format(),
                                      runtime.rhi_face().frames->walk_frames()->position(), pixel_ratio,
                                      scene_texture)) {
                    return fail_project("RmlUi could not prepare its overlay");
                }
                if (!document_ui_holder->has_managed_document()) {
                    for (auto const& event : game_ui->content().take_events()) {
                        deren::utility::log("rmlui: {} {} {}", event.type, event.id, event.value);
                        if (event.type == "click" && event.id == "apply") {
                            game_ui->content().set_text("status", game_ui->content().value("name"));
                        }
                    }
                }
            }
            runtime.prepare_scene_recording();
            deren::engine::frame_status const recorded = runtime.record_graph();
            if (ends_session(recorded)) {
                break;
            }
            deren::engine::frame_status const ended = runtime.end_recording();
            if (ends_session(ended)) {
                break;
            }
            deren::engine::frame_status const result = runtime.submit_and_present();
            if (ends_session(result)) {
                break;
            }
            if (result == deren::engine::frame_status::skipped) {
                frame_stats.on_skipped();
                // THE TICK MUST STILL CLOSE: the frame was recorded but never presented, and the
                // managed update that ran earlier in this iteration is waiting for its finish.
                action_state.finish_frame();
                std::this_thread::yield();
                continue;
            }
            action_state.finish_frame();

            // A frame was presented: publish its stamp for cheap readers (frame_clock)
            ++resource_frame;
            if (resource_trace_path && (resource_frame % 10 == 0 || resource_frame == static_cast<std::uint64_t>(capture.frames))) {
                sample_resources();
            }
            if (frame_trace_path) {
                auto const boundary = std::chrono::steady_clock::now();
                frame_trace.emplace_back(std::chrono::duration<double, std::milli>(boundary - trace_origin).count(),
                                         std::chrono::duration<double, std::milli>(boundary - trace_previous).count());
                trace_previous = boundary;
            }
            splash.close();
            frame_clock.stamp();
            // The host only reports the frame boundary. Managed code drains its own queues here and
            // reports back through native_api notify_rendering; no managed callable is stored on
            // the native side.
            if (!script_scene.signal_after_frame()) {
                exit_code = 3;
                break;
            }

            // scripted capture: once the requested number of frames has been PRESENTED, request the
            // screenshot from the runtime - the F12 block below consumes the request in this same
            // iteration, so the capture happens on a fully warmed-up frame
            if (capture.frames > 0 && ++captured_frames >= capture.frames) {
                runtime.request_screenshot();
            }

            // fps statistics: accumulate the frame gap into the rolling window
            frame_stats.tick();
            if (frame_stats.window_rolled()) {
                deren::utility::log("fps: {:.1f} ({:.2f} ms/frame)", frame_stats.window_fps(), frame_stats.window_frame_ms());
            }

            // F12 / managed screenshot request: the runtime reports the request (edge-triggered in
            // poll_events), main captures the presented swapchain image and writes it as a PNG.
            if (runtime.consume_screenshot_request()) {
                auto const image = runtime.acquire_current_frame_image();
                if (!image) {
                    deren::utility::log("screenshot failed: {}", image.error());
                } else {
                    // base directory from [paths] screenshot_dir (empty = the current working
                    // directory); created on demand so a fresh checkout can capture immediately
                    std::filesystem::path directory(settings.paths.screenshot_dir);
                    if (!directory.empty()) {
                        std::error_code ec;
                        std::filesystem::create_directories(directory, ec);
                        if (ec) {
                            deren::utility::log("screenshot: cannot create '{}' - saving to the working directory", directory.string());
                            directory.clear();
                        }
                    }
                    std::filesystem::path const path = directory / deren::utility::vessel::format("screenshot_{:%Y%m%d_%H%M%S}.png", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
                    if (auto const written = utility::write_png(path, image->width, image->height, image->rgba)) {
                        deren::utility::log("screenshot saved: {} ({}x{})", path.string(), image->width, image->height);
                    } else {
                        deren::utility::log("screenshot save failed: {}", written.error());
                    }
                    // ... AND THE POSE THAT FRAME WAS RENDERED WITH, so a screenshot is reproducible.
                    log_camera_pose("screenshot");
                }
                // scripted capture: the frame is captured (saved or not), so leave the render loop
                if (capture.frames > 0) {
                    break;
                }
            }
        }

        // The pose the session ENDED on, so a view reached by orbiting can be written down.
        log_camera_pose("exit");
        // 15. Wait for the GPU to finish; primitives and pipelines are released by the runtime destructor
        runtime.rhi_face().wait_idle();
        if (resource_trace_path) {
            std::ofstream trace(resource_trace_path, std::ios::binary | std::ios::out);
            trace << "frame,supported,gpu_buffer_local,gpu_image_local,gpu_total_local,gpu_peak_local,gpu_total,gpu_reserved,gpu_reserved_local,cpu_current,cpu_peak\n";
            for (auto const& sample : resource_trace) {
                trace << deren::utility::vessel::format("{},{},{},{},{},{},{},{},{},{},{}\n", sample.frame, sample.gpu.supported ? 1 : 0,
                                                        sample.gpu.buffers.current_device_local_bytes, sample.gpu.images.current_device_local_bytes,
                                                        sample.gpu.total.current_device_local_bytes, sample.gpu.total.peak_device_local_bytes, sample.gpu.total.current_bytes,
                                                        sample.gpu.allocator_reserved_bytes, sample.gpu.allocator_device_local_reserved_bytes,
                                                        sample.cpu.current_bytes, sample.cpu.peak_bytes);
            }
            if (!trace) {
                deren::utility::error("benchmark resource trace could not be written");
            }
        }
        if (frame_trace_path) {
            std::ofstream trace(frame_trace_path, std::ios::binary | std::ios::out);
            trace << "frame,unix_ms,interval_ms\n";
            for (std::size_t i = 0; i < frame_trace.size(); ++i) {
                trace << deren::utility::vessel::format("{},{:.6f},{:.6f}\n", i + 1, trace_unix_ms + frame_trace[i].first, frame_trace[i].second);
            }
            if (!trace) {
                deren::utility::error("benchmark frame trace could not be written");
            }
        }
        deren::utility::log("render loop finished");
        // The log sink is asynchronous: a session that ends with an error code must still have its
        // last lines on disk before the process returns.
        deren::utility::wait_log_all();
        return exit_code;
    }
} // namespace deren::app
