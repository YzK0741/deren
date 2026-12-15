module;
#include <glm/glm.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.utility;
import deren.engine.scene_tree;

namespace deren::app {
    script_scene::placement* script_scene::find(scripting::node_handle handle) {
        utility::ecs::entity const id = to_entity(handle);
        if (!id.valid()) {
            return nullptr;
        }
        return engine::scene_tree::components().try_get<placement>(id);
    }

    scripting::script_status script_scene::get_node_transform(std::uint64_t const tree, scripting::node_handle const node,
                                                              scripting::transform_value* value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(node);
        auto const* scene_node = scene->find_node(id);
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        if (auto const* placement_value = engine::scene_tree::components().try_get<placement>(id)) {
            *value = placement_value->transform;
            return scripting::script_status::success;
        }
        // Renderer-imported children have a local matrix even without a managed placement.
        auto const pose = pose_from_matrix(scene_node->local);
        if (!pose) {
            return scripting::script_status::invalid_argument;
        }
        *value = *pose;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_node_transform(std::uint64_t const tree, scripting::node_handle const node,
                                                              scripting::transform_value const* value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        auto const* entry = find_managed_tree_entry(tree);
        if (entry == nullptr || entry->value == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(node);
        auto* scene_node = entry->value->find_node(id);
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        if (!is_valid_pose(*value)) {
            return scripting::script_status::invalid_argument;
        }
        auto* placement_value = engine::scene_tree::components().try_get<placement>(id);
        if (placement_value == nullptr) {
            return scripting::script_status::invalid_node;
        }
        placement_value->transform = *value;
        auto const local = to_local_matrix(*value);
        if (scene_node->local != local) {
            scene_node->local = local;
            if (entry->active && entry->owner != nullptr && entry->owner->host.scene_transforms_changed != nullptr) {
                entry->owner->host.scene_transforms_changed(entry->owner->host.context);
            }
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::query_node_space(std::uint64_t tree, scripting::node_handle node, float* world,
                                                            float* parent_world) {
        if (world == nullptr || parent_world == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        glm::mat4 local_to_world, parent_to_world;
        if (!scene->find_world(to_entity(node), local_to_world, &parent_to_world)) {
            return scripting::script_status::invalid_node;
        }
        // Each GLM column is a System.Numerics row. Copy scalars to avoid alignment assumptions.
        for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 4; ++row) {
                world[4 * column + row] = local_to_world[column][row];
                parent_world[4 * column + row] = parent_to_world[column][row];
            }
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::reparent_node(std::uint64_t const tree, scripting::node_handle const node,
                                                         scripting::node_handle const parent,
                                                         std::uint8_t const keep_transform) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(node);
        if (!id.valid() || scene->find_node(id) == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto const parent_id = to_entity(parent);
        if (parent.value != 0 && scene->find_node(parent_id) == nullptr) {
            return scripting::script_status::invalid_node;
        }
        std::optional<glm::mat4> local_override;
        if (keep_transform != 0) {
            glm::mat4 world{1.0f};
            if (!scene->find_world(id, world)) {
                return scripting::script_status::invalid_node;
            }
            glm::mat4 parent_world{1.0f};
            if (parent.value != 0 && !scene->find_world(parent_id, parent_world)) {
                return scripting::script_status::invalid_node;
            }
            // A collapsed chain (a zero scale somewhere above) has no inverse; refusing beats handing
            // back a local transform full of infinities.
            if (std::abs(glm::determinant(parent_world)) < 1.0e-12F) {
                return scripting::script_status::invalid_argument;
            }
            local_override = glm::inverse(parent_world) * world;
        }
        if (!scene->reparent_node(id, parent_id, local_override ? &*local_override : nullptr)) {
            // The engine refuses a move into the node's own subtree (and a move onto itself).
            return scripting::script_status::invalid_argument;
        }
        if (local_override) {
            // Keep the transform the managed side can read back (the TRS pose) consistent with the
            // full matrix the move produced.
            if (auto* const placement_value = engine::scene_tree::components().try_get<placement>(id)) {
                placement_value->transform = pose_from_matrix(*local_override).value_or(scripting::transform_value{});
            }
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_transform(scripting::node_handle node, scripting::transform_value* value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        auto* placement = find(node);
        if (placement == nullptr) {
            return scripting::script_status::invalid_node;
        }
        *value = placement->transform;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_transform(scripting::node_handle node, scripting::transform_value const* value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        // The core callback has only a node handle. Reuse the tree write so all writes update both the component readback and
        // the rendered node.
        for (auto const& entry : managed_trees()) {
            auto const status = set_node_transform(entry.id, node, value);
            if (status != scripting::script_status::invalid_node && status != scripting::script_status::scene_not_found) {
                return status;
            }
        }
        return scripting::script_status::invalid_node;
    }
} // namespace deren::app
