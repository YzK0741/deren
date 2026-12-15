module deren.app.application;

import :bindings;
import deren.vstd;
import :animation_state;
import deren.app.scripting;
import deren.engine.animation;

namespace deren::app::bindings {
    // Run only after acquisition. Each controller writes the pose into the acquired frame slot.
    void update_animation(animation_binding_state& animation, float dt) {
        if (animation.players.empty()) {
            return;
        }
        struct pending_player {
            deren::engine::animation::controller* player;
            std::vector<animation_binding_state::animation_command> commands;
        };
        std::vector<pending_player> pending;
        {
            std::lock_guard const lock(animation.mutex);
            pending.reserve(animation.players.size());
            for (auto& entry : animation.players) {
                pending.push_back({entry.player.get(), std::move(entry.pending)});
                entry.pending.clear();
            }
        }
        for (pending_player& item : pending) {
            deren::engine::animation::controller& player = *item.player;
            for (animation_binding_state::animation_command const& command : item.commands) {
                switch (command.kind) {
                case deren::app::animation_command_kind::select:
                    player.select(command.index);
                    break;
                case deren::app::animation_command_kind::cross_fade:
                    player.cross_fade(command.index, command.value);
                    break;
                case deren::app::animation_command_kind::playing:
                    player.set_playing(command.value != 0.0F);
                    break;
                case deren::app::animation_command_kind::speed:
                    player.set_speed(command.value);
                    break;
                case deren::app::animation_command_kind::time:
                    player.set_time(command.value);
                    break;
                }
            }
            player.update(dt);
        }
        animation.publish_snapshot();
    }
} // namespace deren::app::bindings
