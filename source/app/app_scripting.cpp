module;
#include <cstddef> // offsetof

module deren.app.scripting;

import deren.vstd;
import deren.utility;
import deren.scripting.audio_host;

namespace deren::app {
    namespace {
        std::filesystem::path bundled_dotnet_root(std::filesystem::path const& runtime_directory) {
            auto const candidate = runtime_directory / "dotnet";
            std::error_code error;
            return std::filesystem::is_directory(candidate, error) ? candidate : std::filesystem::path{};
        }

        scripting::host_paths host_paths_for(std::filesystem::path const& assembly) {
#if defined(_WIN32)
            constexpr char const* nethost_library = "nethost.dll";
#elif defined(__APPLE__)
            constexpr char const* nethost_library = "libnethost.dylib";
#else
            constexpr char const* nethost_library = "libnethost.so";
#endif
            auto const runtime_dir = utility::executable_directory() / "managed";
            return {.assembly = assembly.filename() == "scripts_base.dll" ? assembly : runtime_dir / "scripts_base.dll",
                    .runtime_config = runtime_dir / "scripts_base.runtimeconfig.json",
                    .nethost = runtime_dir / nethost_library,
                    .dotnet_root = bundled_dotnet_root(runtime_dir),
                    .game_assembly = assembly};
        }

        utility::vessel::vector<script_scene*>& active_scenes() {
            static utility::vessel::vector<script_scene*> scenes;
            return scenes;
        }

        script_scene* starting_scene = nullptr;

        // How long one frame boundary may stay unanswered before the host treats the managed side as
        // dead. 0 waits forever, which a debugger breakpoint or a deliberately long blocking task
        // needs; native_api.set_frame_boundary_timeout (ABI 35) is the only writer, and it runs on
        // the render thread or a frame-event worker, hence the atomic.
        std::atomic<std::uint32_t> frame_boundary_timeout_ms{5000};

        // A cap that still leaves room for a long task while keeping a stuck boundary visible as an
        // error inside the same minute rather than as a process that appears hung.
        constexpr std::uint32_t frame_boundary_timeout_cap_ms = 600000;
    } // namespace

    // ABI 31: THE GAME'S INPUT HANDLER. One game, one handler, so the slot is file scope; the app
    // delivers on the render thread as events happen, which is why nothing here allocates. Declared
    // above stop() so a stopped session can drop it: the managed delegate points into a host that is
    // about to unload, and a stale slot would call into it on the next event.
    namespace {
        void (*input_callback)(void* context, scripting::input_event const* event) = nullptr;
        void* input_context = nullptr;
    } // namespace

    void script_scene::stop() {
        if (std::exchange(this->running, false) && this->scripts.stop != nullptr &&
            this->scripts.stop() != scripting::script_status::success) {
            utility::log("scripts: managed game stopped with script errors");
        }
        input_callback = nullptr;
        input_context = nullptr;
        this->clear_asset_binder();
    }

    script_scene::~script_scene() {
        this->stop();
        if (this->owns_audio_session) {
            scripting::audio_host::end_session();
        }
        auto& scenes = active_scenes();
        std::erase(scenes, this);
        if (tree_id != 0) {
            if (auto* entry = find_managed_tree_entry(tree_id)) {
                entry->active = false;
                entry->owner = nullptr;
            }
        }
        tree = nullptr;
        tree_id = 0;
    }

    scripting::native_api script_scene::native_callbacks() {
        return {.log = log,
                .get_module = get_module,
                .request_screenshot = request_screenshot,
                .set_input_event_callback = set_input_event_callback,
                .abi_layout = abi_layout,
                .notify_rendering = notify_rendering,
                .set_frame_boundary_timeout = set_frame_boundary_timeout,
                .panic = panic_report};
    }

