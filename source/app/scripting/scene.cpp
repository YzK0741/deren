module;
#include <glm/glm.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.utility;
import deren.engine.scene_tree;

namespace deren::app {
    namespace {
        std::uint64_t next_tree_id() {
            static std::uint64_t next = 1;
            return next++;
        }
    } // namespace

    // Managed trees outlive the script_scene objects that created them. Keep the registry
    // alive until process exit so its destruction order is independent of the node registry.
    utility::vessel::vector<script_scene::managed_tree>& script_scene::managed_trees() {
        static auto* trees = new utility::vessel::vector<managed_tree>();
        return *trees;
    }

    script_scene::managed_tree* script_scene::find_managed_tree_entry(std::uint64_t const id) {
        for (auto& entry : managed_trees()) {
            if (entry.id == id) {
                return &entry;
            }
        }
        return nullptr;
    }

    engine::scene_tree::scene* script_scene::find_managed_tree(std::uint64_t const id) {
        auto* entry = find_managed_tree_entry(id);
        return entry == nullptr ? nullptr : entry->value;
    }

    scripting::script_status script_scene::create_scene_tree(std::uint64_t* tree) {
        if (tree == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *tree = 0;
        auto value = std::make_unique<engine::scene_tree::scene>();
        auto* raw = value.get();
        auto const id = next_tree_id();
        managed_trees().push_back(
            managed_tree{.id = id, .owned = std::move(value), .value = raw, .owner = nullptr, .active = false});
        *tree = id;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::deactivate_scene(std::uint64_t const tree) {
        auto* entry = find_managed_tree_entry(tree);
        if (entry == nullptr || !entry->active) {
            return scripting::script_status::scene_not_found;
        }
        if (entry->owner != nullptr && entry->owner->tree_id == tree) {
            entry->owner->tree = nullptr;
            entry->owner->tree_id = 0;
        }
        entry->owner = nullptr;
        entry->active = false;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::destroy_scene_tree(std::uint64_t const tree) {
        if (tree == 0) {
            return scripting::script_status::invalid_argument;
        }
        auto& trees = managed_trees();
        for (auto it = trees.begin(); it != trees.end(); ++it) {
            if (it->id == tree) {
                if (it->active) {
                    return scripting::script_status::invalid_argument;
                }
                trees.erase(it);
                return scripting::script_status::success;
            }
        }
        return scripting::script_status::scene_not_found;
    }

    scripting::script_status script_scene::create_node(std::uint64_t const tree, scripting::node_handle const parent,
                                                       scripting::utf8_view const name, scripting::transform_value const* local,
                                                       scripting::node_handle* node) {
        if (node == nullptr || local == nullptr || (name.data == nullptr && name.length != 0) || !is_valid_pose(*local)) {
            return scripting::script_status::invalid_argument;
        }
        *node = {};
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        engine::scene_tree::scene_node* added;
        if (parent.value == 0) {
            added = &scene->add_root();
        } else {
            auto* parent_node = scene->find_node(to_entity(parent));
            if (parent_node == nullptr) {
                return scripting::script_status::invalid_node;
            }
            added = &parent_node->add_child();
        }
        added->node_name.assign(name.data == nullptr ? "" : name.data, name.length);
        added->local = to_local_matrix(*local);
        auto const handle = to_handle(added->node_id);
        if (engine::scene_tree::components().try_emplace<placement>(to_entity(handle), placement{*local}) == nullptr) {
            scene->destroy_node(added->node_id);
            return scripting::script_status::invalid_node;
        }
        *node = handle;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::destroy_node(std::uint64_t const tree, scripting::node_handle const node) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(node);
        if (!id.valid()) {
            return scripting::script_status::invalid_argument;
        }
        if (scene->find_node(id) == nullptr) {
            return scripting::script_status::invalid_node;
        }
        notify_node_removal(tree, node);
        return scene->destroy_node(id) ? scripting::script_status::success : scripting::script_status::invalid_node;
    }

    void script_scene::notify_node_removal(std::uint64_t const tree, scripting::node_handle const node) {
        auto const* entry = find_managed_tree_entry(tree);
        auto const* owner = entry ? entry->owner : nullptr;
        if (entry && entry->active && owner && owner->asset_binder.before_remove) {
            // The node goes along: the host state a removal invalidates is scoped to one subtree.
            owner->asset_binder.before_remove(owner->asset_binder.context, node);
        }
    }

    scripting::script_status script_scene::destroy_children(std::uint64_t const tree, scripting::node_handle const parent) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(parent);
        if (!id.valid()) {
            return scripting::script_status::invalid_argument;
        }
        auto const* parent_node = scene->find_node(id);
        if (parent_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        for (auto const& child : parent_node->children) {
            notify_node_removal(tree, to_handle(child.node_id));
        }
        return scene->destroy_children(id) ? scripting::script_status::success : scripting::script_status::invalid_node;
    }

    scripting::script_status script_scene::destroy_children_range(std::uint64_t const tree, scripting::node_handle const parent,
                                                                  std::uint32_t const first, std::uint32_t const count) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(parent);
        if (!id.valid()) {
            return scripting::script_status::invalid_argument;
        }
        auto const* parent_node = scene->find_node(id);
        if (parent_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto const size = parent_node->children.size();
        if (first > size || count > size - first) {
            return scripting::script_status::invalid_argument;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            notify_node_removal(tree, to_handle(parent_node->children[first + i].node_id));
        }
        return scene->destroy_children(id, first, count) ? scripting::script_status::success
                                                         : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::destroy_roots(std::uint64_t const tree, std::uint32_t const first,
                                                         std::uint32_t const count) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const size = scene->roots.size();
        if (first > size || count > size - first) {
            return scripting::script_status::invalid_argument;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            notify_node_removal(tree, to_handle(scene->roots[first + i].node_id));
        }
        return scene->destroy_roots(first, count) ? scripting::script_status::success
                                                  : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::set_node_visible(std::uint64_t const tree, scripting::node_handle const node,
                                                            std::uint8_t const visible) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        scene_node->visible = visible != 0;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::node_child_count(std::uint64_t const tree, scripting::node_handle const node,
                                                            std::uint32_t* const count) {
        if (count == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *count = 0;
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        // A null handle names the scene's ROOT LIST, which is what reparent_node() accepts as "no
        // parent"; a module can therefore walk the whole tree from one handle.
        if (node.value == 0) {
            *count = static_cast<std::uint32_t>(scene->roots.size());
            return scripting::script_status::success;
        }
        auto* const scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        *count = static_cast<std::uint32_t>(scene_node->children.size());
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::node_child(std::uint64_t const tree, scripting::node_handle const node,
                                                      std::uint32_t const index, scripting::node_handle* const child) {
        if (child == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *child = {};
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const visit = [&](auto const& children) -> engine::scene_tree::scene_node const* {
            return index < children.size() ? &children[index] : nullptr;
        };
        engine::scene_tree::scene_node const* found;
        if (node.value == 0) {
            found = visit(scene->roots);
        } else {
            auto const* const scene_node = scene->find_node(to_entity(node));
            if (scene_node == nullptr) {
                return scripting::script_status::invalid_node;
            }
            found = visit(scene_node->children);
        }
        if (found == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *child = to_handle(found->node_id);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::node_name(std::uint64_t const tree, scripting::node_handle const node,
                                                     scripting::utf8_view* const name) {
        if (name == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *name = {};
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        auto const* const scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        // Borrowed: the node owns the name, so the view lives until the node is renamed/destroyed.
        *name = {.data = scene_node->node_name.data(), .length = static_cast<std::uint32_t>(scene_node->node_name.size())};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_node_name(std::uint64_t const tree, scripting::node_handle const node,
                                                         scripting::utf8_view const name) {
        // A name is a non-empty UTF-8 byte run without a NUL, capped at the size of the copy that would
        // be made. Renaming only assigns node_name: name lookups walk the children, so nothing else has
        // to be refreshed.
        if (name.data == nullptr || name.length == 0 || name.length > 256u) {
            return scripting::script_status::invalid_argument;
        }
        std::string_view const text{name.data, name.length};
        if (text.find('\0') != std::string_view::npos) {
            return scripting::script_status::invalid_argument;
        }
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* const scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        scene_node->node_name.assign(text.data(), text.size());
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_flags(std::uint64_t const tree, scripting::node_handle const node,
                                                          std::uint32_t* const flags) {
        if (flags == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *flags = 0;
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* const scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        *flags = scene_node->flags;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_node_flags(std::uint64_t const tree, scripting::node_handle const node,
                                                          std::uint32_t const flags, std::uint32_t const mask) {
        auto* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* const scene_node = scene->find_node(to_entity(node));
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        scene_node->flags = (scene_node->flags & ~mask) | (flags & mask);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::try_spawn(std::uint64_t const scene, scripting::utf8_view asset,
                                                     scripting::transform_value const* value,
                                                     scripting::node_handle* node) { // NOLINT
        static_cast<void>(scene);
        if (asset.data == nullptr || asset.length == 0 || value == nullptr || node == nullptr || !is_valid_pose(*value)) {
            return scripting::script_status::invalid_argument;
        }
        // Spawn slots belong to the managed scene. The game creates and destroys those nodes through
        // the scene_tree API instead of asking the native project layer for a predeclared slot.
        return scripting::script_status::spawn_unavailable;
    }

    scripting::script_status script_scene::try_despawn(std::uint64_t const scene, scripting::node_handle node) {
        static_cast<void>(scene);
        static_cast<void>(node);
        return scripting::script_status::spawn_unavailable;
    }
} // namespace deren::app
