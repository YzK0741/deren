module deren.app.application:animation_state;

import deren.vstd;
import deren.app.scripting;
import deren.app.animation_buffers;
import deren.engine.primitive;
import deren.engine.animation;
import deren.scripting.managed_host;

namespace deren::app {
    // Each placement owns a controller, a playback clock and disjoint skin and morph ranges.
    // The frame thread updates controllers. Managed callbacks read snapshots and queue commands.
    struct animation_binding_state {
        struct animation_command {
            deren::app::animation_command_kind kind = deren::app::animation_command_kind::select;
            std::uint32_t index = 0;
            float value = 0.0F;
        };
        struct animation_player_entry {
            std::unique_ptr<deren::engine::animation::controller> player;
            // Packed node id of the placement the clips drive; a removal at or below it drops the
            // entry, because the controller keeps node addresses and a raw scene pointer.
            std::uint64_t owner_node = 0;
            std::string asset_id;
            std::vector<std::string> names;
            deren::scripting::animation_state state{};
            std::vector<animation_command> pending;
            animation_buffers::slice allocation{};
        };
        std::vector<animation_player_entry> players;
        animation_buffers buffers{engine::scene_skin_capacity, engine::scene_morph_capacity};
        std::mutex mutex;

        /** The entry whose placement node is @p owner, or nullptr. The caller holds mutex. */
        animation_player_entry* find_locked(std::uint64_t const owner) noexcept {
            if (owner == 0) {
                // "The scene's first player": what a caller that names no placement gets. The
                // per-placement entries stay addressable, so this is a convenience, not a rule.
                return players.empty() ? nullptr : &players.front();
            }
            for (animation_player_entry& entry : players) {
                if (entry.owner_node == owner) {
                    return &entry;
                }
            }
            return nullptr;
        }

        // The per-player snapshot every ABI animation query reads. The frame thread refreshes it once
        // per frame; a managed thread reads it under the same lock, so a query never sees a
        // half-built state. Callers must hold no lock when calling this.
        void publish_snapshot() {
            std::lock_guard const lock(mutex);
            for (animation_player_entry& entry : players) {
                deren::scripting::animation_state state{};
                if (entry.player != nullptr) {
                    auto const& player = *entry.player;
                    state.playable_count = static_cast<std::uint32_t>(player.playable_count());
                    state.current = static_cast<std::uint32_t>(player.current());
                    state.has_active = player.has_active() ? 1 : 0;
                    state.playing = player.is_playing() ? 1 : 0;
                    state.available = 1;
                    state.time = player.current_time();
                    state.duration = player.loop_duration();
                    state.speed = player.speed();
                }
                entry.state = state;
            }
        }

        void drop_players(std::span<std::uint64_t const> dropped) {
            std::vector<animation_buffers::slice> released;
            std::lock_guard const lock(mutex);
            std::erase_if(players, [&](animation_player_entry const& entry) {
                if (std::ranges::find(dropped, entry.owner_node) == dropped.end()) {
                    return false;
                }
                released.push_back(entry.allocation);
                return true;
            });
            for (auto const& allocation : released) {
                buffers.release(allocation);
            }
        }
    };
} // namespace deren::app
