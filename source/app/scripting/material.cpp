module;
#include <glm/glm.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.engine.scene_tree;

namespace deren::app {
    scripting::script_status script_scene::set_material_override(std::uint64_t const tree, scripting::node_handle const node,
                                                                 scripting::material_override_desc const* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* tree_entry = find_managed_tree_entry(tree);
        if (tree_entry == nullptr || !tree_entry->active || tree_entry->owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* target = scene->find_node(to_entity(node));
        if (target == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto& owner = tree_entry->owner;
        if (owner->host.apply_material_override == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        // The host refuses an out-of-range factor the same way the flat record's validators do, so
        // a rejection is the caller's error rather than a broken asset.
        return owner->host.apply_material_override(owner->host.context, *target, *value)
                   ? scripting::script_status::success
                   : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::set_pipeline(std::uint64_t const tree, scripting::node_handle const node,
                                                        scripting::utf8_view const pipeline) {
        if (!is_non_empty_string(pipeline)) {
            return scripting::script_status::invalid_argument;
        }
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* tree_entry = find_managed_tree_entry(tree);
        if (tree_entry == nullptr || !tree_entry->active || tree_entry->owner == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* target = scene->find_node(to_entity(node));
        if (target == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto* binding = engine::scene_tree::components().try_get<pipeline_binding>(to_entity(node));
        if (binding == nullptr) {
            return scripting::script_status::invalid_node;
        }
        std::string_view const requested{pipeline.data, pipeline.length};
        bool supported = false;
        for (std::string const& candidate : binding->pipelines) {
            if (candidate == requested) {
                supported = true;
                break;
            }
        }
        if (!supported) {
            return scripting::script_status::invalid_argument;
        }
        auto& owner = tree_entry->owner;
        if (owner->host.apply_pipeline == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return owner->host.apply_pipeline(owner->host.context, *target, requested) ? scripting::script_status::success
                                                                                   : scripting::script_status::asset_invalid;
    }
} // namespace deren::app
