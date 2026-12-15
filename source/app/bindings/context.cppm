module deren.app.application:bindings;

import deren.vstd;
import deren.app.scripting;
import deren.utility;
import deren.utility.shared;
import deren.app.glfw;
import deren.app.renderer;
import :animation_state;
import deren.engine.gaussian_splatting.raster;
import deren.engine.primitive;
import deren.engine.render_layout;
import deren.engine.runtime;
import deren.engine.scene_tree;
import deren.promise.gui;
import deren.scripting.managed_host;

namespace deren::app {
    /// One leaf's material state across pipeline switches. `base` is the material the leaf used
    /// before the first `unlit` switch, `unlit` the clone made from it; both are kept so switching
    /// back and forth reuses the same rows instead of growing the material table every time.
    struct pipeline_material_row {
        deren::engine::material_id base{};
        deren::engine::material_id unlit{};
        bool base_recorded = false;
    };
    using pipeline_material_bases = std::unordered_map<std::uint64_t, pipeline_material_row>;

    struct managed_cloud_binding {
        std::shared_ptr<deren::engine::gaussian_splatting::raster_asset const> asset;
        std::uint64_t stable_id;
    };

    namespace bindings {
        // Borrowed for the session. Offscreen windows have no native handle.
        struct binding_services {
            engine::runtime* const runtime;
            app_renderer* const renderer;
            glfw_window* const window;
        };

        struct environment_state {
            utility::vessel::array<float, 3> sun_direction;
            std::filesystem::path cache_dir;
            bool slot0_environment_set = false;
            // One request per slot. An empty path selects procedural sky.
            utility::vessel::array<std::optional<std::filesystem::path>, engine::render_layout::heap_environment_capacity>
                pending{};
        };

        struct toon_state {
            // Reads return the latest rig even before the frame thread publishes it.
            scripting::toon_rig_desc rig{};
            bool pending = false;
        };

        struct camera_binding_state {
            // Zero explicitly restores the window aspect. No value leaves it unchanged.
            std::optional<float> pending_aspect;
            std::optional<float> logged_aspect;
        };

        struct asset_state {
            // The radius of the largest scene bound so far: `enable_shadows` remembers the extent
            // the camera's far plane needs, so it is re-run only when a later bind is bigger.
            float shadow_scene_radius = 0.0f;
            // THE UPLOADED SPLAT CLOUDS, keyed by library id. A cloud is a device asset (its static
            // tables are built once), so a second placement of the same asset reuses it instead of
            // re-reading and re-uploading the `.ply`. `next_cloud_id` is the per-instance stable id the
            // splat sort needs as its deterministic tie-break.
            deren::utility::vessel::vector<
                std::pair<std::string, std::shared_ptr<deren::engine::gaussian_splatting::raster_asset const>>>
                clouds;
            std::uint64_t next_cloud_id = 1;
        };

        struct material_state {
            // Per-leaf material state for pipeline switches, keyed by the leaf's lifetime id
            // (pointer identity alone would reuse a freed leaf's entry).
            pipeline_material_bases pipeline_bases;
            // THE MANAGED OBJECT OVERRIDES, keyed by the leaf's lifetime id (pointer identity alone
            // would reuse a freed leaf's entry). `base` is the row the leaf pointed at when the
            // override first appeared, `clone` is the engine row that carries the factors, and the
            // factors themselves are rebuilt from `base` on every call so they never compound.
            struct material_override_row {
                deren::engine::material_id base{};
                deren::engine::material_id clone{};
                bool base_recorded = false;
            };
            std::unordered_map<std::uint64_t, material_override_row> overrides;
        };

        struct ui_state {
            struct debug_window {
                deren::gui::panel* panel = nullptr;
                bool submitted = false;
            };
            deren::utility::vessel::unordered_map<std::string, debug_window> windows;
            // Widget calls apply to the current begin/end pair.
            deren::gui::panel* panel = nullptr;
            bool panel_open = false;
            bool available = false;
            // The size a panel falls back to when the game names none (`[gui] panel_width/panel_height`).
            float default_width = 380.0F;
            float default_height = 140.0F;
        };
    } // namespace bindings

    // All native hosts borrow this address until the script session stops.
    struct managed_bind_context {
        managed_bind_context(engine::runtime& runtime, app_renderer& renderer, glfw_window& window,
                             scripting::toon_rig_desc const& rig, utility::vessel::array<float, 3> const& sun_direction)
            : services{&runtime, &renderer, &window}
            , environment{sun_direction, utility::executable_directory() / "environment-cache"}
            , toon{rig} {
        }
        managed_bind_context(managed_bind_context const&) = delete;
        managed_bind_context& operator=(managed_bind_context const&) = delete;

        bool starting = true;
        bindings::binding_services services;
        bindings::environment_state environment;
        bindings::toon_state toon;
        bindings::camera_binding_state camera;
        bindings::asset_state assets;
        bindings::material_state materials;
        bindings::ui_state ui;
        animation_binding_state animation;
    };

    bool apply_pipeline_to_subtree(engine::runtime& runtime, pipeline_material_bases& bases,
                                   engine::scene_tree::scene_node& node, std::string_view pipeline);

    namespace bindings {
        void finish_script_frame(managed_bind_context& context);
        void prepare_frame(managed_bind_context& context);
        void update_animation(animation_binding_state& animation, float dt);

        void apply_environment_requests(managed_bind_context& context);
        void ensure_default_environment(managed_bind_context& context);
        void apply_camera_requests(managed_bind_context& context);
        void apply_toon_requests(managed_bind_context& context);

        [[nodiscard]] managed_asset_binder make_asset_binder(managed_bind_context& context);
        [[nodiscard]] managed_scene_host make_scene_host(managed_bind_context& context);
        void bind_scene(managed_scene_host& host);
        void bind_window(managed_scene_host& host);
        void bind_camera(managed_scene_host& host);
        void bind_diagnostics(managed_scene_host& host);
        void bind_lighting(managed_scene_host& host);
        void bind_rendering(managed_scene_host& host);
        void bind_toon(managed_scene_host& host);
        void bind_capture(managed_scene_host& host);
    } // namespace bindings
} // namespace deren::app