    std::expected<scripting::startup_options, std::string> script_scene::preinit(std::filesystem::path const& assembly,
                                                                                 std::int32_t argc, char** argv) {
        auto paths = host_paths_for(assembly);
        paths.argc = argc;
        paths.argv = argv;
        if (!paths.dotnet_root.empty()) {
            utility::log("scripts: using bundled .NET runtime at '{}'", paths.dotnet_root.string());
        }
        scripting::startup_options options{};
        auto const result = scripting::configure_managed_host(paths, native_callbacks(), options);
        if (result.status != scripting::host_status::success) {
            if (result.status == scripting::host_status::runtime_discovery_failed ||
                result.status == scripting::host_status::runtime_initialization_failed) {
                return std::unexpected(
                    std::format("Cannot start .NET 10 for '{}'. Check the installed runtime (host detail 0x{:08x}).",
                                assembly.string(), static_cast<std::uint32_t>(result.detail)));
            }
            return std::unexpected(
                std::format("Cannot configure managed scripting from '{}' (host status {}, detail 0x{:08x}).",
                            paths.nethost.parent_path().string(), static_cast<int>(result.status),
                            static_cast<std::uint32_t>(result.detail)));
        }
        return options;
    }

    std::expected<void, std::string> script_scene::start(std::filesystem::path const& assembly,
                                                         managed_scene_host const& scene_host,
                                                         std::filesystem::path const& asset_library_root,
                                                         managed_asset_binder const& binder, bool check_project) {
        if (this->owns_audio_session || !scripting::audio_host::begin_session()) {
            return std::unexpected("an audio scripting session is already active");
        }
        this->owns_audio_session = true;
        configure_asset_library(asset_library_root);
        static std::uint64_t next_scene_id = 1;
        scene_id = next_scene_id++;
        host = scene_host;
        tree = nullptr;
        tree_id = 0;
        asset_binder = binder;
        // ABI 45: boxes name colliders by the managed side's own ids, so a fresh scene starts empty; a
        // stale box left from the previous scene would answer sweeps the new document never authored.
        collision_boxes.clear();
        // Release the session on failure so a later launch can acquire it.
        auto const rollback = [this]() {
            host = {};
            asset_binder = {};
            tree = nullptr;
            tree_id = 0;
            // A game that installed its input handler before failing must not leave it behind: the
            // slot outlives the attempt and would deliver the next event into a dead context.
            input_callback = nullptr;
            input_context = nullptr;
            if (std::exchange(owns_audio_session, false)) {
                scripting::audio_host::end_session();
            }
        };

        auto const paths = host_paths_for(assembly);
        starting_scene = this;
        auto const result = scripting::initialize_managed_host(paths, native_callbacks(), scripts);
        starting_scene = nullptr;
        if (result.status != scripting::host_status::success) {
            rollback();
            if (result.status == scripting::host_status::runtime_discovery_failed ||
                result.status == scripting::host_status::runtime_initialization_failed) {
                return std::unexpected(
                    std::format("Cannot start .NET 10 for '{}'. Check the installed runtime (host detail 0x{:08x}).",
                                assembly.string(), static_cast<std::uint32_t>(result.detail)));
            }
            return std::unexpected(
                std::format("Cannot initialize managed scripting from '{}' (host status {}, detail 0x{:08x}).",
                            paths.nethost.parent_path().string(), static_cast<int>(result.status),
                            static_cast<std::uint32_t>(result.detail)));
        }
        if (!check_project && tree == nullptr) {
            rollback();
            return std::unexpected("The managed game did not activate a scene tree.");
        }
        running = true;
        active_scenes().push_back(this);
        utility::log("scripts: managed game initialized from '{}'", assembly.string());
        return {};
    }

    bool script_scene::update(float dt, std::span<std::uint8_t const> input_frame) const {
        scripting::frame_info const frame{.scene = scene_id,
                                          .delta_time = dt,
                                          .input_count = static_cast<std::uint32_t>(input_frame.size()),
                                          .input = input_frame.data()};
        if (scripts.update(&frame) != scripting::script_status::success) {
            utility::error("scripts: could not update managed scene");
            return false;
        }
        return true;
    }

