// Headless unit tests: app_config (pure CPU) ===================================
// The test executable runs in the build's per-test scratch directory (see the CMakeLists.txt
// VR_BUILD_TESTS block), so fixtures are addressed through the absolute VR_TEST_SOURCE_DIR the
// build injects rather than relative to the working directory.
#include "vk_test.h"

#include <cmath>
#include <limits>

import deren.vstd;
import deren.utility.shared;
import deren.application_configuration;

namespace {
    void test_input_actions() {
        using namespace deren::input;
        action_binding const actions[]{{"move", {'a', 'd'}}};
        action_state state{actions};
        state.set_key('a', true);
        state.set_key('d', true);
        state.set_key('a', false);
        auto const first = state.begin_frame();
        CHECK(first && (*first)[0] == (down | pressed));
        state.set_key('d', false);
        CHECK(!state.begin_frame());
        state.finish_frame();
        auto const second = state.begin_frame();
        CHECK(second && (*second)[0] == released);
        state.finish_frame();
        state.set_key('a', true);
        state.set_key('a', false);
        auto const tap = state.begin_frame();
        CHECK(tap && (*tap)[0] == (pressed | released));
        state.finish_frame();
        state.set_key('d', true);
        CHECK(state.begin_frame().has_value());
        state.finish_frame();
        state.release_keys();
        auto const unfocused = state.begin_frame();
        CHECK(unfocused && (*unfocused)[0] == released);
    }

    void test_project_launch_settings() {
        namespace fs = std::filesystem;
        auto const root = fs::absolute("test-game");
        fs::create_directories(root / "scenes");
        auto const manifest = root / "deren.toml";
        auto const scene = root / "scenes" / "main.toml";
        auto const valid_scene = std::string(
            "[paths]\nasset_library = \"unused\"\nscreenshot_dir = \"captures\"\n"
            "[gui]\nrml_document = \"ui/main.rml\"\nrml_font = \"fonts/ui.ttf\"\nrml_fallback_font = \"fonts/fallback.ttf\"\n");
        auto const valid_manifest = std::string("[project]\nname = \"Test Game\"\nmain_scene = \"scenes/main.toml\"\n"
                                                "[paths]\nasset_library = \"assets\"\n"
                                                "[scripts]\nassembly = \"Game.dll\"\n"
                                                "[input.actions]\nmove_left = [\"a\", \"left\"]\n");
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(manifest) << "[project]\nname = \"Test Game\"\nmain_scene = \"scenes/main.toml\"\n"
                                   "[paths]\nasset_library = \"assets\"\n";
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(scene) << "[scene\n";
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(scene) << valid_scene;
        std::ofstream(manifest) << valid_manifest;
        std::ofstream(root / "Game.dll").put('x');
        std::ofstream(manifest, std::ios::app) << "\n[game]\nscene = \"scenes/game.scene.toml\"\n";
        std::ofstream(root / "scenes/game.scene.toml") << "[document]\nversion = 3\n";
        auto const result = deren::app_config::load_project_settings(root);
        CHECK(result.has_value());
        if (result) {
            CHECK(result->name == "Test Game");
            CHECK(result->script_assembly == root / "Game.dll");
            auto const& settings = result->settings;
            CHECK(fs::path(settings.config_file) == scene);
            CHECK(fs::path(settings.paths.asset_library) == root / "assets");
            CHECK(fs::path(settings.paths.screenshot_dir) == root / "captures");
            CHECK(fs::path(settings.gui.rml_document) == root / "ui/main.rml");
            CHECK(fs::path(settings.gui.rml_font) == root / "fonts/ui.ttf");
            CHECK(fs::path(settings.gui.rml_fallback_font) == root / "fonts/fallback.ttf");
            CHECK(settings.scene.objects.empty());
            CHECK(result->input_actions.size() == 1);
        }
        std::ofstream(manifest) << valid_manifest << "\n[game]\nscene = 1\n";
        auto const invalid_game = deren::app_config::load_project_settings(root);
        CHECK(!invalid_game && invalid_game.error().find("[game] scene") != std::string::npos);
        std::ofstream(manifest) << valid_manifest;
        std::ofstream(scene) << "[gui]\nrml_document = \"ui/main.rml\"\n";
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(scene) << "[gui]\nrml_fallback_font = \"fonts/fallback.ttf\"\n";
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(scene) << valid_scene << "[[scene.objects]]\nname = \"Dead\"\nasset = \"helmet\"\n";
        auto const rejected_objects = deren::app_config::load_project_settings(root);
        CHECK(!rejected_objects);
        if (!rejected_objects) {
            CHECK(rejected_objects.error().find("scene.objects") != std::string::npos);
        }
        std::ofstream(scene) << valid_scene;
        std::ofstream(manifest) << "[project]\nname = \"Test Game\"\nmain_scene = \"scenes/main.toml\"\n"
                                   "[paths]\nasset_library = \"assets\"\n";
        auto const missing_scripts = deren::app_config::load_project_settings(root);
        CHECK(!missing_scripts);
        if (!missing_scripts) {
            CHECK(missing_scripts.error().find("[scripts] assembly") != std::string::npos);
        }
        std::ofstream(manifest) << valid_manifest;
        fs::remove(root / "Game.dll");
        CHECK(!deren::app_config::load_project_settings(root));
        std::ofstream(root / "Game.dll").put('x');
        std::ofstream(manifest, std::ios::app) << "toggle_spin = [\"not_a_key\"]\n";
        auto const bad_key = deren::app_config::load_project_settings(root);
        CHECK(!bad_key && bad_key.error().find("not_a_key") != std::string::npos);
        std::ofstream(manifest) << "[project]\nname = \"Test Game\"\n";
        CHECK(!deren::app_config::load_project_settings(root));
        fs::remove_all(root);
    }

    void test_unknown_keys_are_strict_in_project_files() {
        std::ofstream("unknown-config.toml") << "[render]\nwindow_width = 640\nwindow_widht = 1280\n"
                                                "[[scene.objects]]\nname = \"typo\"\nasset = \"helmet\"\ntyop = 1\n";
        auto const valid = deren::app_config::validate_settings_file("unknown-config.toml");
        CHECK(!valid);
        if (!valid) {
            CHECK(valid.error().find("render.window_widht") != std::string::npos);
            CHECK(valid.error().find("scene.objects[].tyop") != std::string::npos);
        }
        auto const settings = deren::app_config::load_settings("unknown-config.toml");
        CHECK(settings.render.window_width == 640);
        CHECK(settings.scene.objects.size() == 1);
        std::filesystem::remove("unknown-config.toml");

        auto const example = deren::app_config::validate_settings_file(VR_TEST_SOURCE_DIR "/config.example.toml");
        CHECK_MSG(example.has_value(), "config.example.toml must satisfy the strict schema");
        if (!example) {
            CHECK_MSG(false, example.error().c_str());
        }
    }

    void test_project_manifest_rejects_unknown_keys() {
        namespace fs = std::filesystem;
        auto const root = fs::absolute("test-project-unknown");
        fs::create_directories(root);
        std::ofstream(root / "deren.toml") << "[project]\nname = \"Bad\"\nmain_scene = \"main.toml\"\n"
                                              "[scripts]\ntypo = 1\n";
        auto const result = deren::app_config::load_project_settings(root);
        CHECK(!result);
        if (!result) {
            CHECK(result.error().find("scripts.typo") != std::string::npos);
        }
        fs::remove(root / "deren.toml");
        fs::remove(root);
    }

    void test_project_arguments_are_explicit() {
        char const* const valid[] = {"deren", "run", "project"};
        CHECK(deren::app_config::validate_project_arguments(3, valid).has_value());
        // THE TAIL BELONGS TO THE PROJECT. Capture flags and selftest switches are forwarded to the
        // managed preinit, so the engine-side check has to let them through - rejecting them would
        // break every automated managed game launch.
        char const* const with_flags[] = {"deren", "run", "project", "--capture-frames=3", "--check-project"};
        CHECK(deren::app_config::validate_project_arguments(5, with_flags).has_value());
        char const* const missing[] = {"deren", "run"};
        CHECK(!deren::app_config::validate_project_arguments(2, missing));
        // THE SUBCOMMAND MUST COME FIRST: the launch path used to search argv for "run", so anything
        // placed before it was accepted and then silently ignored.
        char const* const misplaced[] = {"deren", "--config", "other.toml", "run", "project"};
        auto const rejected_misplaced = deren::app_config::validate_project_arguments(5, misplaced);
        CHECK(!rejected_misplaced);
        if (!rejected_misplaced) {
            CHECK(rejected_misplaced.error().find("usage") != std::string::npos);
        }
        char const* const empty_project[] = {"deren", "run", ""};
        CHECK(!deren::app_config::validate_project_arguments(3, empty_project));
        CHECK(!deren::app_config::validate_project_arguments(0, nullptr));
    }

    template <typename Settings> void check_environment_controls(Settings const& s) {
        if constexpr (requires {
                          s.lighting.environment_rotation;
                          s.lighting.environment_strength;
                          s.lighting.environment_background;
                          s.render.tone_mapping;
                          s.render.exposure;
                      }) {
            CHECK(s.lighting.environment_rotation == 90.0f);
            CHECK(s.lighting.environment_strength == 2.0f);
            CHECK(s.lighting.environment_background == 1);
            CHECK(s.render.tone_mapping == 1);
            CHECK(s.render.exposure == 1.5f);
        } else {
            CHECK_MSG(false, "environment viewing controls must be parsed");
        }
    }

    // THE RIG AND THE IBL KNOBS LIVE IN PROFILE FILES ([toon] profile / [lighting] profile): the parser reads
    // their calibration lanes there, so the profile cases below write the numbers into a
    // profile beside the config and points one key at it. A relative profile path resolves against the config
    // file's directory, which for these temporary files is the test's working directory.
    std::filesystem::path write_profile(char const* config_name, char const* section, char const* suffix,
                                        std::string_view keys) {
        std::filesystem::path const profile(std::string(config_name) + suffix);
        std::ofstream(profile) << keys;
        std::ofstream(config_name) << "[" << section << "]\nprofile = \"" << profile.filename().string() << "\"\n";
        return profile;
    }

