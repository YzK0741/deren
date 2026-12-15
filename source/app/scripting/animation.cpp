module deren.app.scripting;

import deren.vstd;

namespace deren::app {
    // ---- ABI 35/46: THE ANIMATION PLAYERS ----
    //
    // A placement of an animated asset owns its own player (the host samples the clip, writes the
    // skin matrices, uploads the morph deltas); these entries only read that player's published
    // snapshot and queue one command for the frame that runs before the next image. ABI 46 addresses
    // the player by the PLACEMENT node, so a managed game can drive two characters of the same asset
    // separately. A node that owns no animated placement (a plain mesh, or a placement whose buffers
    // were full) answers scene_not_found, which is the "this node has no player" answer; a tree the
    // managed side does not own answers the same way.
    script_scene* script_scene::animation_host(std::uint64_t const tree) {
        if (tree == 0) {
            // A managed caller that does not know its scene handle (a static API call from a game
            // that never created a tree) asks for "the scene that owns the players": the starting
            // scene, else the newest one - the same answer the tree-less ABI 36 entries gave.
            script_scene* const owner = current_owner();
            return owner != nullptr && owner->host.animation_state != nullptr ? owner : nullptr;
        }
        managed_tree* const entry = find_managed_tree_entry(tree);
        if (entry == nullptr || !entry->active || entry->owner == nullptr) {
            return nullptr;
        }
        if (entry->owner->host.animation_state == nullptr) {
            return nullptr;
        }
        return entry->owner;
    }

    scripting::script_status script_scene::get_animation_state(std::uint64_t const tree, scripting::node_handle const node,
                                                               scripting::animation_state* const value) {
        if (value == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        *value = {};
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_state(scene->host.context, node, *value) ? scripting::script_status::success
                                                                              : scripting::script_status::scene_not_found;
    }

    scripting::script_status script_scene::animation_playable_count(std::uint64_t const tree, scripting::node_handle const node,
                                                                    std::uint32_t* const count) {
        if (count == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        *count = 0;
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        scripting::animation_state state{};
        if (!scene->host.animation_state(scene->host.context, node, state)) {
            return scripting::script_status::scene_not_found;
        }
        *count = state.playable_count;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::animation_playable_name(std::uint64_t const tree, scripting::node_handle const node,
                                                                   std::uint32_t const index,
                                                                   scripting::utf8_view* const name) {
        if (name == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        *name = {};
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_playable_name == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        std::string_view borrowed{};
        if (!scene->host.animation_playable_name(scene->host.context, node, index, borrowed)) {
            return scripting::script_status::invalid_argument;
        }
        // The player keeps the storage; this view only lives until the player is rebuilt.
        *name = {.data = borrowed.data(), .length = static_cast<std::uint32_t>(borrowed.size())};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::animation_select(std::uint64_t const tree, scripting::node_handle const node,
                                                            std::uint32_t const index) {
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_command == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_command(scene->host.context, node, animation_command_kind::select, index, 0.0F)
                   ? scripting::script_status::success
                   : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::animation_cross_fade(std::uint64_t const tree, scripting::node_handle const node,
                                                                std::uint32_t const index, float const seconds) {
        if (node.value == 0 || !std::isfinite(seconds) || seconds < 0.0f) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_command == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_command(scene->host.context, node, animation_command_kind::cross_fade, index, seconds)
                   ? scripting::script_status::success
                   : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::animation_set_playing(std::uint64_t const tree, scripting::node_handle const node,
                                                                 std::uint8_t const playing) {
        if (playing > 1) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_command == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_command(scene->host.context, node, animation_command_kind::playing, 0,
                                             playing != 0 ? 1.0F : 0.0F)
                   ? scripting::script_status::success
                   : scripting::script_status::scene_not_found;
    }

    scripting::script_status script_scene::animation_set_speed(std::uint64_t const tree, scripting::node_handle const node,
                                                               float const speed) {
        // NaN would slip past a plain comparison and poison the clock; a negative rate would play the
        // clip backwards, which the player does not implement, so both are refused rather than clamped.
        if (!std::isfinite(speed) || speed < 0.0F) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_command == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_command(scene->host.context, node, animation_command_kind::speed, 0, speed)
                   ? scripting::script_status::success
                   : scripting::script_status::invalid_argument;
    }

    scripting::script_status script_scene::animation_set_time(std::uint64_t const tree, scripting::node_handle const node,
                                                              float const seconds) {
        if (!std::isfinite(seconds)) {
            return scripting::script_status::invalid_argument;
        }
        if (node.value == 0) {
            return scripting::script_status::invalid_argument;
        }
        script_scene* const scene = animation_host(tree);
        if (scene == nullptr || scene->host.animation_command == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        return scene->host.animation_command(scene->host.context, node, animation_command_kind::time, 0, seconds)
                   ? scripting::script_status::success
                   : scripting::script_status::invalid_argument;
    }
} // namespace deren::app
