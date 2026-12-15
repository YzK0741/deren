module;
#include <glm/glm.hpp>
module deren.app.application;

import :animation_state;
import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.utility;
import deren.utility.shared;
import deren.engine.animation;
import deren.engine.runtime;
import deren.engine.scene_tree;
import deren.engine.primitive;
import deren.engine.render_layout;
import deren.scripting.managed_host;

namespace deren::app {
    /// Rewrites every imported leaf under @p node to @p pipeline. The walk never consults
    /// `visible`, because a hidden asset subtree must still switch so it renders correctly when
    /// shown again. `unlit` replaces the leaf's material with a cloned unlit variant (recording
    /// the clone source in @p bases so leaving unlit restores the original); `game_toon` and
    /// `pbr` only choose the shading path. Unknown names return false and touch nothing.
    bool apply_pipeline_to_subtree(deren::engine::runtime& runtime, pipeline_material_bases& bases,
                                   deren::engine::scene_tree::scene_node& node, std::string_view const pipeline) {
        if (node.primitive_leaf != nullptr) {
            // Imported leaves always come from runtime::create_primitive(), i.e. they are
            // deren::engine::primitive; RTTI is off, so this is the documented downcast.
            auto& leaf = *static_cast<deren::engine::primitive*>(node.primitive_leaf.get());
            if (pipeline == "pbr") {
                if (auto const found = bases.find(leaf.lifetime_id); found != bases.end()) {
                    if (found->second.base_recorded) {
                        leaf.push.material_index = found->second.base;
                    }
                }
                leaf.pipeline_name = {};
                leaf.path = deren::engine::shading_path::deferred;
            } else if (pipeline == "unlit") {
                auto& row = bases[leaf.lifetime_id];
                if (!row.base_recorded) {
                    row.base = leaf.push.material_index;
                    row.base_recorded = true;
                }
                // clone_material APPENDS a material row and nothing ever frees one, so the clone is
                // made once per leaf: a frame that re-applies `unlit` must not grow the table.
                if (row.unlit.value == 0) {
                    row.unlit = runtime.clone_material(row.base, glm::vec3(1.0f), 1.0f, 1.0f, 1.0f, true);
                }
                leaf.pipeline_name = {};
                leaf.path = deren::engine::shading_path::deferred;
                // A failed clone leaves the field zero; then the leaf keeps the material it has,
                // which is the unmodified import.
                if (row.unlit.value != 0) {
                    leaf.push.material_index = row.unlit;
                }
            } else if (pipeline == "game_toon") {
                // Asset selection must enable the pass as well as mark its leaves. An editor
                // may start empty with both startup switches off and import a character later.
                runtime.set_character_forward(true);
                runtime.set_game_toon(true);
                if (auto const found = bases.find(leaf.lifetime_id); found != bases.end()) {
                    if (found->second.base_recorded) {
                        leaf.push.material_index = found->second.base;
                    }
                }
                leaf.pipeline_name = {};
                leaf.path = deren::engine::shading_path::character;
            } else {
                return false;
            }
        }
        for (auto& child : node.children) {
            if (!apply_pipeline_to_subtree(runtime, bases, child, pipeline)) {
                return false;
            }
        }
        return true;
    }
} // namespace deren::app

