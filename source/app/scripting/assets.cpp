module;
#include <glm/glm.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.utility;
import deren.engine.scene_tree;
import deren.app.toon;
import deren.asset_library;
import deren.gaussian_loader;
import deren.gltf_loader;
import deren.toon_material_sidecar;

namespace deren::app {
    namespace {
        // The `.toon.tsv` beside a character is a dump of the reference game's material
        // inspector: every value arrives as TEXT (`"1.0,1.0,1.0,1.0"`, `"0.6000000238418579"`), and the
        // shading stage consumes the same slots glTF describes - so the text has to become the slot's own
        // type before `resolve_materials` freezes it.
        /** strtof with a full-string check (no exceptions: std::stof would abort under -fno-exceptions). */
        std::optional<float> parse_number(std::string_view const text) {
            if (text.empty()) {
                return std::nullopt;
            }
            deren::utility::vessel::string const copy(text); // strtof needs a null-terminated buffer
            char* end = nullptr;
            float const value = std::strtof(copy.c_str(), &end);
            if (end == copy.c_str() || *end != '\0') {
                return std::nullopt;
            }
            return value;
        }

        /** `"r,g,b[,a]"` with `components` fields; a negative or non-finite field rejects the whole row. */
        std::optional<glm::vec4> parse_toon_colour(std::string_view fields, int const components) {
            glm::vec4 colour(1.0f);
            for (int component = 0; component < components; ++component) {
                auto const comma = fields.find(',');
                auto const value = parse_number(fields.substr(0, comma));
                if (!value || !std::isfinite(*value) || *value < 0.0f ||
                    (component + 1 < components && comma == std::string_view::npos)) {
                    return std::nullopt;
                }
                colour[component] = *value;
                if (comma != std::string_view::npos) {
                    fields.remove_prefix(comma + 1);
                }
            }
            return colour;
        }

        /** The reference's colour rows are DISPLAY-ENCODED; the shader multiplies in linear light. */
        float toon_srgb_decode(float const value) {
            if (value <= 0.04045f) {
                return value / 12.92f;
            }
            return value < 1.0f ? std::pow((value + 0.055f) / 1.055f, 2.4f) : std::pow(value, 2.4f);
        }

        struct managed_asset {
            std::uint64_t id = 0;
            std::string asset_id;
            std::unique_ptr<gltf::scenes> model;
            utility::vessel::vector<gltf::resolved_material> materials;
            // THE TOON MATERIAL SIDECAR, when this asset ships one (the normal case for a character).
            // Both are heap-owned so their addresses survive `assets` growing: the lookup state keeps
            // raw pointers to them, and the import reads the model's decoded pixels through the
            // sidecar's texture names (see `toon_texture_callback`).
            std::unique_ptr<deren::toon::sidecar> sidecar;
            std::unique_ptr<deren::app::detail::toon_lookup_state> toon;
            // THE SPLAT CLOUD, for `type = "gaussian"`. A cloud has no glTF scene and no materials:
            // `cloud` is set exactly when `model` is null, and the binder stages it in the shared
            // splat pass instead of importing primitives.
            std::unique_ptr<deren::gaussian::asset> cloud;
            // THE FACE FRAME, measured ONCE at load from the face-family mesh (see
            // `deren::gltf::face_frame_of`). It is the loader's measurement of where the PAINTED FACE
            // looks, which is not where a head bone points; the managed side reads it through ABI 29 and
            // derives the head basis the face SDF shades in. `valid == false` when the asset has no
            // usable face primitive, in which case the renderer's fallback frame stays in force.
            deren::gltf::face_frame face_frame{};
            std::array<float, 3> import_shift{};
            std::array<float, 3> scene_center{};
            float scene_radius = 0.0f;
            glm::vec3 bounds_half_extent{};
            std::string default_pipeline;
            utility::vessel::vector<std::string> pipelines;
            unsigned references = 0;
        };

        struct asset_state {
            std::filesystem::path root;
            asset_library::asset_library library;
            bool scanned = false;
            utility::vessel::vector<managed_asset> assets;
            std::uint64_t next_asset_id = 1;
        };

        // Asset source data outlives the script scenes that loaded it; like managed trees, the
        // registry itself is intentionally leaked so static destruction order cannot invalidate it.
        asset_state& assets() {
            static auto* state = new asset_state();
            return *state;
        }

        bool has_asset_directory(asset_state const& state) {
            std::error_code error;
            return state.scanned && std::filesystem::is_directory(state.root, error);
        }