    bool script_scene::await_frame_callback(void (*callback)()) {
        {
            std::lock_guard const lock(frame_mutex);
            frame_pending = true;
        }
        // Only announce the boundary: managed code copies what it needs, runs the batch on its own
        // worker thread and answers through native_api notify_rendering.
        callback();
        std::unique_lock lock(frame_mutex);
        // A managed side that throws its way out of a batch never answers. One timeout and one
        // error line is the whole cost; the flag is cleared so the next frame starts clean. A
        // timeout of 0 waits without a deadline, which is what a breakpoint in a callable needs.
        auto const timeout_ms = frame_boundary_timeout_ms.load(std::memory_order_relaxed);
        bool answered = true;
        if (timeout_ms == 0) {
            frame_cv.wait(lock, [this] { return !frame_pending; });
        } else {
            answered = frame_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] { return !frame_pending; });
        }
        if (!answered) {
            frame_pending = false;
            utility::error("scripts: managed code did not answer a frame boundary within {} ms", timeout_ms);
        }
        return answered;
    }

    scripting::script_status script_scene::set_frame_boundary_timeout(std::uint32_t const milliseconds) {
        if (milliseconds > frame_boundary_timeout_cap_ms) {
            return scripting::script_status::invalid_argument;
        }
        frame_boundary_timeout_ms.store(milliseconds, std::memory_order_relaxed);
        return scripting::script_status::success;
    }

    bool script_scene::signal_before_frame() {
        if (scripts.before_frame == nullptr) {
            return true;
        }
        return await_frame_callback(scripts.before_frame);
    }

    bool script_scene::signal_after_frame() {
        if (scripts.after_frame == nullptr) {
            return true;
        }
        return await_frame_callback(scripts.after_frame);
    }

    void script_scene::clear_asset_binder() noexcept {
        asset_binder = {};
    }

    script_scene* script_scene::find_scene(std::uint64_t const scene) {
        for (auto* candidate : active_scenes()) {
            if (candidate->scene_id == scene) {
                return candidate;
            }
        }
        return nullptr;
    }

    // ABI 31: THE GAME'S INPUT HANDLER. The storage is declared above stop(), which clears it.
    void script_scene::set_input_event_callback(void (*callback)(void* context, scripting::input_event const* event),
                                                void* context) {
        input_callback = callback;
        input_context = context;
    }

    void script_scene::publish_input_event(scripting::input_event const& event) {
        if (input_callback != nullptr) {
            input_callback(input_context, &event);
        }
    }

    script_scene* script_scene::current_owner() {
        if (starting_scene != nullptr) {
            return starting_scene;
        }
        auto& scenes = active_scenes();
        return scenes.empty() ? nullptr : scenes.back();
    }
    scripting::script_status script_scene::panic_report(scripting::utf8_view const message,
                                                        scripting::utf8_view const source_file, std::uint32_t const line,
                                                        scripting::utf8_view const managed_stack) {
        // A null pointer with a non-zero length is the only shape rejected, and that rejection is
        // for a caller that built the view wrong, not a limit on the report: empty strings are
        // normal (a fault with no message, a location the managed side did not have).
        auto const valid = [](scripting::utf8_view const value) { return value.length == 0 || value.data != nullptr; };
        if (!valid(message) || !valid(source_file) || !valid(managed_stack)) {
            return scripting::script_status::invalid_argument;
        }
        auto const view = [](scripting::utf8_view const value) {
            return value.length == 0 ? std::string_view{} : std::string_view(value.data, value.length);
        };
        script_scene* const owner = current_owner();
        if (owner == nullptr || owner->host.panic == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.panic(owner->host.context, line, view(message), view(source_file), view(managed_stack))
                   ? scripting::script_status::success
                   : scripting::script_status::script_failure;
    }
    void script_scene::log(char const* text, std::uint32_t length) {
        utility::log("scripts: {}", std::string_view{text, length});
    }

    void script_scene::install_document_ui(scripting::rml_ui_api const* table) noexcept {
        this->document_ui = table;
    }

    scripting::script_status script_scene::get_module(std::uint32_t const module, void const** table,
                                                      std::uint32_t* const byte_size) {
        if (table == nullptr || byte_size == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *table = nullptr;
        *byte_size = 0;
        if (module == static_cast<std::uint32_t>(scripting::native_module::node_bounds)) {
            struct node_bounds_api {
                decltype(&script_scene::query_node_bounds) query;
                decltype(&script_scene::pick_node) pick;
                decltype(&script_scene::query_node_space) space;
            };
            static constexpr node_bounds_api bounds{query_node_bounds, pick_node, query_node_space};
            *table = &bounds;
            *byte_size = sizeof(bounds);
            return scripting::script_status::success;
        }
        if (module == static_cast<std::uint32_t>(scripting::native_module::asset_catalog)) {
            struct catalog_api {
                decltype(&asset_catalog_directory) directory;
            };
            static constexpr catalog_api catalog{asset_catalog_directory};
            *table = &catalog;
            *byte_size = sizeof(catalog);
            return scripting::script_status::success;
        }
        if (module == static_cast<std::uint32_t>(scripting::native_module::collision)) {
            // ABI 45: the whole table, or nothing. The entries are positional, so a partial table would
            // bind a caller to the wrong function; a host without the kernel answers module_unavailable.
            static constexpr scripting::collision_api collision_api{.world_reset = collision_world_reset,
                                                                    .add_box = collision_add_box,
                                                                    .remove_box = collision_remove_box,
                                                                    .sweep_capsule = collision_sweep_capsule,
                                                                    .move_capsule = collision_move_capsule,
                                                                    .find_floor = collision_find_floor};
            *table = &collision_api;
            *byte_size = sizeof(collision_api);
            return scripting::script_status::success;
        }
        constexpr auto rml_ui = static_cast<std::uint32_t>(scripting::native_module::rml_ui);
        constexpr auto rml_ui_extended = static_cast<std::uint32_t>(scripting::native_module::rml_ui_extended);
        if (module == rml_ui || module == rml_ui_extended) {
            auto const* owner = current_owner();
            if (!owner || !owner->document_ui) {
                return scripting::script_status::module_unavailable;
            }
            *table = owner->document_ui;
            *byte_size =
                module == rml_ui_extended ? sizeof(scripting::rml_ui_api) : offsetof(scripting::rml_ui_api, set_markup);
            return scripting::script_status::success;
        }
        if (module == static_cast<std::uint32_t>(scripting::native_module::audio)) {
            *table = &scripting::audio_host::table();
            *byte_size = sizeof(scripting::audio_api);
            return scripting::script_status::success;
        }
        if (module == static_cast<std::uint32_t>(scripting::native_module::ui)) {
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
            *table = &ui_api;
            *byte_size = sizeof(ui_api);
            return scripting::script_status::success;
        }
        if (module != static_cast<std::uint32_t>(scripting::native_module::scene)) {
            return scripting::script_status::module_unavailable;
        }
        static constexpr scripting::scene_api scene_api{.get_transform = get_transform,
                                                        .set_transform = set_transform,
                                                        .try_spawn = try_spawn,
                                                        .try_despawn = try_despawn,
                                                        .create_scene_tree = create_scene_tree,
                                                        .activate_scene = activate_scene,
                                                        .get_active_scene = get_active_scene,
                                                        .deactivate_scene = deactivate_scene,
                                                        .destroy_scene_tree = destroy_scene_tree,
                                                        .create_node = create_node,
                                                        .destroy_node = destroy_node,
                                                        .get_node_transform = get_node_transform,
                                                        .set_node_transform = set_node_transform,
                                                        .set_node_visible = set_node_visible,
                                                        .list_asset = list_asset,
                                                        .load_asset = load_asset,
                                                        .release_asset = release_asset,
                                                        .bind_asset = bind_asset,
                                                        .get_camera = get_camera,
                                                        .set_camera = set_camera,
                                                        .set_environment_hdr = set_environment_hdr,
                                                        .asset_pipeline_count = asset_pipeline_count,
                                                        .asset_pipeline = asset_pipeline,
                                                        .asset_default_pipeline = asset_default_pipeline,
                                                        .set_pipeline = set_pipeline,
                                                        .set_exposure = set_exposure,
                                                        .set_tone_mapping = set_tone_mapping,
                                                        .set_environment = set_environment,
                                                        .set_sun_intensity = set_sun_intensity,
                                                        .set_bloom = set_bloom,
                                                        .set_fxaa = set_fxaa,
                                                        .set_taa = set_taa,
                                                        .set_ssao = set_ssao,
                                                        .set_gbuffer_debug = set_gbuffer_debug,
                                                        .set_sun_direction = set_sun_direction,
                                                        .set_area_light = set_area_light,
                                                        .set_clustered_lights = set_clustered_lights,
                                                        .set_point_lights = set_point_lights,
                                                        .set_material_override = set_material_override,
                                                        .set_max_fps = set_max_fps,
                                                        .set_toon_shading = set_toon_shading,
                                                        .set_shadow_enabled = set_shadow_enabled,
                                                        .asset_face_frame = asset_face_frame,
                                                        .set_head_basis = set_head_basis,
                                                        .set_capture_camera = set_capture_camera,
                                                        .request_radiance_capture = request_radiance_capture,
                                                        .acquire_radiance_image = acquire_radiance_image,
                                                        .reset_temporal_history = reset_temporal_history,
                                                        .write_radiance_cube = write_radiance_cube,
                                                        .get_animation_state = get_animation_state,
                                                        .animation_playable_count = animation_playable_count,
                                                        .animation_playable_name = animation_playable_name,
                                                        .select_animation = animation_select,
                                                        .set_animation_playing = animation_set_playing,
                                                        .set_animation_speed = animation_set_speed,
                                                        .set_animation_time = animation_set_time,
                                                        .node_child_count = node_child_count,
                                                        .node_child = node_child,
                                                        .node_name = node_name,
                                                        .get_node_flags = get_node_flags,
                                                        .set_node_flags = set_node_flags,
                                                        .reparent_node = reparent_node,
                                                        .viewport_size = viewport_size,
                                                        .project_point = project_point,
                                                        .screen_ray = screen_ray,
                                                        .query_counters = query_counters,
                                                        .gpu_timing_summary = gpu_timing_summary,
                                                        .set_toon_rig = set_toon_rig,
                                                        .get_toon_rig = get_toon_rig,
                                                        .set_node_name = set_node_name,
                                                        .set_scene_aspect = set_scene_aspect,
                                                        .window_minimize = window_minimize,
                                                        .window_toggle_maximize = window_toggle_maximize,
                                                        .window_is_maximized = window_is_maximized,
                                                        .window_close = window_close,
                                                        .window_begin_drag = window_begin_drag,
                                                        .cross_fade_animation = animation_cross_fade,
                                                        .destroy_children = destroy_children,
                                                        .destroy_children_range = destroy_children_range,
                                                        .destroy_roots = destroy_roots};
        *table = &scene_api;
        *byte_size = sizeof(scene_api);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::abi_layout(scripting::abi_layout_entry* const out, std::uint32_t const capacity) {
        using scripting::abi_type;
        // ABI 33: one entry per struct the managed side mirrors. The module tables are not listed:
        // get_module() reports their size, so scene_api and ui_api each check their own table.
        constexpr scripting::abi_layout_entry entries[] = {
            {.type = abi_type::native_api, .size = sizeof(scripting::native_api)},
            {.type = abi_type::managed_api, .size = sizeof(scripting::managed_api)},
            {.type = abi_type::frame_info, .size = sizeof(scripting::frame_info)},
            {.type = abi_type::transform_value, .size = sizeof(scripting::transform_value)},
            {.type = abi_type::input_event, .size = sizeof(scripting::input_event)},
            {.type = abi_type::point_light_desc, .size = sizeof(scripting::point_light_desc)},
            {.type = abi_type::material_override_desc, .size = sizeof(scripting::material_override_desc)},
            {.type = abi_type::startup_options, .size = sizeof(scripting::startup_options)},
            {.type = abi_type::head_basis_desc, .size = sizeof(scripting::head_basis_desc)},
            {.type = abi_type::face_frame_desc, .size = sizeof(scripting::face_frame_desc)},
            {.type = abi_type::animation_state, .size = sizeof(scripting::animation_state)},
            {.type = abi_type::diagnostic_counters, .size = sizeof(scripting::diagnostic_counters)},
            {.type = abi_type::toon_rig_desc, .size = sizeof(scripting::toon_rig_desc)},
            // ABI 42: the rml_ui table's pointer-event payload. The table itself is checked where the
            // managed side installs it, like scene_api and ui_api.
            {.type = abi_type::rml_ui_event, .size = sizeof(scripting::rml_ui_event)},
            // ABI 45: the collision module's payloads. The table itself is checked where the managed side
            // installs it, like scene_api and ui_api.
            {.type = abi_type::collision_box_desc, .size = sizeof(scripting::collision_box_desc)},
            {.type = abi_type::collision_capsule_desc, .size = sizeof(scripting::collision_capsule_desc)},
            {.type = abi_type::collision_hit_desc, .size = sizeof(scripting::collision_hit_desc)},
            {.type = abi_type::collision_move_desc, .size = sizeof(scripting::collision_move_desc)},
            {.type = abi_type::collision_floor_desc, .size = sizeof(scripting::collision_floor_desc)},
        };
        constexpr auto count = static_cast<std::uint32_t>(std::size(entries));
        if (out == nullptr || capacity < count) {
            return scripting::script_status::invalid_argument;
        }
        for (std::uint32_t index = 0; index < count; ++index) {
            out[index] = entries[index];
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::notify_rendering() {
        script_scene* const owner = current_owner();
        if (owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        std::lock_guard const lock(owner->frame_mutex);
        if (!owner->frame_pending) {
            // Nothing is waiting: a duplicate or out-of-step answer. Reporting it keeps such a
            // managed side visible instead of letting the call settle some later frame's wait.
            return scripting::script_status::invalid_argument;
        }
        owner->frame_pending = false;
        owner->frame_cv.notify_all();
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::activate_scene(std::uint64_t const tree) {
        if (starting_scene == nullptr || tree == 0) {
            return scripting::script_status::invalid_argument;
        }
        auto* entry = find_managed_tree_entry(tree);
        if (entry == nullptr || entry->value == nullptr || entry->owner != nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (starting_scene->tree_id != 0) {
            return scripting::script_status::invalid_argument;
        }
        entry->owner = starting_scene;
        entry->active = true;
        starting_scene->tree = entry->value;
        starting_scene->tree_id = entry->id;
        if (starting_scene->host.set_scene == nullptr ||
            !starting_scene->host.set_scene(starting_scene->host.context, *entry->value)) {
            entry->owner = nullptr;
            entry->active = false;
            starting_scene->tree = nullptr;
            starting_scene->tree_id = 0;
            return scripting::script_status::invalid_argument;
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_active_scene(std::uint64_t* tree) {
        if (tree == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *tree = 0;
        for (auto* candidate : active_scenes()) {
            if (candidate->tree_id != 0) {
                *tree = candidate->tree_id;
                return scripting::script_status::success;
            }
        }
        return scripting::script_status::scene_not_found;
    }
} // namespace deren::app