    void test_environment_viewing_controls() {
        auto const profile = write_profile("environment-viewing.toml", "lighting", ".profile.toml",
                                           "environment_rotation=90\nenvironment_strength=2\nenvironment_background=1\n");
        std::ofstream("environment-viewing.toml", std::ios::app) << "[render]\ntone_mapping=1\nexposure=1.5\n";
        auto s = deren::app_config::load_settings("environment-viewing.toml");
        check_environment_controls(s);
        std::ofstream("environment-viewing.toml") << "[lighting]\nprofile = \"" << profile.filename().string()
                                                  << "\"\nenvironment_background = 3\nenvironment_color = [0.25, 0.5, 2.0]\n";
        CHECK(deren::app_config::validate_settings_file("environment-viewing.toml").has_value());
        auto const overridden = deren::app_config::load_settings("environment-viewing.toml");
        CHECK(overridden.lighting.environment_background == 3);
        CHECK(overridden.lighting.environment_color[0] == 0.25f);
        CHECK(overridden.lighting.environment_color[1] == 0.5f);
        CHECK(overridden.lighting.environment_color[2] == 1.0f);
        CHECK(overridden.lighting.environment_strength == 2.0f);
        std::filesystem::remove("environment-viewing.toml");
        std::filesystem::remove(profile);
    }

    void test_environment_invalid_controls() {
        auto const profile = write_profile("environment-invalid.toml", "lighting", ".profile.toml",
                                           "environment_rotation=nan\nenvironment_strength=inf\nenvironment_background=99\n"
                                           "environment_blur=nan\nenvironment_color=[nan, -1.0, 2.0]\n");
        std::ofstream("environment-invalid.toml", std::ios::app) << "[render]\nexposure=nan\ntone_mapping=99\n";
        auto s = deren::app_config::load_settings("environment-invalid.toml");
        CHECK(s.lighting.environment_rotation == 0);
        CHECK(s.lighting.environment_strength == 1);
        CHECK(s.lighting.environment_background == 0);
        CHECK(s.lighting.environment_blur == 0.5f);
        CHECK(s.lighting.environment_color[0] == 0.18f);
        CHECK(s.lighting.environment_color[1] == 0);
        CHECK(s.lighting.environment_color[2] == 1);
        CHECK(s.render.exposure == 1 && s.render.tone_mapping == 0);
        std::filesystem::remove("environment-invalid.toml");
        std::filesystem::remove(profile);
    }
    template <typename Settings> void check_presentation_settings(Settings const& settings, bool expected) {
        if constexpr (requires {
                          settings.render.async_present;
                          settings.render.offscreen;
                      }) {
            CHECK(settings.render.async_present == expected);
            CHECK(settings.render.offscreen == expected);
        } else {
            CHECK_MSG(false, "render.async_present and render.offscreen must be configuration settings");
        }
    }
    void test_load_settings_applies_toml() {
        deren::app_config::app_settings const settings =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_full.toml");
        CHECK(settings.model == "Models/tri.gltf");
        CHECK(settings.render.vsync);
        check_presentation_settings(settings, true);
        CHECK(!settings.render.shadow); // fixture: the raster shadow term off (a measurement wants no shadow cost)
        CHECK(settings.render.shadow_cascades == 2);
        CHECK(settings.render.shadow_cascade_blend > 0.24f && settings.render.shadow_cascade_blend < 0.26f);
        CHECK(settings.render.toon_shadow_softness == 0.0f); // the fixture omits the key: the compiled default
        CHECK(settings.render.shadow_map_size == 1024);
        CHECK(!settings.render.clustered_lights); // fixture turns the M5 cluster pass off
        CHECK(settings.lighting.demo_lights == 3);
        CHECK(!settings.render.ssao); // fixture turns the M6 screen-space AO off
        CHECK(settings.render.ssao_radius > 1.49f && settings.render.ssao_radius < 1.51f);
        CHECK(settings.render.ssao_intensity > 0.49f && settings.render.ssao_intensity < 0.51f);
        CHECK(settings.render.ssao_samples == 4);
        CHECK(settings.render.rt_shadows);    // fixture: the ray-traced sun shadows
        CHECK(!settings.render.rt_mask_bake); // fixture: the bake off (the A/B)
        CHECK(settings.render.rt_skin_bake);  // fixture: the per-frame skin refit on
        CHECK(settings.render.furnace);       // fixture: the analytic verification mode
        CHECK(settings.render.unlit);         // fixture: the flat render mode
        CHECK(settings.render.fxaa);
        CHECK(!settings.render.bloom); // fixture turns the bright-pass bloom chain off
        CHECK(settings.render.render_scale > 0.49f &&
              settings.render.render_scale < 0.51f); // fixture: a half-scale render chain
        CHECK(settings.render.upscale == "linear");  // fixture: the bilinear reference the FSR filter is measured against
        CHECK(!settings.render.gpu_timings);
        CHECK(settings.render.gbuffer_debug);
        CHECK(settings.render.gbuffer_channel == 5);
        CHECK(settings.render.taa);
        CHECK(settings.render.taa_blend_static > 0.79f && settings.render.taa_blend_static < 0.81f);
        CHECK(settings.render.taa_blend_min > 0.19f && settings.render.taa_blend_min < 0.21f);
        CHECK(settings.render.subtilis);
        CHECK(settings.render.subtilis_error_px == 2.f && settings.render.subtilis_hysteresis);
        CHECK(settings.render.visibility_buffer); // fixture: the GPU-driven opaque path on (the switch's non-default read-back)
        CHECK(settings.render.visibility_texture_streaming);
        CHECK(settings.render.software_raster); // fixture: the M4 hybrid path on
        CHECK(settings.render.software_raster_threshold_px == 2.f);
        // fixture: the THIRD toon model was PARSED, not merely defaulted - the same trap the `taa` comment
        // records: a parser that silently drops the key still passes a defaults-only test.
        CHECK(settings.render.game_toon);
        CHECK(!settings.gui.show);
        // The IBL bake sizes are compiled constants now ([lighting] env_size/env_mip_count/irr_size/lut_size
        // are gone): the fixture's old irr_size = 64 must be ignored, not merely defaulted, or a config could
        // still change the bake and every measured environment with it.
        // [lighting] area_light_*: the reference package's soft box, with BOTH v1 A/B switches at their
        // NON-default value (false) - so these two CHECKs prove the parser reads the booleans instead of
        // leaving the compiled defaults (true) in place.
        CHECK(settings.lighting.area_light_size > 29.99f && settings.lighting.area_light_size < 30.01f);
        CHECK(settings.lighting.area_light_power > 3999.0f && settings.lighting.area_light_power < 4001.0f);
        CHECK(settings.lighting.area_light_position[0] > -3.01f && settings.lighting.area_light_position[0] < -2.99f);
        CHECK(settings.lighting.area_light_position[1] > 14.99f && settings.lighting.area_light_position[1] < 15.01f);
        CHECK(settings.lighting.area_light_position[2] > 3.99f && settings.lighting.area_light_position[2] < 4.01f);
        CHECK(settings.lighting.area_light_target[0] == 0.0f && settings.lighting.area_light_target[1] == 0.0f &&
              settings.lighting.area_light_target[2] == 0.0f);
        CHECK(settings.lighting.area_light_intensity > 0.99f && settings.lighting.area_light_intensity < 1.01f);
        CHECK(!settings.lighting.area_light_irradiance);
        CHECK(!settings.lighting.area_light_shadow);
        CHECK(settings.lighting.area_light_softness > 0.24f && settings.lighting.area_light_softness < 0.26f);
        CHECK(settings.paths.shaders_dir == "shaders");
        CHECK(settings.paths.screenshot_dir == "captures");
    }

    void test_load_settings_missing_file_keeps_defaults() {
        deren::app_config::app_settings const settings =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/does_not_exist.toml");
        check_presentation_settings(settings, false);
        CHECK(settings.model.empty());
        CHECK(!settings.render.fxaa);
        CHECK(settings.render.bloom);       // default: the bright-pass bloom chain is on
        CHECK(settings.render.gpu_timings); // default: pass timings are collected
        CHECK(!settings.render.gbuffer_debug);
        CHECK(settings.render.gbuffer_channel == 1);
        CHECK(!settings.render.taa);
        // default: the GEOMETRY lane is the opaque path - the frame every recorded reference was made from
        CHECK(!settings.render.subtilis);
        CHECK(settings.render.subtilis_error_px == 1.f && !settings.render.subtilis_hysteresis);
        CHECK(settings.render.subtilis_page_upload_bytes == 8ull << 20);
        CHECK(settings.render.subtilis_resident_page_bytes == 64ull << 20);
        CHECK(!settings.render.visibility_buffer);
        CHECK(!settings.render.visibility_texture_streaming);
        CHECK(!settings.render.software_raster);
        CHECK(settings.render.software_raster_threshold_px == 1.f);
        // default: the GAME-SHADER toon model is OFF - a run that does not ask for it gets the frame the
        // previous chain produces (the flag's contract; `character_forward` is the stage, this is the model).
        CHECK(!settings.render.game_toon);
        CHECK(settings.scene.objects.empty());       // default: the historic single-object import
        CHECK(settings.render.shadow_cascades == 3); // default: three cascades
        CHECK(settings.render.shadow);               // default: the raster shadow term runs (every frame before the key had it)
        CHECK(settings.render.shadow_cascade_blend > 0.09f && settings.render.shadow_cascade_blend < 0.11f);
        CHECK(settings.render.clustered_lights); // default: the cluster pass runs
        CHECK(settings.lighting.demo_lights == 0);
        CHECK(settings.render.ssao); // default: screen-space AO runs
        CHECK(settings.render.ssao_samples == 8);
        CHECK(!settings.render.rt_shadows);   // default: the cascaded shadow maps, not traced rays
        CHECK(!settings.render.rt_mask_bake); // default: OFF - the per-triangle rule measured worse than the raster path
        CHECK(!settings.render.rt_skin_bake); // default: OFF - the bind-pose shadow is what the L2.2b baseline measures
        CHECK(settings.render.shadow_map_size == 2048); // default: 2048^2 per cascade layer
        CHECK(settings.gui.show);
    }