        scripting::script_status borrow_asset_path(std::filesystem::path const& path, scripting::utf8_view* result) {
            if (result == nullptr) {
                return scripting::script_status::invalid_argument;
            }
            *result = {};
            if (path.empty()) {
                return scripting::script_status::asset_not_found;
            }
            thread_local std::u8string text;
            text = path.u8string();
            *result = {.data = reinterpret_cast<char const*>(text.data()), .length = static_cast<std::uint32_t>(text.size())};
            return scripting::script_status::success;
        }

        managed_asset* find_asset(std::uint64_t const id) {
            for (auto& entry : assets().assets) {
                if (entry.id == id) {
                    return &entry;
                }
            }
            return nullptr;
        }
    } // namespace

    void script_scene::configure_asset_library(std::filesystem::path const& root) {
        if (root.empty()) {
            return;
        }
        auto& state = assets();
        if (state.scanned && state.root == root) {
            return;
        }
        state.root = root;
        state.library = asset_library::asset_library::scan(root);
        state.scanned = true;
        std::error_code error;
        if (!state.library.valid() && !std::filesystem::is_directory(root, error)) {
            utility::error("scripts: asset library '{}' is not usable: {}", root.string(), state.library.error());
        }
    }

    scripting::script_status script_scene::asset_catalog_directory(scripting::utf8_view const id,
                                                                   scripting::utf8_view* result) {
        if (result == nullptr || !is_non_empty_string(id)) {
            return scripting::script_status::invalid_argument;
        }
        *result = {};
        auto const* entry = assets().library.find(std::string_view(id.data, id.length));
        return entry != nullptr ? borrow_asset_path(entry->directory, result) : scripting::script_status::asset_not_found;
    }