namespace deren::app::bindings {
    namespace {
        auto apply_managed_pipeline(void* opaque, deren::engine::scene_tree::scene_node& node, std::string_view pipeline)
            -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr ||
                !apply_pipeline_to_subtree(*context->services.runtime, context->materials.pipeline_bases, node, pipeline)) {
                return false;
            }
            context->services.runtime->scene_changed();
            return true;
        }

        auto install_managed_scene(void* opaque, deren::engine::scene_tree::scene& managed) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            // A NEW SCENE STARTS WITH NO CLOUDS: the staged set belongs to the tree that staged it, so a
            // replacement tree must not inherit the previous one's splats. The cached uploads stay valid
            // (their device tables outlive the staging) and are reused when the new tree places them again.
            context->services.runtime->clear_gaussian_assets();
            // A new tree also ends every animation player: each holds a raw pointer to the tree it
            // animated and the node indices the clips address, and set_scene() only stores that
            // pointer, so keeping them would write skin matrices into a tree that no longer exists.
            {
                std::lock_guard const lock{context->animation.mutex};
                if (!context->animation.players.empty()) {
                    deren::utility::log("animation: the scene tree was replaced - dropping {} player(s)",
                                        context->animation.players.size());
                    context->animation.players.clear();
                }
                context->animation.buffers.reset();
            }
            context->animation.publish_snapshot();
            context->services.runtime->set_scene(managed);
            context->services.runtime->scene_changed();
            return true;
        }

        // ---- ABI 35/46: THE ANIMATION ENTRIES ----
        // The queries read the snapshot the frame thread publishes; the commands only queue work for
        // that thread, because a player writes GPU-visible per-slot buffers that may not be touched
        // between pace_and_acquire() and the end of the frame. Each entry names its PLACEMENT, so two
        // characters of the same asset are answered - and commanded - independently.
        auto get_managed_animation_state(void* opaque, deren::scripting::node_handle node,
                                         deren::scripting::animation_state& out) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr) {
                return false;
            }
            std::lock_guard const lock(context->animation.mutex);
            auto const* const entry = context->animation.find_locked(node.value);
            if (entry == nullptr) {
                return false;
            }
            out = entry->state;
            return true;
        }

        auto get_managed_animation_name(void* opaque, deren::scripting::node_handle node, std::uint32_t index,
                                        std::string_view& name) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr) {
                return false;
            }
            std::lock_guard const lock(context->animation.mutex);
            auto const* const entry = context->animation.find_locked(node.value);
            if (entry == nullptr || index >= entry->names.size()) {
                return false;
            }
            // The view borrows the player's storage and lives until the player is rebuilt.
            name = entry->names[index];
            return true;
        }

        auto queue_managed_animation(void* opaque, deren::scripting::node_handle node, deren::app::animation_command_kind kind,
                                     std::uint32_t index, float value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr) {
                return false;
            }
            // Reject against the PUBLISHED snapshot, not against the player: a managed request is
            // answered with success only when the frame thread will certainly be able to apply it.
            std::lock_guard const lock(context->animation.mutex);
            auto* const entry = context->animation.find_locked(node.value);
            if (entry == nullptr) {
                return false;
            }
            switch (kind) {
            case deren::app::animation_command_kind::select:
                if (index >= entry->state.playable_count) {
                    return false;
                }
                break;
            case deren::app::animation_command_kind::cross_fade:
                if (index >= entry->state.playable_count || !std::isfinite(value) || value < 0.0f) {
                    return false;
                }
                break;
            case deren::app::animation_command_kind::playing:
                break;
            case deren::app::animation_command_kind::speed:
                if (!std::isfinite(value) || value < 0.0F) {
                    return false;
                }
                break;
            case deren::app::animation_command_kind::time:
                if (!std::isfinite(value)) {
                    return false;
                }
                break;
            }
            entry->pending.push_back({.kind = kind, .index = index, .value = value});
            return true;
        }

        // One node subtree's material factors, applied between frames. The engine owns ONE material
        // row per imported slot, so an object that needs its own tint or shading path needs a clone;
        // this walk creates it once per leaf and afterwards rebuilds it from the recorded base row.
        auto apply_managed_material_override(void* opaque, deren::engine::scene_tree::scene_node& node,
                                             deren::scripting::material_override_desc const& value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            auto const finite = [](float const number) { return std::isfinite(number); };
            if (!finite(value.tint[0]) || !finite(value.tint[1]) || !finite(value.tint[2]) || !finite(value.metallic_scale) ||
                !finite(value.roughness_scale) || !finite(value.emissive_scale) ||
                value.environment_slot >= deren::engine::render_layout::heap_environment_capacity || value.unlit > 1 ||
                value.enabled > 1) {
                return false;
            }
            auto& runtime = *context->services.runtime;
            glm::vec3 const tint{value.tint[0], value.tint[1], value.tint[2]};
            auto const rewrite = [&](deren::engine::scene_tree::scene_node const& entry) {
                if (entry.primitive_leaf == nullptr) {
                    return;
                }
                // Imported leaves always come from runtime::create_primitive(), i.e. they are
                // deren::engine::primitive; RTTI is off, so this is the documented downcast.
                auto& leaf = *static_cast<deren::engine::primitive*>(entry.primitive_leaf.get());
                auto& row = context->materials.overrides[leaf.lifetime_id];
                if (value.enabled == 0) {
                    // Turning the override off restores the imported material; the clone stays
                    // allocated for a later re-enable rather than churning a table row per toggle.
                    if (row.base_recorded) {
                        leaf.push.material_index = row.base;
                    }
                    return;
                }
                if (!row.base_recorded) {
                    row.base = leaf.push.material_index;
                    row.base_recorded = true;
                }
                if (row.clone.value == 0) {
                    row.clone = runtime.clone_material(row.base, tint, value.metallic_scale, value.roughness_scale,
                                                       value.emissive_scale, value.unlit != 0, value.environment_slot);
                } else {
                    runtime.update_material_override(row.clone, row.base, tint, value.metallic_scale, value.roughness_scale,
                                                     value.emissive_scale, value.unlit != 0, value.environment_slot);
                }
                leaf.push.material_index = row.clone;
            };
            auto walk = [&](auto&& self, deren::engine::scene_tree::scene_node& entry) -> void {
                rewrite(entry);
                // `visible` is deliberately not consulted: a hidden subtree must still be rewritten
                // so it renders with the object's factors when it is shown again.
                for (auto& child : entry.children) {
                    self(self, child);
                }
            };
            walk(walk, node);
            runtime.scene_changed();
            return true;
        }

        void scene_transforms_changed(void* opaque) {
            auto& context = *static_cast<managed_bind_context*>(opaque);
            context.services.runtime->scene_changed();
        }
    } // namespace

    void bind_scene(managed_scene_host& host) {
        host.set_scene = install_managed_scene;
        host.apply_pipeline = apply_managed_pipeline;
        host.apply_material_override = apply_managed_material_override;
        host.animation_state = get_managed_animation_state;
        host.animation_playable_name = get_managed_animation_name;
        host.animation_command = queue_managed_animation;
        host.scene_transforms_changed = scene_transforms_changed;
    }
} // namespace deren::app::bindings