    // The documented example is what users copy: parsing it must succeed and must produce the
    // values its comments claim, or the docs and the parser have drifted apart (M7 collation).
    void test_example_config_matches_documentation() {
        deren::app_config::app_settings const settings =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/config.example.toml");
        CHECK(!settings.config_file.empty()); // parsed, not rejected
        CHECK(!settings.model.empty());
        CHECK(settings.render.window_width == 1080);
        CHECK(settings.render.shadow_cascades == 3);
        CHECK(settings.render.shadow_map_size == 2048);
        CHECK(!settings.render.unlit); // default: the lit PBR path
        CHECK(settings.render.clustered_lights);
        CHECK(settings.render.ssao);
        CHECK(settings.render.ssao_samples == 8);
        CHECK(!settings.render.taa);
        CHECK(!settings.render.subtilis);
        CHECK(settings.render.subtilis_page_upload_bytes == 8ull << 20);
        CHECK(settings.render.subtilis_resident_page_bytes == 64ull << 20);
        CHECK(!settings.render.visibility_buffer); // the example ships the switch OFF (the historic frame)
        CHECK(!settings.render.software_raster);
        CHECK(settings.lighting.demo_lights == 0);
        // The example ships the baked Studio Neutral IBL as its default environment: `[lighting] environment_hdr`
        // is a key the MANAGED host reads for itself (see `collect_unknown_scene_keys`), so this module accepts
        // it and stores nothing. The numeric knobs beside it live in the lighting PROFILE, and the one that used
        // to be baked into the environment cubemap (`environment_intensity`) is no longer a stored setting.
        // [lighting] area_light_*: the example DOCUMENTS the reference package's soft box but ships it OFF
        // (`area_light_size = 0`), which is the byte-identical contract - a config copied from this file
        // renders what the repository rendered before the keys existed, and the block is one edit away.
        CHECK(settings.lighting.area_light_size == 0.0f);
        CHECK(settings.lighting.area_light_power == 0.0f);
        CHECK(settings.lighting.area_light_position[0] == 0.0f && settings.lighting.area_light_position[1] == 0.0f &&
              settings.lighting.area_light_position[2] == 0.0f);
        CHECK(settings.lighting.area_light_intensity > 0.99f && settings.lighting.area_light_intensity < 1.01f);
        CHECK(settings.lighting.area_light_irradiance);
        CHECK(settings.lighting.area_light_shadow);
        CHECK(settings.lighting.area_light_softness == 0.0f);
        CHECK(settings.scene.objects.empty()); // example documents the block but ships it commented out
        CHECK(settings.gui.show);
        // The traced-reflection whitelist ships OFF (rt_reflections = false), but its defaults are
        // documented: cloth family on, a low strength, and no extra names.
        CHECK(!settings.render.rt_reflections);
        CHECK(settings.render.rt_reflection_cloth);
        CHECK(settings.render.rt_reflection_strength > 0.349f && settings.render.rt_reflection_strength < 0.351f);
        CHECK(settings.render.rt_reflection_materials.empty());
    }

    void test_rt_reflection_whitelist_parses_and_clamps() {
        std::ofstream("rt-reflection-whitelist.toml") << "[render]\nrt_reflection_cloth=false\nrt_reflection_strength=0.1\nrt_"
                                                         "reflection_materials=[\"Leather\", \"m_actor_laevat\"]\n";
        auto s = deren::app_config::load_settings("rt-reflection-whitelist.toml");
        CHECK(!s.render.rt_reflection_cloth);
        CHECK(s.render.rt_reflection_strength > 0.099f && s.render.rt_reflection_strength < 0.101f);
        CHECK(s.render.rt_reflection_materials == "Leather,m_actor_laevat");
        std::filesystem::remove("rt-reflection-whitelist.toml");

        // A hand-written config can put any number in the key. The strength multiplies a radiance add,
        // so it is clamped rather than trusted; a non-finite value keeps the compiled default because
        // clamp cannot reject a NaN and the push lane quantizes it to an integer.
        for (auto const [value, expected] : {std::pair{"2.0", 1.0f}, std::pair{"-1.0", 0.0f}, std::pair{"nan", 0.35f}}) {
            std::ofstream("rt-reflection-strength.toml") << "[render]\nrt_reflection_strength=" << value << '\n';
            auto const strength = deren::app_config::load_settings("rt-reflection-strength.toml").render.rt_reflection_strength;
            CHECK(std::isfinite(strength));
            CHECK(strength == expected);
            std::filesystem::remove("rt-reflection-strength.toml");
        }
    }

    void test_rt_reflection_samples_parses_rounds_and_clamps() {
        // The key is an integer count but TOML authors write it as 2.0 as often as 2. Accept both, round to
        // the nearest ray, and clamp to the shader's 1..4 loop bound. The clamp is applied in DOUBLE space,
        // before the rounding, so an enormous float cannot overflow `std::lround`'s integer conversion; a
        // non-finite float keeps the default either way.
        for (auto const [value, expected] : {
                 std::pair<std::string_view, std::uint32_t>{"2", 2u},
                 {"2.0", 2u},
                 {"2.6", 3u},
                 {"9", 4u},
                 {"0", 1u},
                 {"1e300", 4u},
                 {"-1e300", 1u},
                 {"1e-300", 1u},
                 {"nan", 1u},
                 {"inf", 1u},
                 {"-inf", 1u},
             }) {
            std::ofstream("rt-reflection-samples.toml") << "[render]\nrt_reflection_samples=" << value << '\n';
            auto const samples = deren::app_config::load_settings("rt-reflection-samples.toml").render.rt_reflection_samples;
            CHECK(samples == expected);
            std::filesystem::remove("rt-reflection-samples.toml");
        }
    }

    void test_software_raster_threshold_rejects_nonpositive_and_nonfinite() {
        for (std::string_view const file :
             {"config_software_raster_negative.toml", "config_software_raster_zero.toml", "config_software_raster_nan.toml"}) {
            auto const path = std::filesystem::path{VR_TEST_SOURCE_DIR} / "source" / "tests" / "fixtures" / file;
            auto const settings = deren::app_config::load_settings(path.string());
            CHECK(settings.render.software_raster_threshold_px == 1.f);
        }
    }

    // The IBL resolutions are compile-time constants (environment_loader.cppm), so this fixture's
    // env_size/irr_size lines are inert; what is still clamped here is the lighting calibration.
    void test_lighting_values_are_clamped() {
        deren::app_config::app_settings const settings =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_bad_lighting.toml");
        // The area light's numbers: a negative size/power means "no such emitter" rather than a negative
        // one, `nan` on the multiplier would ride the light UBO into every pixel (clamp cannot catch a NaN),
        // and a negative softness would ask the shading for a negative penumbra radius.
        CHECK(settings.lighting.area_light_size == 0.0f);
        CHECK(settings.lighting.area_light_power == 0.0f);
        CHECK(settings.lighting.area_light_intensity > 0.99f && settings.lighting.area_light_intensity < 1.01f);
        CHECK(settings.lighting.area_light_softness == 0.0f);
    }

    // scripts/config/make_config.py WRITES config.toml, so every value it can emit has to be a value
    // app_config can read back - including the ones whose bounds the loader clamps. This fixture is
    // that generator's full default output (one entry per key it writes); it exists because the two
    // drifted apart once already: the generator silently omitted eleven [render] keys the parser
    // understood, and one of its clamp ranges overlapped a value the loader rejects.
    // A key added to the generator without a parser (or a clamp added without the generator) shows
    // up here as a wrong value rather than as a user's surprise.
    void test_generated_config_parses() {
        deren::app_config::app_settings const settings =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_generated_defaults.toml");
        CHECK(!settings.config_file.empty()); // parsed, not rejected
        CHECK(settings.model == "asset/DamagedHelmet/DamagedHelmet.gltf");
        CHECK(settings.grid_side == 0);
        // [render] presentation
        CHECK(settings.render.window_width == 1080);
        CHECK(settings.render.window_height == 960);
        CHECK(settings.render.window_title == "deren");
        CHECK(!settings.render.vsync);       // generator default: Mailbox (uncapped)
        CHECK(settings.render.max_fps == 0); // generator default: 0 = uncapped, and the compiled default too
        CHECK(!settings.render.unlit);
        // [render] shadow mapping
        CHECK(settings.render.shadow_cascades == 3);
        CHECK(settings.render.shadow_map_size == 2048);
        CHECK(settings.render.shadow_cascade_blend > 0.09f && settings.render.shadow_cascade_blend < 0.11f);
        CHECK(settings.render.toon_shadow_softness == 0.0f); // generator default = the shipped lookup
        // [render] shading + post-processing: the eleven keys the generator used to omit. TWO OF THESE
        // ARE BOOLEANS WHOSE GENERATOR DEFAULT IS false, which is the compiled default as well - so
        // `CHECK(!taa)` proves the key is ACCEPTED, not that the parser read it (a parser that ignored
        // `taa` altogether would read false too). `config_full.toml` is the fixture that proves the
        // read-back, with every one of these keys at a non-default value.
        CHECK(!settings.render.taa);
        CHECK(settings.render.subtilis == false);
        CHECK(settings.render.visibility_buffer == false); // generator default: the switch OFF, like the compiled default
        CHECK(settings.render.taa_blend_static > 0.89f && settings.render.taa_blend_static < 0.91f);
        CHECK(settings.render.taa_blend_min > 0.49f && settings.render.taa_blend_min < 0.51f);
        CHECK(!settings.render.fxaa);
        CHECK(settings.render.render_scale > 0.99f && settings.render.render_scale < 1.01f); // generator default: unscaled
        CHECK(settings.render.upscale == "easu"); // generator default: FSR 1's upsampler
        CHECK(!settings.render.gbuffer_debug);
        CHECK(settings.render.gbuffer_channel == 1);
        CHECK(settings.render.gpu_timings);
        // [render] lights + SSAO
        CHECK(settings.render.clustered_lights);
        CHECK(settings.render.ssao);
        CHECK(settings.render.ssao_radius > 0.49f && settings.render.ssao_radius < 0.51f);
        CHECK(settings.render.ssao_intensity > 0.99f && settings.render.ssao_intensity < 1.01f);
        CHECK(settings.render.ssao_samples == 8);
        // [render] ray tracing: written by the generator like every other switch, so it round-trips
        CHECK(!settings.render.rt_shadows);
        CHECK(!settings.render.rt_mask_bake); // default: the mask bake is off (see the generated-defaults fixture)
        CHECK(!settings.render.rt_skin_bake); // default: the per-frame skin refit is off (same fixture)
        CHECK(!settings.render.furnace);      // default: a normal frame, not the verification mode
        // [render] validation
        CHECK(settings.render.validation_layers);
        // [gui]
        CHECK(settings.gui.show);
        CHECK(settings.gui.panel_width > 379.0f && settings.gui.panel_width < 381.0f);
        CHECK(settings.gui.panel_height > 139.0f && settings.gui.panel_height < 141.0f);
        // [lighting]: the loader's clamps must leave every generator default untouched. There is no
        // `environment_intensity` check here any more: the key left the schema (see lighting_settings).
        // [lighting] area_light_*: OFF by default, and the generator writes all eight keys out, so this is
        // also the check that the two files (generator + fixture) have not drifted apart.
        CHECK(settings.lighting.area_light_size == 0.0f);
        CHECK(settings.lighting.area_light_power == 0.0f);
        CHECK(settings.lighting.area_light_position[0] == 0.0f && settings.lighting.area_light_position[1] == 0.0f &&
              settings.lighting.area_light_position[2] == 0.0f);
        CHECK(settings.lighting.area_light_target[0] == 0.0f && settings.lighting.area_light_target[1] == 0.0f &&
              settings.lighting.area_light_target[2] == 0.0f);
        CHECK(settings.lighting.area_light_intensity > 0.99f && settings.lighting.area_light_intensity < 1.01f);
        CHECK(settings.lighting.area_light_irradiance);
        CHECK(settings.lighting.area_light_shadow);
        CHECK(settings.lighting.area_light_softness == 0.0f);
    }