    scripting::script_status script_scene::asset_face_frame(scripting::asset_handle const asset,
                                                            scripting::face_frame_desc* const value) {
        if (value == nullptr || asset.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        auto& list = assets().assets;
        for (auto const& entry : list) {
            if (entry.id != asset.value) {
                continue;
            }
            // A CLOUD, a model with no face primitive and a model whose face attributes are unusable all
            // land here: managed code then keeps the fallback head frame instead of publishing one nobody
            // measured.
            if (!entry.face_frame.valid) {
                return scripting::script_status::asset_invalid;
            }
            deren::gltf::face_frame const& frame = entry.face_frame;
            *value = scripting::face_frame_desc{
                .forward = {frame.forward.x, frame.forward.y, frame.forward.z},
                .right = {frame.right.x, frame.right.y, frame.right.z},
                .world_forward = {frame.world_forward.x, frame.world_forward.y, frame.world_forward.z},
                .world_right = {frame.world_right.x, frame.world_right.y, frame.world_right.z},
                .world_center = {frame.world_center.x, frame.world_center.y, frame.world_center.z},
                .head_joint = static_cast<std::uint32_t>(frame.head_joint),
                .skin_index = static_cast<std::uint32_t>(frame.skin_index),
                .head_relative = static_cast<std::uint8_t>(frame.head_relative),
                .valid = 1,
                .padding = {0, 0}};
            return scripting::script_status::success;
        }
        return scripting::script_status::asset_not_found;
    }

    scripting::script_status script_scene::asset_pipeline_count(scripting::asset_handle const asset,
                                                                std::uint32_t* const count) {
        if (count == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *count = 0;
        auto* source = find_asset(asset.value);
        if (source == nullptr) {
            return scripting::script_status::asset_not_found;
        }
        *count = static_cast<std::uint32_t>(source->pipelines.size());
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::asset_pipeline(scripting::asset_handle const asset, std::uint32_t const index,
                                                          scripting::utf8_view* const name) {
        if (name == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *name = {};
        auto* source = find_asset(asset.value);
        if (source == nullptr) {
            return scripting::script_status::asset_not_found;
        }
        if (index >= source->pipelines.size()) {
            return scripting::script_status::asset_not_found;
        }
        std::string const& pipeline = source->pipelines[index];
        *name = {.data = pipeline.data(), .length = static_cast<std::uint32_t>(pipeline.size())};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::asset_default_pipeline(scripting::asset_handle const asset,
                                                                  scripting::utf8_view* const name) {
        if (name == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *name = {};
        auto* source = find_asset(asset.value);
        if (source == nullptr) {
            return scripting::script_status::asset_not_found;
        }
        if (source->default_pipeline.empty()) {
            return scripting::script_status::asset_invalid;
        }
        *name = {.data = source->default_pipeline.data(),
                 .length = static_cast<std::uint32_t>(source->default_pipeline.size())};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::list_asset(std::uint32_t const index, scripting::utf8_view* const id) {
        if (id == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *id = {};
        auto const& state = assets();
        if (!state.library.valid() && !has_asset_directory(state)) {
            return scripting::script_status::asset_invalid;
        }
        auto const entries = state.library.entries();
        if (index >= entries.size()) {
            return scripting::script_status::asset_not_found;
        }
        auto const& entry = entries[index];
        *id = {.data = entry.id.data(), .length = static_cast<std::uint32_t>(entry.id.size())};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::load_asset(scripting::utf8_view const id, scripting::asset_handle* asset) {
        if (asset == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *asset = {};
        if (!is_non_empty_string(id)) {
            return scripting::script_status::invalid_argument;
        }
        auto& state = assets();
        if (!state.scanned || !state.library.valid()) {
            return scripting::script_status::asset_invalid;
        }
        std::string_view const id_text{id.data, id.length};
        for (auto& entry : state.assets) {
            if (entry.asset_id == id_text) {
                ++entry.references;
                *asset = {.value = entry.id};
                return scripting::script_status::success;
            }
        }
        auto const* entry = state.library.find(id_text);
        if (entry == nullptr) {
            return scripting::script_status::asset_not_found;
        }
        // A GAUSSIAN ASSET IS A CLOUD, NOT A MODEL: `model` names a `.ply` the splat loader reads, and
        // there is no scene to import, no material to resolve and no sidecar to look for. Its bounds are
        // the cloud's own 3-sigma support, which is what frames it and what the binder reports.
        if (entry->type == asset_library::asset_type::gaussian) {
            auto loaded = deren::gaussian::load_ply(entry->model.string());
            if (!loaded) {
                utility::error("scripts: could not read the gaussian cloud '{}' from '{}' (error {}, byte {})", entry->id,
                               entry->model.string(), static_cast<std::int32_t>(loaded.error().code),
                               loaded.error().byte_offset);
                return scripting::script_status::asset_invalid;
            }
            glm::vec3 const low{loaded->bounds_min[0], loaded->bounds_min[1], loaded->bounds_min[2]};
            glm::vec3 const high{loaded->bounds_max[0], loaded->bounds_max[1], loaded->bounds_max[2]};
            auto const cloud_center = (low + high) * 0.5F;
            auto const cloud_radius = glm::length(high - low) * 0.5F;
            std::array<float, 3> const import_shift{-cloud_center.x, -cloud_center.y - cloud_radius, -cloud_center.z};
            std::array<float, 3> const scene_center{cloud_center.x + import_shift[0], cloud_center.y + import_shift[1],
                                                    cloud_center.z + import_shift[2]};
            utility::log("gaussian cloud: '{}' - {} splats, SH degree {}, bounds ({:.2f}, {:.2f}, {:.2f})..({:.2f}, "
                         "{:.2f}, {:.2f})",
                         entry->model.string(), loaded->particles.size(), loaded->sh_degree, low.x, low.y, low.z, high.x,
                         high.y, high.z);
            auto const cloud_handle = state.next_asset_id++;
            state.assets.push_back(managed_asset{.id = cloud_handle,
                                                 .asset_id = entry->id,
                                                 .model = nullptr,
                                                 .materials = {},
                                                 .sidecar = nullptr,
                                                 .toon = nullptr,
                                                 .cloud = std::make_unique<deren::gaussian::asset>(std::move(*loaded)),
                                                 .import_shift = import_shift,
                                                 .scene_center = scene_center,
                                                 .scene_radius = cloud_radius,
                                                 .bounds_half_extent = (high - low) * 0.5F,
                                                 .default_pipeline = {},
                                                 .pipelines = {},
                                                 .references = 1});
            *asset = {.value = cloud_handle};
            return scripting::script_status::success;
        }
        auto loaded = gltf::load_model(entry->model.string(),
                                       gltf::load_options{.extract_subtilis_payload = false,
                                                          .asset_up_axis = entry->z_up ? gltf::up_axis::z : gltf::up_axis::y,
                                                          .motion_file = entry->motion.string()});
        if (!loaded) {
            utility::error("scripts: could not load asset '{}' from '{}'", entry->id, entry->model.string());
            return scripting::script_status::asset_invalid;
        }
        auto model = std::make_unique<gltf::scenes>(std::move(*loaded));
        auto const bounds = gltf::compute_scene_bounds(*model);
        // THE TOON MATERIAL SIDECAR, resolved against THIS model's images. A `.toon.tsv` beside the
        // model names a second set of slots glTF has no concept of (diffuse ramp, shadow LUT, specular
        // ramp, matcap, face SDF) and nothing connects that file to the model except IMAGE NAMES. The
        // lookup is baked once per asset here and installed right before the import (see the binder in
        // run.cpp), because the runtime's import is the only moment that reads it.
        std::unique_ptr<deren::toon::sidecar> sidecar;
        std::unique_ptr<deren::app::detail::toon_lookup_state> toon;
        auto const loaded_sidecar = deren::toon::load_sidecar(entry->model.string());
        if (!loaded_sidecar.has_value()) {
            utility::log("toon sidecar: NOT READ for '{}' - {}", entry->model.string(), loaded_sidecar.error());
        } else if (loaded_sidecar->empty()) {
            utility::log("toon sidecar: none beside '{}' (the normal case for a model that is not a character)",
                         entry->model.string());
        } else {
            sidecar = std::make_unique<deren::toon::sidecar>(*loaded_sidecar);
            deren::app::detail::log_toon_sidecar(*model, *sidecar);
            toon = std::make_unique<deren::app::detail::toon_lookup_state>();
            toon->sidecar = sidecar.get();
            toon->scenes = model.get();
            deren::app::detail::bake_toon_textures(*toon);
        }
        // ---- THE CAPTURED MATERIAL INPUTS ARE STAGED HERE, BEFORE THE glTF SLOTS ARE RESOLVED ----
        //
        // The sidecar's rows for `_UseEmission` / `_EmissionMap` / `_EmissionBrightness` /
        // `_EmissionColor` describe the emissive slot of a material whose glTF node states NOTHING (the
        // reference game drove it from the material inspector instead), and an OVERLAY material states
        // its tint in `_BaseColor` with the same reason. `resolve_materials` is the moment those slots
        // are finalised into the draw records, so the write has to happen before it - afterwards the
        // value would only reach the mip chain, not the shading stage.
        if (sidecar != nullptr) {
            for (auto& material : model->materials) {
                auto const* row = sidecar->find(material.name);
                if (row == nullptr) {
                    continue;
                }
                // An overlay leaf multiplies its captured `_BaseColor` over what the character stage wrote;
                // its alpha is squared because the reference's overlay shader does that (see HEAD).
                if (gltf::overlay_kind_of(material.name) != gltf::overlay_kind::none && row->others.contains("_GameToon0")) {
                    auto const base = row->others.find("_BaseColor");
                    if (base != row->others.end()) {
                        if (auto const tint = parse_toon_colour(base->second, 4); tint && tint->a <= 1.0f) {
                            material.factors.base_color_factor = glm::vec4(toon_srgb_decode(tint->r), toon_srgb_decode(tint->g),
                                                                           toon_srgb_decode(tint->b), tint->a * tint->a);
                        }
                    }
                    continue;
                }
                // The emissive staging is the CLOTH family's only: the reference's body/face/hair materials
                // state `_UseEmission 0` and their glow is the albedo's, so a material that switches the
                // flag off keeps the slot glTF gave it. A material that already HAS an emissive texture is
                // the artist's own choice and is left alone.
                if (!row->enabled_by_flag("_UseEmission") || gltf::toon_family_of(material.name) != gltf::toon_family::cloth ||
                    material.texture_indices.contains("emissive")) {
                    continue;
                }
                // `_GameToon0` is the per-material captured profile vector; its FIRST field is the cloth
                // flag (`1` when the game actually ran this material's emissive path). The row exists for
                // every material, so the gate is the value rather than the row's presence.
                auto const profile = row->others.find("_GameToon0");
                if (profile == row->others.end()) {
                    continue;
                }
                auto const fields = std::string_view(profile->second);
                float const captured_cloth = parse_number(fields.substr(0, fields.find(','))).value_or(0.0f);
                if (!std::isfinite(captured_cloth) || captured_cloth <= 0.5f) {
                    continue;
                }
                auto const map = row->slot("_EmissionMap");
                auto const texture = model->texture_index_by_name(map);
                float const brightness = row->scalar("_EmissionBrightness", 1.0f);
                if (!texture || !std::isfinite(brightness) || brightness <= 0.0f) {
                    continue;
                }
                glm::vec3 tint(0.0f);
                if (auto const colour = row->others.find("_EmissionColor"); colour != row->others.end()) {
                    auto const value = parse_toon_colour(colour->second, 3);
                    if (!value) {
                        continue;
                    }
                    tint = glm::vec3(toon_srgb_decode(value->r), toon_srgb_decode(value->g), toon_srgb_decode(value->b));
                }
                material.texture_indices.emplace("emissive", *texture);
                material.factors.emissive_factor = tint * brightness;
                utility::log("toon emission: '{}' uses '{}' at brightness {}", material.name, map, brightness);
            }
        }
        // A sidecar'd asset keeps its raw decoded pixels alive: the toon lanes read them through the
        // lookup during the import, and `consume_texture_pixels` would have moved them into the mip
        // chains already (the mip chain is what the ordinary PBR slots sample, so nothing else needs
        // them once the toon lookup is installed).
        auto materials = gltf::resolve_materials(*model, sidecar == nullptr);
        auto const center = (bounds.min + bounds.max) * 0.5F;
        auto const radius = glm::length(bounds.max - bounds.min) * 0.5F;
        std::array<float, 3> const import_shift{-center.x, -center.y - radius, -center.z};
        // Where the bounds' centre lands once the import shift is applied - the sphere the shadow
        // fit frames (HEAD's single-object `scene_sink`, which is (0, -radius, 0)).
        std::array<float, 3> const scene_center{center.x + import_shift[0], center.y + import_shift[1],
                                                center.z + import_shift[2]};
        // THE FACE FRAME, measured once here rather than on every query: it picks the face-family mesh
        // and averages its UV side bands, and the answer cannot change after the load.
        deren::gltf::face_frame const face_frame = deren::gltf::face_frame_of(*model, 0);
        if (face_frame.valid) {
            utility::log("face frame: '{}' forward ({:.3f}, {:.3f}, {:.3f}) right ({:.3f}, {:.3f}, {:.3f}) head-relative {}",
                         entry->id, face_frame.forward.x, face_frame.forward.y, face_frame.forward.z, face_frame.right.x,
                         face_frame.right.y, face_frame.right.z, face_frame.head_relative);
        }
        auto const handle = state.next_asset_id++;
        utility::vessel::vector<std::string> pipelines;
        pipelines.reserve(entry->pipelines.size());
        for (std::string const& pipeline : entry->pipelines) {
            pipelines.push_back(pipeline);
        }
        state.assets.push_back(managed_asset{.id = handle,
                                             .asset_id = entry->id,
                                             .model = std::move(model),
                                             .materials = std::move(materials),
                                             .sidecar = std::move(sidecar),
                                             .toon = std::move(toon),
                                             .cloud = nullptr,
                                             .face_frame = face_frame,
                                             .import_shift = import_shift,
                                             .scene_center = scene_center,
                                             .scene_radius = radius,
                                             .bounds_half_extent = (bounds.max - bounds.min) * 0.5F,
                                             .default_pipeline = entry->default_pipeline,
                                             .pipelines = std::move(pipelines),
                                             .references = 1});
        *asset = {.value = handle};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::release_asset(scripting::asset_handle const asset) {
        if (asset.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        auto& list = assets().assets;
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->id != asset.value) {
                continue;
            }
            if (it->references == 0) {
                return scripting::script_status::asset_invalid;
            }
            if (--it->references == 0) {
                list.erase(it);
            }
            return scripting::script_status::success;
        }
        return scripting::script_status::asset_not_found;
    }

    scripting::script_status script_scene::bind_asset(std::uint64_t const tree, scripting::node_handle const parent,
                                                      scripting::asset_handle const asset,
                                                      scripting::transform_value const* offset, scripting::node_handle* root) {
        if (root == nullptr || offset == nullptr || !is_valid_pose(*offset)) {
            return scripting::script_status::invalid_argument;
        }
        *root = {};
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* tree_entry = find_managed_tree_entry(tree);
        bool const is_active = tree_entry != nullptr && tree_entry->active;
        auto* source = find_asset(asset.value);
        if (source == nullptr) {
            return scripting::script_status::asset_not_found;
        }

        engine::scene_tree::scene_node* wrapper;
        if (parent.value == 0) {
            wrapper = &scene->add_root();
        } else {
            auto* parent_node = scene->find_node(to_entity(parent));
            if (parent_node == nullptr) {
                return scripting::script_status::invalid_node;
            }
            wrapper = &parent_node->add_child();
        }
        wrapper->node_name.assign(source->asset_id);
        (void)wrapper->set_local_matrix(to_local_matrix(*offset));
        auto const wrapper_handle = to_handle(wrapper->node_id());
        if (engine::scene_tree::components().try_emplace<placement>(to_entity(wrapper_handle), placement{*offset}) == nullptr) {
            scene->destroy_node(wrapper->node_id());
            return scripting::script_status::invalid_node;
        }
        glm::vec3 center{source->scene_center[0], source->scene_center[1], source->scene_center[2]};
        if (source->cloud) {
            // Clouds are staged without the model import's centering shift.
            center -= glm::vec3{source->import_shift[0], source->import_shift[1], source->import_shift[2]};
        }
        if (engine::scene_tree::components().try_emplace<pipeline_binding>(
                to_entity(wrapper_handle), pipeline_binding{source->pipelines, center, source->bounds_half_extent}) ==
            nullptr) {
            scene->destroy_node(wrapper->node_id());
            return scripting::script_status::invalid_node;
        }

        if (is_active) {
            auto* owner = tree_entry == nullptr ? nullptr : tree_entry->owner;
            managed_asset_source const asset_source{.scenes = source->model.get(),
                                                    .cloud = source->cloud.get(),
                                                    .materials = source->materials,
                                                    .import_shift = source->import_shift,
                                                    .scene_center = source->scene_center,
                                                    .scene_radius = source->scene_radius,
                                                    .toon = source->toon.get(),
                                                    .default_pipeline = source->default_pipeline,
                                                    .pipelines = source->pipelines};
            if (owner == nullptr || owner->asset_binder.bind == nullptr ||
                !owner->asset_binder.bind(owner->asset_binder.context, *wrapper, source->asset_id, asset_source)) {
                scene->destroy_node(wrapper->node_id());
                return scripting::script_status::asset_invalid;
            }
            *root = wrapper_handle;
            return scripting::script_status::success;
        }

        constexpr scripting::transform_value identity{.position = {.x = 0.0f, .y = 0.0f, .z = 0.0f},
                                                      .rotation_degrees = {.x = 0.0f, .y = 0.0f, .z = 0.0f},
                                                      .scale = {.x = 1.0f, .y = 1.0f, .z = 1.0f}};
        auto add_node_components = [](engine::scene_tree::scene_node const& node, scripting::transform_value const& pose) {
            return engine::scene_tree::components().try_emplace<placement>(node.node_id(), placement{pose}) != nullptr;
        };

        for (auto const& source_scene : source->model->scene) {
            auto& scene_root = wrapper->add_child();
            scene_root.node_name.assign(source_scene.name.data(), source_scene.name.size());
            if (!add_node_components(scene_root, identity)) {
                scene->destroy_node(wrapper->node_id());
                return scripting::script_status::invalid_node;
            }
            auto append_children = [&](auto&& self, engine::scene_tree::scene_node& target, gltf::scene const& scene_value,
                                       std::size_t const index) -> bool {
                if (index >= scene_value.nodes.size()) {
                    return false;
                }
                auto const& value = scene_value.nodes[index];
                auto& node = target.add_child();
                node.node_name.assign(value.name.data(), value.name.size());
                (void)node.set_local_matrix(value.local_transform);
                node.source_index = value.source_index;
                if (!add_node_components(node,
                                         pose_from_matrix(value.local_transform).value_or(scripting::transform_value{}))) {
                    return false;
                }
                for (auto const child : value.children) {
                    if (!self(self, node, scene_value, child)) {
                        return false;
                    }
                }
                return true;
            };
            for (auto const index : source_scene.root_indices) {
                if (!append_children(append_children, scene_root, source_scene, index)) {
                    scene->destroy_node(wrapper->node_id());
                    return scripting::script_status::invalid_node;
                }
            }
        }
        *root = wrapper_handle;
        return scripting::script_status::success;
    }

    script_scene::module_table script_scene::get_asset_catalog_module() {
        struct catalog_api {
            decltype(&asset_catalog_directory) directory;
        };
        static_assert(sizeof(catalog_api) == sizeof(void*));
        static constexpr catalog_api catalog{asset_catalog_directory};
        return {.address = &catalog, .size = static_cast<std::uint32_t>(sizeof(catalog))};
    }
} // namespace deren::app