    void test_model_ask_sentinel_is_recognized_and_never_a_path() {
        // `model = "ask"` is the config's way of asking for the startup file dialog, and the ONLY thing that
        // may read it that way is deren::app_config::wants_model_dialog - every other caller has to see the string
        // as the path it looks like. The near misses below are why that comparison is exact and
        // case-sensitive: a build that opened a file named "ask" instead of asking is the bug this guards.
        deren::app_config::app_settings const asking =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_ask_model.toml");
        CHECK(asking.model == "ask"); // the parser keeps the sentinel verbatim
        CHECK(deren::app_config::wants_model_dialog(asking));

        deren::app_config::app_settings const named =
            deren::app_config::load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_full.toml");
        CHECK(!deren::app_config::wants_model_dialog(named)); // a real path is a real path

        deren::app_config::app_settings near = {};
        near.model = "ASK"; // a model may legitimately be called this
        CHECK(!deren::app_config::wants_model_dialog(near));
        near.model = "ask.glb";
        CHECK(!deren::app_config::wants_model_dialog(near));
        near.model = " ask";
        CHECK(!deren::app_config::wants_model_dialog(near));
        near.model = {}; // empty means "locate the default", not "ask"
        CHECK(!deren::app_config::wants_model_dialog(near));
    }

    // `[render] toon_shadow_softness` is a five-step ladder (0..4) sanitized in `analyse_config` on the way
    // into `deren::engine::toon_rig`'s ninth lane. THE separate CASE WORTH A TEST IS `nan`, because `std::clamp`
    // CANNOT CATCH IT: clamp's comparison form returns its first argument unchanged when both comparisons are
    // false, and for NaN both ARE false - so `clamp(round(nan), 0, 4)` is still NaN. That NaN then rides the
    // lane into the shader's `int(clamp(floor(level + 0.5), 0.0, 4.0))`, and `int(NaN)` is UNDEFINED in
    // SPIR-V: it may land on any level, including one whose dynamic PCF loop is long enough to hang the GPU.
    // TOML can spell `nan`, so a real config file is the honest way to reach the case. The infinities are
    // deliberately NOT folded into it: `round(+inf)` stays `+inf` and clamps to the top of the ladder like a
    // very large finite number would.
    void test_toon_shadow_softness_ladder_is_sanitized() {
        auto const load_one = [](deren::utility::vessel::string const& body) {
            std::filesystem::path const path{"test_app_config_toon_shadow_softness.toml"};
            {
                std::ofstream file(path, std::ios::binary | std::ios::trunc);
                file << body;
            }
            deren::app_config::app_settings const settings = deren::app_config::load_settings(path.string());
            std::filesystem::remove(path);
            return settings.render.toon_shadow_softness;
        };

        CHECK(load_one("[render]\ntoon_shadow_softness = nan\n") == 0.0f);  // NaN -> the shipped lookup, not a level
        CHECK(load_one("[render]\ntoon_shadow_softness = inf\n") == 4.0f);  // +inf clamps to the top of the ladder
        CHECK(load_one("[render]\ntoon_shadow_softness = -inf\n") == 0.0f); // -inf clamps to the bottom
        CHECK(load_one("[render]\ntoon_shadow_softness = -1\n") == 0.0f);   // integers are accepted too
        CHECK(load_one("[render]\ntoon_shadow_softness = 5\n") == 4.0f);
        CHECK(load_one("[render]\ntoon_shadow_softness = 2.4\n") == 2.0f); // rounded to the nearest level
        CHECK(load_one("[render]\ntoon_shadow_softness = 3\n") == 3.0f);
        CHECK(load_one("[render]\nshadow = true\n") == 0.0f); // absent key: the compiled default
    }

    // The area light's maths lives in ONE pure function (`deren::app_config::derive_area_light`), so the reference
    // package's numbers can be pinned without a device: 4000 W over a 30 m side IS the author's soft key,
    // and this derivation is what turns it into the frame's radiance, direction and penumbra. Three cases
    // carry the contract - the reference numbers, size 0 (the byte-identical path: `enabled == false` and
    // every field zero), and the degenerate geometry that would otherwise normalise a zero vector and put a
    // NaN direction through the sun, the cascades and every pixel.
    void test_area_light_derivation_matches_the_reference_package() {
        // The AUTHOR'S ORIGIN - where the manifest measures from, i.e. the ground under the character. At the
        // origin the manifest's numbers are the world numbers, which is why this case reads `scene_origin = 0`.
        deren::utility::vessel::array<float, 3> const scene_origin = {0.0f, 0.0f, 0.0f};
        deren::app_config::lighting_settings lighting = {};
        lighting.area_light_size = 30.0f;
        lighting.area_light_power = 4000.0f;
        // the manifest's Blender position [-3, -4, 15] turned Y-up: 15.8 m away, ~72 degrees of elevation
        lighting.area_light_position = {-3.0f, 15.0f, 4.0f};
        lighting.area_light_target = {0.0f, 0.0f, 0.0f};

        deren::app_config::area_light_derived const derived = deren::app_config::derive_area_light(lighting, scene_origin);
        CHECK(derived.enabled);
        CHECK(derived.half > 14.99f && derived.half < 15.01f);
        CHECK(derived.world_centre[0] > -3.01f && derived.world_centre[0] < -2.99f);
        CHECK(derived.world_centre[1] > 14.99f && derived.world_centre[1] < 15.01f);
        CHECK(derived.world_centre[2] > 3.99f && derived.world_centre[2] < 4.01f);
        // radiance = intensity * power / (pi * size^2) = 4000 / (pi * 900) = 1.41471: the soft key's value
        CHECK(derived.radiance > 1.41471f - 1.0e-4f && derived.radiance < 1.41471f + 1.0e-4f);
        // the sun points FROM the scene AT the emitter ([-3, 15, 4], |v| = 15.8114): up, to the left, forward
        CHECK(derived.to_light_dir[0] < 0.0f);
        CHECK(derived.to_light_dir[1] > 0.9f);
        CHECK(derived.to_light_dir[2] > 0.0f);
        float const to_light_length = derived.to_light_dir[0] * derived.to_light_dir[0] +
                                      derived.to_light_dir[1] * derived.to_light_dir[1] +
                                      derived.to_light_dir[2] * derived.to_light_dir[2];
        CHECK(to_light_length > 0.999f && to_light_length < 1.001f); // normalised, not just scaled
        // axis = centre -> target = [3, -15, -4]: the emitting side faces DOWN into the scene
        CHECK(derived.axis[1] < 0.0f);
        // the automatic penumbra: 0.05 * 30 / 15.8114 = 0.09487 m
        CHECK(derived.penumbra > 0.0948f && derived.penumbra < 0.0950f);

        // THE MEASURED AUTHOR ORIGIN OF THIS SCENE: the character's feet land at y = -2.198 (that is
        // `main.cpp`'s `scene_floor_y`), so the same manifest numbers must land at [-3, 12.802, 4] - 15.8114 m
        // from the origin, which is why the radius and the direction the sun gets are both unchanged by the
        // shift. Anchoring on the bounding-box centre instead put the emitter at [-1.422, 15.546, 3.798] and
        // tilted the visible light by ~6 degrees of elevation and ~16 of azimuth; this case is what stops that
        // from coming back.
        deren::utility::vessel::array<float, 3> const feet_origin = {0.0f, -2.198f, 0.0f};
        deren::app_config::area_light_derived const at_feet = deren::app_config::derive_area_light(lighting, feet_origin);
        CHECK(at_feet.enabled);
        CHECK(at_feet.world_centre[0] > -3.01f && at_feet.world_centre[0] < -2.99f);
        CHECK(at_feet.world_centre[1] > 12.80f && at_feet.world_centre[1] < 12.81f);
        CHECK(at_feet.world_centre[2] > 3.99f && at_feet.world_centre[2] < 4.01f);
        CHECK(at_feet.to_light_dir[1] > 0.9f); // `to_light_dir` is `position` normalised, origin or no origin
        CHECK(at_feet.penumbra > 0.0948f && at_feet.penumbra < 0.0950f);

        // size 0 (the default) is OFF, and OFF means ZERO - the caller writes both lanes as
        // glm::vec4(0) and multiplies the sun by 1.0, so the frame is the one from before the keys existed.
        deren::app_config::lighting_settings const off = {};
        deren::app_config::area_light_derived const disabled = deren::app_config::derive_area_light(off, scene_origin);
        CHECK(!disabled.enabled);
        CHECK(disabled.half == 0.0f && disabled.radiance == 0.0f && disabled.penumbra == 0.0f);
        CHECK(disabled.world_centre[0] == 0.0f && disabled.world_centre[1] == 0.0f && disabled.world_centre[2] == 0.0f);
        CHECK(disabled.axis[0] == 0.0f && disabled.to_light_dir[1] == 0.0f && disabled.to_light_dir[2] == 0.0f);

        // an explicit softness replaces the automatic value, and `shadow = false` removes the penumbra
        // entirely - a hard edge is what that switch asks for, not a smaller soft one.
        lighting.area_light_softness = 0.4f;
        CHECK(deren::app_config::derive_area_light(lighting, scene_origin).penumbra == 0.4f);
        lighting.area_light_shadow = false;
        CHECK(deren::app_config::derive_area_light(lighting, scene_origin).penumbra == 0.0f);

        // An emitter AT the author's origin has no direction to give the sun, and one aimed at itself has no
        // emitting side: both are OFF rather than normalise(0) = NaN.
        deren::app_config::lighting_settings degenerate = {};
        degenerate.area_light_size = 30.0f;
        degenerate.area_light_power = 4000.0f;
        deren::app_config::area_light_derived const no_direction =
            deren::app_config::derive_area_light(degenerate, scene_origin);
        CHECK(!no_direction.enabled);
        CHECK(no_direction.to_light_dir[0] == 0.0f && no_direction.axis[0] == 0.0f);

        // ... and position/target really are RELATIVE to that origin: with the origin at [10, 0, -2] the same key
        // gives a world centre 10 m to the right, which is what lets the manifest's numbers be copied over.
        deren::utility::vessel::array<float, 3> const moved_origin = {10.0f, 0.0f, -2.0f};
        deren::app_config::lighting_settings relative = {};
        relative.area_light_size = 4.0f;
        relative.area_light_power = 100.0f;
        relative.area_light_position = {1.0f, 2.0f, 3.0f};
        deren::app_config::area_light_derived const shifted = deren::app_config::derive_area_light(relative, moved_origin);
        CHECK(shifted.enabled);
        CHECK(shifted.world_centre[0] > 10.99f && shifted.world_centre[0] < 11.01f);
        CHECK(shifted.world_centre[1] > 1.99f && shifted.world_centre[1] < 2.01f);
        CHECK(shifted.world_centre[2] > 0.99f && shifted.world_centre[2] < 1.01f);
        // surface -> emitter is [+1, +2, +3] there: still normalised, still pointing at the emitter
        CHECK(shifted.to_light_dir[0] > 0.0f && shifted.to_light_dir[1] > 0.0f && shifted.to_light_dir[2] > 0.0f);
        CHECK(shifted.penumbra > 0.0534f && shifted.penumbra < 0.0535f); // 0.05 * 4 / |[1, 2, 3]|

        // F2 (v1.1): the automatic penumbra's distance is measured to the TARGET, not to the author's origin.
        // This emitter sits 15 m from the origin but 30 m from what it is aimed at, so the two readings differ
        // by 2x - the case pins the one that shipped: 0.05 * 30 / 30 = 0.05, NOT 0.05 * 30 / 15 = 0.1.
        deren::app_config::lighting_settings aimed = {};
        aimed.area_light_size = 30.0f;
        aimed.area_light_power = 4000.0f;
        aimed.area_light_position = {0.0f, 0.0f, 15.0f};
        aimed.area_light_target = {0.0f, 0.0f, -15.0f};
        deren::app_config::area_light_derived const aimed_away = deren::app_config::derive_area_light(aimed, feet_origin);
        CHECK(aimed_away.enabled);
        CHECK(aimed_away.world_centre[2] > 14.99f && aimed_away.world_centre[2] < 15.01f);
        CHECK(aimed_away.penumbra > 0.0499f && aimed_away.penumbra < 0.0501f); // 0.05 * 30 / |[0, 0, -30]|
        // ... and NOT the 0.1 an origin-anchored distance would give:
        CHECK(aimed_away.penumbra < 0.0999f);
    }

    void test_resolve_from_argv_merges_config_and_positional() {
        char const* argv[] = {"vk_test", "Models/tri.gltf", "3"};
        deren::app_config::app_settings const settings =
            deren::app_config::resolve_from_argv(3, argv, VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_full.toml");
        CHECK(settings.model == "Models/tri.gltf");
        CHECK(settings.grid_side == 3);
    }

    /// THE ASSET OPTIONS ARE OPTIONS, NOT POSITIONALS: `--asset-library` and `--asset` must be
    /// consumed wherever they appear, so an existing `model` / `grid side` invocation keeps its
    /// meaning. Their spellings with `=` are accepted for the same reason `--config=` is.
    void test_resolve_from_argv_asset_options() {
        char const* argv[] = {"vk_test", "--asset-library", "catalogue", "--asset=character", "Models/tri.gltf", "3"};
        deren::app_config::app_settings const settings =
            deren::app_config::resolve_from_argv(6, argv, VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_full.toml");
        CHECK(settings.paths.asset_library == "catalogue");
        CHECK(settings.asset == "character");
        CHECK(settings.model == "Models/tri.gltf");
        CHECK(settings.grid_side == 3);

        // --asset outranks the FILE's model, while a positional model outranks --asset (checked above).
        char const* asset_only[] = {"vk_test", "--asset", "character"};
        deren::app_config::app_settings const asset_settings =
            deren::app_config::resolve_from_argv(3, asset_only, VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_full.toml");
        CHECK(asset_settings.asset == "character");
        CHECK(asset_settings.model.empty());

        std::ofstream("asset-config.toml") << "asset = \"file-id\"\n[paths]\nasset_library = \"file-library\"\n";
        deren::app_config::app_settings const from_file = deren::app_config::load_settings("asset-config.toml");
        CHECK(from_file.asset == "file-id");
        CHECK(from_file.paths.asset_library == "file-library");
        std::filesystem::remove("asset-config.toml");
    }

    /// THE FOUR RETIRED [render] KEYS ARE STILL LEGAL: `camera_fit`, `animation_time`, `game_toon_copies`
    /// and `background_glb` are accepted by the schema and read by nothing, so an old file loads without an
    /// unknown-key warning - the same rule `[lighting] environment_hdr` follows.
    void test_retired_render_keys_stay_legal() {
        std::ofstream("retired-render-keys.toml") << "[render]\n"
                                                     "camera_fit = \"interior\"\n"
                                                     "animation_time = 0.5\n"
                                                     "game_toon_copies = 3\n"
                                                     "background_glb = \"bg/x.glb\"\n";
        auto const valid = deren::app_config::validate_settings_file("retired-render-keys.toml");
        CHECK(valid); // an accepted-but-unread key must not fail validation
        auto const settings = deren::app_config::load_settings("retired-render-keys.toml");
        CHECK(settings.render.window_width == 1080); // the rest of the file still loads with its defaults
        std::filesystem::remove("retired-render-keys.toml");
    }

    /// THE EXTENSION IS WHAT PICKS THE LOADER, and the cases below are the ones a viewer would otherwise get
    /// wrong: a Gaussian `.ply` must not reach the glTF importer, an extension spelled in capitals is still that
    /// extension, and a path whose extension this build cannot read must be reported rather than defaulted - a
    /// silent default is how "the wrong loader refused it" turns into a bug report about the file.
    void test_model_format_follows_the_extension() {
        using deren::app_config::model_format;
        using deren::app_config::model_format_of;
        CHECK(model_format_of("Models/tri.gltf") == model_format::gltf);
        CHECK(model_format_of("D:/a/b.glb") == model_format::gltf);
        CHECK(model_format_of("flowers_1.ply") == model_format::gaussian_ply);
        CHECK(model_format_of("/assets/Bouquet.PLY") == model_format::gaussian_ply);
        // No extension, an unknown one, and names that merely contain the letters: no default.
        CHECK(model_format_of("Models/tri") == model_format::unsupported);
        CHECK(model_format_of("Models/tri.ply.bak") == model_format::unsupported);
        CHECK(model_format_of("assets.gltf/tri") == model_format::unsupported);
        CHECK(model_format_of("") == model_format::unsupported);
        // Nothing is opened, so a path that does not exist still classifies - the caller checks existence.
        CHECK(model_format_of("/nonexistent/flowers.ply") == model_format::gaussian_ply);
    }
    /// `[[scene.objects]]` is an ORDERED list of placements for the one loaded model. The parse must keep
    /// the order, the four fields and their exact numbers, because main() imports one hierarchy per entry
    /// and derives the camera fit from all of them.
    void test_scene_objects_parse_and_sanitise() {
        using deren::app_config::load_settings;
        using deren::app_config::max_scene_objects;
        auto const parsed = load_settings(VR_TEST_SOURCE_DIR "/source/tests/fixtures/config_scene_objects.toml");
        CHECK(parsed.scene.objects.size() == 4);
        CHECK(parsed.scene.objects[0].name == "left");
        CHECK(parsed.scene.objects[0].model == "gltf_model/DamagedHelmet.gltf");
        CHECK(parsed.scene.objects[0].asset.empty());
        CHECK(parsed.scene.objects[0].position[0] == -1.5f);
        CHECK(parsed.scene.objects[0].position[2] == 0.25f);
        CHECK(parsed.scene.objects[0].rotation[0] == 15.0f);
        CHECK(parsed.scene.objects[0].rotation[2] == -10.0f);
        CHECK(parsed.scene.objects[0].scale[0] == 0.75f);
        CHECK(parsed.scene.objects[0].visible);
        CHECK(!parsed.scene.objects[0].cast_shadow);
        CHECK(!parsed.scene.objects[0].ray_tracing_shadow);
        CHECK(parsed.scene.objects[0].ray_tracing_reflection);
        CHECK(parsed.scene.objects[0].pipeline == 1);
        CHECK(parsed.scene.objects[0].material_override);
        CHECK(parsed.scene.objects[0].environment == "studio.hdr");
        CHECK(parsed.scene.objects[0].environment_index == 0);
        CHECK(parsed.scene.objects[0].environment_slot == 0u);
        CHECK(parsed.scene.objects[1].environment.empty());
        CHECK(parsed.scene.objects[0].tint[1] == 0.5f);
        CHECK(parsed.scene.objects[0].metallic_scale == 0.0f);
        CHECK(parsed.scene.objects[0].roughness_scale == 2.0f);
        CHECK(parsed.scene.objects[0].emissive_scale == 0.5f);
        CHECK(parsed.scene.objects[0].animation == 2);
        CHECK(parsed.scene.objects[0].animation_speed == 0.5f);
        CHECK(!parsed.scene.objects[0].animation_playing);
        CHECK(parsed.scene.objects[1].name == "right");
        CHECK(parsed.scene.objects[1].model.empty());
        CHECK(parsed.scene.objects[1].asset == "helmet");
        CHECK(parsed.scene.objects[1].rotation[1] == 180.0f);
        CHECK(parsed.scene.objects[1].scale[2] == 1.25f);
        CHECK(!parsed.scene.objects[1].visible);
        CHECK(parsed.scene.objects[1].cast_shadow);
        CHECK(parsed.scene.objects[1].ray_tracing_shadow);
        CHECK(parsed.scene.objects[1].ray_tracing_reflection);
        CHECK(parsed.scene.objects[1].pipeline == 2);
        CHECK(parsed.scene.objects[2].name == "toon");
        CHECK(parsed.scene.objects[2].pipeline == 3);
        CHECK(parsed.scene.objects[2].model == "chars/laevatain_preview.glb");
        CHECK(parsed.scene.objects[3].name == "cloud");
        CHECK(parsed.scene.objects[3].pipeline == deren::app_config::scene_object_pipeline_gaussian);
        CHECK(parsed.scene.objects[3].model == "asset/laevatain/bouquet.ply");
        CHECK(!parsed.scene.objects[1].material_override);
        CHECK(parsed.scene.objects[1].animation == 0);
        CHECK(parsed.scene.objects[1].animation_speed == 1.0f);
        CHECK(parsed.scene.objects[1].animation_playing);

        // The three sanitisation outcomes are distinct on purpose: non-finite placement/rotation becomes
        // 0, a non-finite scale becomes 1, and a finite scale is clamped to a positive range (0/negative
        // would collapse or mirror the object). A wrong-arity vector keeps its default instead of
        // mixing config components with defaults.
        std::ofstream("scene-objects-invalid.toml") << "[[scene.objects]]\n"
                                                       "name = \"bad\"\n"
                                                       "position = [nan, 0.0, 0.0]\n"
                                                       "rotation = [inf, 0.0, 0.0]\n"
                                                       "scale = [0.0, -1.0, nan]\n"
                                                       "tint = [nan, 9.0, -1.0]\n"
                                                       "metallic_scale = nan\n"
                                                       "roughness_scale = -4.0\n"
                                                       "emissive_scale = 99.0\n"
                                                       "animation = -3\n"
                                                       "animation_speed = nan\n"
                                                       "animation_playing = \"yes\"\n"
                                                       "pipeline = \"bogus\"\n"
                                                       "visible = \"yes\"\n"
                                                       "ray_tracing_shadow = \"yes\"\n"
                                                       "ray_tracing_reflection = 3\n"
                                                       "[[scene.objects]]\n"
                                                       "position = [1.0, 2.0]\n"
                                                       "[[scene.objects]]\n"
                                                       "name = 7\n";
        auto const sanitised = load_settings("scene-objects-invalid.toml");
        CHECK(sanitised.scene.objects.size() == 3);
        CHECK(sanitised.scene.objects[0].model.empty());
        CHECK(sanitised.scene.objects[0].asset.empty());
        CHECK(sanitised.scene.objects[0].position[0] == 0.0f);
        CHECK(sanitised.scene.objects[0].rotation[0] == 0.0f);
        CHECK(sanitised.scene.objects[0].scale[0] == 0.01f);
        CHECK(sanitised.scene.objects[0].scale[1] == 0.01f);
        CHECK(sanitised.scene.objects[0].scale[2] == 1.0f);
        CHECK(sanitised.scene.objects[0].tint[0] == 1.0f);
        CHECK(sanitised.scene.objects[0].tint[1] == 4.0f);
        CHECK(sanitised.scene.objects[0].tint[2] == 0.0f);
        CHECK(sanitised.scene.objects[0].metallic_scale == 1.0f);
        CHECK(sanitised.scene.objects[0].roughness_scale == 0.0f);
        CHECK(sanitised.scene.objects[0].emissive_scale == 10.0f);
        CHECK(sanitised.scene.objects[0].animation == 0);
        CHECK(sanitised.scene.objects[0].animation_speed == 1.0f);
        CHECK(sanitised.scene.objects[0].animation_playing);
        CHECK(sanitised.scene.objects[0].pipeline == 0);
        CHECK(sanitised.scene.objects[0].visible);
        CHECK(sanitised.scene.objects[0].ray_tracing_shadow);
        CHECK(sanitised.scene.objects[0].ray_tracing_reflection);
        CHECK(sanitised.scene.objects[1].position[0] == 0.0f && sanitised.scene.objects[1].position[1] == 0.0f);
        CHECK(sanitised.scene.objects[2].name.empty());
        std::filesystem::remove("scene-objects-invalid.toml");

        // The list is capped because every entry imports a complete node hierarchy into memory.
        {
            std::ofstream out("scene-objects-capped.toml");
            for (std::size_t i = 0; i < max_scene_objects + 4; ++i) {
                out << "[[scene.objects]]\nname = \"o" << i << "\"\n";
            }
        }
        auto const capped = load_settings("scene-objects-capped.toml");
        CHECK(capped.scene.objects.size() == max_scene_objects);
        CHECK(capped.scene.objects.back().name == "o15");
        std::filesystem::remove("scene-objects-capped.toml");
    }

    // THE [toon] RIG IS ASSIGNED THROUGH A FINITE CHECK: `day_strength = nan` used to survive
    // `std::clamp` (both comparisons are false for NaN) and ride the rig's lanes into the shader, and every
    // other rig number was assigned unchecked, so an `inf` landed in the settings as well. A non-finite key
    // now keeps the compiled default; the blend weight is clamped in double space, before the narrowing; and
    // the expression index is held to its documented 0..3.
    void test_toon_rig_rejects_nonfinite_and_clamps() {
        auto const profile =
            write_profile("toon-rig.toml", "toon", ".rig.toml",
                          "day_strength = nan\nhead_light_day0 = inf\nenv_strength = -inf\nemotion_type = nan\n");
        auto const nonfinite = deren::app_config::load_settings("toon-rig.toml").toon;
        CHECK(nonfinite.day_strength == 1.0f);
        CHECK(nonfinite.head_light_day0 == 0.7f);
        CHECK(nonfinite.env_strength == 1.0f);
        CHECK(nonfinite.emotion_type == 0.0f);

        // The clamp happens before the float conversion, so a finite number larger than a float can hold
        // reads as 1 rather than as the +inf a later clamp would have had to rescue.
        std::ofstream(profile) << "day_strength = 1e300\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.day_strength == 1.0f);
        std::ofstream(profile) << "day_strength = -3.0\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.day_strength == 0.0f);
        std::ofstream(profile) << "day_strength = 0.25\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.day_strength == 0.25f);

        // 0 = no expression, 1..3 = the atlas' other cells. Anything outside that range is clamped, because
        // the shader's frac/floor mapping would otherwise sample outside the atlas.
        std::ofstream(profile) << "emotion_type = 7.0\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.emotion_type == 3.0f);
        std::ofstream(profile) << "emotion_type = -2.0\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.emotion_type == 0.0f);
        std::ofstream(profile) << "emotion_type = 2.0\n";
        CHECK(deren::app_config::load_settings("toon-rig.toml").toon.emotion_type == 2.0f);
        std::filesystem::remove("toon-rig.toml");
        std::filesystem::remove(profile);
    }

    // THREE NUMBERS OR NOTHING: a vector or colour is applied only when all three components parse and are
    // finite. Committing component by component used to leave this config's first number next to the
    // default's second - a direction or colour no file asked for, and nothing in the logs to say so.
    void test_vectors_and_colours_are_three_numbers_or_nothing() {
        auto const partial_profile = write_profile("vec3-partial.toml", "toon", ".rig.toml",
                                                   "head_light_colour = [0.1, \"bad\", 0.3]\nsun_dark_colour = [0.1, 0.2]\n");
        std::ofstream("vec3-partial.toml", std::ios::app) << "[lighting]\nsun_direction = [1.0, nan, 0.0]\n";
        auto const partial = deren::app_config::load_settings("vec3-partial.toml");
        CHECK(partial.toon.head_light_colour[0] == 0.60f); // the whole colour stays the default
        CHECK(partial.toon.head_light_colour[1] == 0.65f);
        CHECK(partial.toon.head_light_colour[2] == 0.80f);
        CHECK(partial.toon.sun_dark_colour[0] == 0.60f);
        CHECK(partial.toon.sun_dark_colour[1] == 0.65f);
        CHECK(partial.toon.sun_dark_colour[2] == 0.80f);
        CHECK(partial.lighting.sun_direction[0] == 0.3f); // not the 1.0 the file wrote
        CHECK(partial.lighting.sun_direction[1] == 1.0f);
        CHECK(partial.lighting.sun_direction[2] == 0.5f);
        std::filesystem::remove("vec3-partial.toml");
        std::filesystem::remove(partial_profile);

        // All three, and they are taken verbatim.
        auto const full_profile = write_profile("vec3-full.toml", "toon", ".rig.toml",
                                                "head_light_colour = [0.1, 0.2, 0.3]\nsun_dark_colour = [0.4, 0.5, 0.6]\n");
        std::ofstream("vec3-full.toml", std::ios::app) << "[lighting]\nsun_direction = [-1.0, 0.5, 0.25]\n";
        auto const full = deren::app_config::load_settings("vec3-full.toml");
        CHECK(full.toon.head_light_colour[0] == 0.1f && full.toon.head_light_colour[2] == 0.3f);
        CHECK(full.toon.sun_dark_colour[1] == 0.5f);
        CHECK(full.lighting.sun_direction[0] == -1.0f && full.lighting.sun_direction[1] == 0.5f &&
              full.lighting.sun_direction[2] == 0.25f);
        std::filesystem::remove("vec3-full.toml");
        std::filesystem::remove(full_profile);
    }

    // EVERY SCALAR READER HAS TO SAY WHAT IT DOES WITH A NON-FINITE FLOAT. `nan`, `inf` and `-inf` all
    // parse as valid TOML floats, and `std::clamp` cannot reject one (every comparison against NaN is
    // false, so it hands the NaN straight back). The readers that still did a bare `static_cast<float>`
    // let them through into the settings: one NaN in a frame UBO, a shader constant or a pacing divisor
    // poisons everything that reads it. A non-finite key now keeps the compiled default, like a missing one.
    void test_nonfinite_scalars_keep_the_default() {
        std::ofstream("nonfinite-scalars.toml") << "[render]\n"
                                                   "max_fps = nan\n"
                                                   "render_scale = inf\n"
                                                   "ssao_radius = -inf\n"
                                                   "ssao_intensity = nan\n"
                                                   "taa_blend_static = nan\n"
                                                   "taa_blend_min = inf\n"
                                                   "shadow_bias_constant = nan\n"
                                                   "shadow_bias_slope = -inf\n"
                                                   "shadow_cascade_blend = nan\n"
                                                   "sun_intensity = nan\n"
                                                   "clear_color = [nan, 0.25, inf]\n"
                                                   "[debug]\n"
                                                   "demo_light_radius = inf\n";
        auto const nonfinite = deren::app_config::load_settings("nonfinite-scalars.toml");
        auto const defaults = deren::app_config::load_settings("nonfinite-scalars-missing.toml");
        CHECK(nonfinite.render.max_fps == defaults.render.max_fps);
        CHECK(nonfinite.render.render_scale == defaults.render.render_scale);
        CHECK(nonfinite.render.ssao_radius == defaults.render.ssao_radius);
        CHECK(nonfinite.render.ssao_intensity == defaults.render.ssao_intensity);
        CHECK(nonfinite.render.taa_blend_static == defaults.render.taa_blend_static);
        CHECK(nonfinite.render.taa_blend_min == defaults.render.taa_blend_min);
        CHECK(nonfinite.render.shadow_bias_constant == defaults.render.shadow_bias_constant);
        CHECK(nonfinite.render.shadow_bias_slope == defaults.render.shadow_bias_slope);
        CHECK(nonfinite.render.shadow_cascade_blend == defaults.render.shadow_cascade_blend);
        CHECK(nonfinite.render.sun_intensity == defaults.render.sun_intensity);
        // ONE NON-FINITE CHANNEL IS NOT A REASON TO DROP THE WHOLE COLOUR: `clear_color` fills channel by
        // channel, so the finite 0.25 lands and only the poisoned ones keep their default. `clear_color` is
        // RGB (three channels), which is what the example config documents.
        CHECK(nonfinite.render.clear_color[0] == defaults.render.clear_color[0]);
        CHECK(nonfinite.render.clear_color[1] == 0.25f);
        CHECK(nonfinite.render.clear_color[2] == defaults.render.clear_color[2]);
        CHECK(nonfinite.lighting.demo_light_radius == defaults.lighting.demo_light_radius);
        std::filesystem::remove("nonfinite-scalars.toml");

        // THE FINITE ONES STILL LAND, so the guard is a guard and not a reader that rejects everything.
        std::ofstream("finite-scalars.toml") << "[render]\n"
                                                "ssao_radius = 0.75\n"
                                                "shadow_bias_slope = 2.5\n"
                                                "taa_blend_min = 0.25\n"
                                                "clear_color = [0.1, 0.2, 0.3]\n"
                                                "[debug]\n"
                                                "demo_light_radius = 0.5\n";
        auto const finite = deren::app_config::load_settings("finite-scalars.toml");
        CHECK(finite.render.ssao_radius == 0.75f);
        CHECK(finite.render.shadow_bias_slope == 2.5f);
        CHECK(finite.render.taa_blend_min == 0.25f);
        CHECK(finite.render.clear_color[0] == 0.1f && finite.render.clear_color[2] == 0.3f);
        CHECK(finite.lighting.demo_light_radius == 0.5f);
        std::filesystem::remove("finite-scalars.toml");
    }

    // INTEGER OPTIONS ARE VALIDATED IN 64-BIT SPACE, BEFORE THE NARROWING: `static_cast<std::int32_t>` is a
    // modulo conversion, so 2^32 + 2 used to arrive at a 1..4 check looking like a valid 2, and 2^32 + 5000
    // used to become a plausible 5000-pixel window. Out-of-range values now saturate (and are then clamped
    // or rejected by the rule that holds the range) or keep the default - but they never wrap.
    void test_integer_options_do_not_wrap_when_narrowed() {
        std::ofstream("narrowing.toml") << "[debug]\ngrid_side = 4294967297\n"
                                           "[render]\nwindow_width = 4294972296\nwindow_height = 4294967996\n"
                                           "shadow_cascades = 4294967298\nssao_samples = 4294967298\n";
        auto const wrapped = deren::app_config::load_settings("narrowing.toml");
        CHECK(wrapped.grid_side == 90);             // saturated, then capped by analyse_config
        CHECK(wrapped.render.window_width == 1080); // the default, not the wrapped 5000
        CHECK(wrapped.render.window_height == 960); // the default, not the wrapped 700
        CHECK(wrapped.render.shadow_cascades == 3); // the documented fallback, not the wrapped 2
        CHECK(wrapped.render.ssao_samples == 8);    // the documented fallback, not the wrapped 2
        std::filesystem::remove("narrowing.toml");

        // A negative 64-bit value wraps to a plausible positive one for the same reason: -(2^32 - 1) is 1 if
        // the narrowing is allowed to truncate.
        std::ofstream("narrowing-negative.toml") << "[debug]\ngrid_side = -4294967295\n";
        CHECK(deren::app_config::load_settings("narrowing-negative.toml").grid_side == 0);
        std::filesystem::remove("narrowing-negative.toml");

        // In-range values still read back unchanged.
        std::ofstream("narrowing-valid.toml") << "[debug]\ngrid_side = 12\n"
                                                 "[render]\nwindow_width = 800\nwindow_height = 600\n"
                                                 "shadow_cascades = 4\nssao_samples = 16\n";
        auto const valid = deren::app_config::load_settings("narrowing-valid.toml");
        CHECK(valid.grid_side == 12);
        CHECK(valid.render.window_width == 800);
        CHECK(valid.render.window_height == 600);
        CHECK(valid.render.shadow_cascades == 4);
        CHECK(valid.render.ssao_samples == 16);
        std::filesystem::remove("narrowing-valid.toml");

        // 2^32 + 512 WRAPS TO A PLAUSIBLE 512, which the 256..8192 rule then accepts as if the file had said
        // 512. Saturation is what makes the value out of range, so the documented fallback applies instead.
        std::ofstream("narrowing-shadow-map.toml") << "[render]\nshadow_map_size = 4294967808\n"
                                                      "[debug]\ngbuffer_channel = 4294967297\n"
                                                      "demo_lights = 4294967297\n"
                                                      "[[scene.objects]]\nname = \"huge-index\"\nmodel = \"a.glb\"\n"
                                                      "animation = 4294967298\n";
        auto const saturated = deren::app_config::load_settings("narrowing-shadow-map.toml");
        CHECK(saturated.render.shadow_map_size == 2048); // the fallback, not the wrapped 512
        // Neither of these has a rule of its own in this file: the pass clamps gbuffer_channel, the demo-light
        // count clamps to max_demo_lights, and a scene object's clip index clamps to 0..255. Each clamp now
        // acts on a saturated number instead of on whatever the low 32 bits happened to be.
        CHECK(saturated.render.gbuffer_channel == std::numeric_limits<std::int32_t>::max());
        CHECK(saturated.lighting.demo_lights == static_cast<std::int32_t>(deren::app_config::max_demo_lights));
        CHECK(saturated.scene.objects.size() == 1);
        CHECK(saturated.scene.objects[0].animation == 255);
        std::filesystem::remove("narrowing-shadow-map.toml");
    }

    // A COLOUR IS THREE NUMBERS OR IT IS NOT A COLOUR. A short array used to fill the channels it carried and
    // leave the rest at the compiled default, so `clear_color = [0.5]` quietly produced a half-red background
    // the file never described, with nothing in the log to say the rest came from elsewhere. A wrong length
    // now leaves the whole default - the rule every other vector in this file follows - and a finite channel
    // outside the documented 0..1 range is clamped into it instead of going through untouched.
    void test_clear_color_needs_three_channels_and_clamps_the_range() {
        auto const defaults = deren::app_config::load_settings("clear-color-missing.toml").render.clear_color;
        for (char const* const body :
             {"clear_color = [0.5]\n", "clear_color = [0.5, 0.25]\n", "clear_color = [0.5, 0.25, 0.75, 1.0]\n"}) {
            std::ofstream("clear-color-shape.toml") << "[render]\n" << body;
            auto const color = deren::app_config::load_settings("clear-color-shape.toml").render.clear_color;
            CHECK(color[0] == defaults[0]);
            CHECK(color[1] == defaults[1]);
            CHECK(color[2] == defaults[2]);
        }
        std::filesystem::remove("clear-color-shape.toml");

        std::ofstream("clear-color-range.toml") << "[render]\nclear_color = [2.0, -1.0, 0.5]\n";
        auto const clamped = deren::app_config::load_settings("clear-color-range.toml").render.clear_color;
        CHECK(clamped[0] == 1.0f);
        CHECK(clamped[1] == 0.0f);
        CHECK(clamped[2] == 0.5f);
        std::filesystem::remove("clear-color-range.toml");

        // An in-range colour is still taken verbatim, so the range rule is a clamp and not a reader that
        // replaces everything.
        std::ofstream("clear-color-valid.toml") << "[render]\nclear_color = [0.1, 0.2, 0.3]\n";
        auto const valid = deren::app_config::load_settings("clear-color-valid.toml").render.clear_color;
        CHECK(valid[0] == 0.1f);
        CHECK(valid[1] == 0.2f);
        CHECK(valid[2] == 0.3f);
        std::filesystem::remove("clear-color-valid.toml");
    }

    // THE PANEL SIZE IS PIXELS, SO IT IS A FLOAT. Reading only `value<std::int64_t>()` silently ignored a
    // fractional size and kept the default, so a DPI-scaled 380.5 did nothing at all. Both spellings now read
    // alike; a non-finite value keeps the default, and a negative one clamps to 0 (ImGui's auto-size).
    void test_gui_panel_sizes_accept_fractional_pixels() {
        auto const defaults = deren::app_config::load_settings("panel-missing.toml").gui;
        std::ofstream("panel-fractional.toml") << "[gui]\npanel_width = 380.5\npanel_height = 140.25\n";
        auto const fractional = deren::app_config::load_settings("panel-fractional.toml").gui;
        CHECK(fractional.panel_width == 380.5f);
        CHECK(fractional.panel_height == 140.25f);
        std::filesystem::remove("panel-fractional.toml");

        std::ofstream("panel-integer.toml") << "[gui]\npanel_width = 500\npanel_height = 20\n";
        auto const integer = deren::app_config::load_settings("panel-integer.toml").gui;
        CHECK(integer.panel_width == 500.0f);
        CHECK(integer.panel_height == 20.0f);
        std::filesystem::remove("panel-integer.toml");

        std::ofstream("panel-invalid.toml") << "[gui]\npanel_width = nan\npanel_height = -12.0\n";
        auto const invalid = deren::app_config::load_settings("panel-invalid.toml").gui;
        CHECK(invalid.panel_width == defaults.panel_width);
        CHECK(invalid.panel_height == 0.0f);
        std::filesystem::remove("panel-invalid.toml");
    }

    // A PROBE THAT IS NOT THREE FINITE NUMBERS IS NOT USABLE, AND SAYS SO ON EVERY CHANNEL. The NaN sentinel
    // is how `set_local_probe` refuses a probe, so marking only [0] left `[NaN, 0, 0]` for a two-element array
    // and let an explicit `inf` through as an infinity - a half-valid probe the log could report as if the
    // file had supplied those numbers. Every component is NaN now, and `fade`/`gain` follow the same rule.
    void test_reflection_probe_vectors_are_all_or_nothing() {
        auto const defaults = deren::app_config::load_settings("probe-missing.toml").reflection_probe;
        std::ofstream("probe-short.toml") << "[reflection_probe]\nenabled = true\nposition = [1.0, 2.0]\n";
        auto const short_vec = deren::app_config::load_settings("probe-short.toml").reflection_probe;
        CHECK(!std::isfinite(short_vec.position[0]));
        CHECK(!std::isfinite(short_vec.position[1]));
        CHECK(!std::isfinite(short_vec.position[2]));
        std::filesystem::remove("probe-short.toml");

        // An explicit non-finite component is rejected the same way as a missing one: only the *absent* key
        // keeps a compiled default, because a stated-but-unusable number must not look deliberate.
        std::ofstream("probe-inf.toml") << "[reflection_probe]\nenabled = true\nposition = [inf, 0.0, 0.0]\n"
                                           "box_min = [0.0, -inf, 0.0]\nbox_max = [0.0, 0.0, nan]\n";
        auto const inf_vec = deren::app_config::load_settings("probe-inf.toml").reflection_probe;
        CHECK(!std::isfinite(inf_vec.position[0]) && !std::isfinite(inf_vec.position[1]) &&
              !std::isfinite(inf_vec.position[2]));
        CHECK(!std::isfinite(inf_vec.minimum[0]) && !std::isfinite(inf_vec.minimum[1]) && !std::isfinite(inf_vec.minimum[2]));
        CHECK(!std::isfinite(inf_vec.maximum[0]) && !std::isfinite(inf_vec.maximum[1]) && !std::isfinite(inf_vec.maximum[2]));
        std::filesystem::remove("probe-inf.toml");

        std::ofstream("probe-scalars.toml") << "[reflection_probe]\nenabled = true\ngain = \"bad\"\nfade = inf\n";
        auto const scalars = deren::app_config::load_settings("probe-scalars.toml").reflection_probe;
        CHECK(!std::isfinite(scalars.fade));
        CHECK(!std::isfinite(scalars.gain));
        std::filesystem::remove("probe-scalars.toml");

        // The usable probe still reads back verbatim, and absent keys keep their documented defaults.
        std::ofstream("probe-valid.toml") << "[reflection_probe]\nenabled = true\nposition = [1.5, -2.5, 3.5]\n"
                                             "box_min = [-1.0, -2.0, -3.0]\nbox_max = [1.0, 2.0, 3.0]\n"
                                             "fade = 0.25\ngain = 2.0\n";
        auto const valid = deren::app_config::load_settings("probe-valid.toml").reflection_probe;
        CHECK(valid.position[0] == 1.5f && valid.position[1] == -2.5f && valid.position[2] == 3.5f);
        CHECK(valid.minimum[1] == -2.0f);
        CHECK(valid.maximum[2] == 3.0f);
        CHECK(valid.fade == 0.25f);
        CHECK(valid.gain == 2.0f);
        std::filesystem::remove("probe-valid.toml");
        std::ofstream("probe-absent.toml") << "[reflection_probe]\nenabled = true\n";
        auto const absent = deren::app_config::load_settings("probe-absent.toml").reflection_probe;
        CHECK(absent.fade == defaults.fade);
        CHECK(absent.gain == defaults.gain);
        std::filesystem::remove("probe-absent.toml");
    }
} // namespace

std::int32_t main() {
    std::ofstream("probe-invalid.toml") << "[reflection_probe]\nenabled=true\nposition=\"bad\"\nfade=\"bad\"\n";
    auto invalid_probe = deren::app_config::load_settings("probe-invalid.toml").reflection_probe;
    CHECK(!std::isfinite(invalid_probe.position[0]));
    CHECK(!std::isfinite(invalid_probe.fade));
    std::filesystem::remove("probe-invalid.toml");
    auto const shape_profile =
        write_profile("toon-shape.toml", "toon", ".rig.toml",
                      "nose_shadow_reduction=0.8\nhair_highlight_width=0.3\nhair_highlight_shift=-0.2\n");
    auto shape = deren::app_config::load_settings("toon-shape.toml").toon;
    CHECK(shape.nose_shadow_reduction == .8f);
    CHECK(shape.hair_highlight_width == .3f);
    CHECK(shape.hair_highlight_shift == -.2f);
    std::ofstream(shape_profile) << "nose_shadow_reduction=nan\nhair_highlight_width=5\nhair_highlight_shift=-5\n";
    shape = deren::app_config::load_settings("toon-shape.toml").toon;
    CHECK(shape.nose_shadow_reduction == 0);
    CHECK(shape.hair_highlight_width == 1);
    CHECK(shape.hair_highlight_shift == -1);
    std::filesystem::remove("toon-shape.toml");
    std::filesystem::remove(shape_profile);
    CHECK(!deren::app_config::app_settings{}.toon.hair_masked_highlights);
    CHECK(!deren::app_config::app_settings{}.toon.face_angular_sdf);
    auto const modes_profile =
        write_profile("toon-modes.toml", "toon", ".rig.toml", "hair_masked_highlights=true\nface_angular_sdf=true\n");
    auto modes = deren::app_config::load_settings("toon-modes.toml").toon;
    CHECK(modes.hair_masked_highlights && modes.face_angular_sdf);
    std::ofstream(modes_profile) << "hair_masked_highlights=1\nface_angular_sdf=\"true\"\n";
    modes = deren::app_config::load_settings("toon-modes.toml").toon;
    CHECK(!modes.hair_masked_highlights && !modes.face_angular_sdf);
    std::filesystem::remove("toon-modes.toml");
    std::filesystem::remove(modes_profile);
    test_environment_viewing_controls();
    test_environment_invalid_controls();
    for (auto value : {"0", "-1", "nan", "inf", "1e100", "1e-100", "\"wrong\""}) {
        auto file = std::filesystem::path("subtilis-invalid.toml");
        {
            std::ofstream out(file);
            out << "[experimental]\nsubtilis_error_px = " << value << '\n';
        }
        CHECK(deren::app_config::load_settings(file.string()).render.subtilis_error_px == 1.f);
        std::filesystem::remove(file);
    }
    {
        auto file = std::filesystem::path("subtilis-page-budget-range.toml");
        {
            std::ofstream out(file);
            out << "[experimental]\n"
                   "subtilis_page_upload_bytes = 4294967297\n"
                   "subtilis_resident_page_bytes = 1234\n";
        }
        auto const settings = deren::app_config::load_settings(file.string());
        CHECK(settings.render.subtilis_page_upload_bytes == 4294967296ull);
        CHECK(settings.render.subtilis_resident_page_bytes == 65536ull);
        std::filesystem::remove(file);
    }
    {
        auto file = std::filesystem::path("subtilis-page-budget-valid.toml");
        {
            std::ofstream out(file);
            out << "[experimental]\n"
                   "subtilis_page_upload_bytes = 131072\n"
                   "subtilis_resident_page_bytes = 262144\n";
        }
        auto const settings = deren::app_config::load_settings(file.string());
        CHECK(settings.render.subtilis_page_upload_bytes == 131072ull);
        CHECK(settings.render.subtilis_resident_page_bytes == 262144ull);
        std::filesystem::remove(file);
    }
    test_load_settings_applies_toml();
    test_example_config_matches_documentation();
    test_rt_reflection_whitelist_parses_and_clamps();
    test_rt_reflection_samples_parses_rounds_and_clamps();
    test_toon_rig_rejects_nonfinite_and_clamps();
    test_vectors_and_colours_are_three_numbers_or_nothing();
    test_nonfinite_scalars_keep_the_default();
    test_integer_options_do_not_wrap_when_narrowed();
    test_clear_color_needs_three_channels_and_clamps_the_range();
    test_gui_panel_sizes_accept_fractional_pixels();
    test_reflection_probe_vectors_are_all_or_nothing();
    test_software_raster_threshold_rejects_nonpositive_and_nonfinite();
    test_load_settings_missing_file_keeps_defaults();
    test_lighting_values_are_clamped();
    test_generated_config_parses();
    test_model_ask_sentinel_is_recognized_and_never_a_path();
    test_toon_shadow_softness_ladder_is_sanitized();
    test_area_light_derivation_matches_the_reference_package();
    test_resolve_from_argv_merges_config_and_positional();
    test_resolve_from_argv_asset_options();
    test_retired_render_keys_stay_legal();
    test_model_format_follows_the_extension();
    test_scene_objects_parse_and_sanitise();
    test_project_launch_settings();
    test_unknown_keys_are_strict_in_project_files();
    test_project_manifest_rejects_unknown_keys();
    test_project_arguments_are_explicit();
    test_input_actions();
    return deren::vk_test::finish("test_app_config");
}
