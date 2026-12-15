module;
#include <glm/glm.hpp>
module deren.app.application;

import :animation_state;
import :bindings;
import deren.vstd;
import deren.utility;
import deren.utility.shared;
import deren.app.animation_buffers;
import deren.app.scripting;
import deren.app.toon;
import deren.engine.animation;
import deren.engine.gaussian_splatting;
import deren.engine.gaussian_splatting.raster;
import deren.engine.primitive;
import deren.engine.runtime;
import deren.engine.scene_tree;
import deren.gltf_loader;
import deren.promise.rhi;
import deren.scripting.managed_host;

namespace deren::app::bindings {
    namespace {
        using scene_node = engine::scene_tree::scene_node;

        std::uint64_t packed_id(scene_node const& node) {
            return (static_cast<std::uint64_t>(node.node_id().generation) << 32) | node.node_id().index;
        }

        // Each placement shares the library asset's static tables and owns a distinct instance ID.
        bool bind_cloud(managed_bind_context& context, scene_node& parent, std::string_view asset_id,
                        managed_asset_source const& source) {
            auto& runtime = *context.services.runtime;
            std::shared_ptr<deren::engine::gaussian_splatting::raster_asset const> uploaded;
            for (auto const& [id, cloud] : context.assets.clouds) {
                if (id == asset_id) {
                    uploaded = cloud;
                    break;
                }
            }
            if (uploaded == nullptr) {
                auto created = runtime.create_gaussian_asset(*source.cloud);
                if (!created) {
                    deren::utility::error("gaussian: the host refused to upload '{}' (error {})", asset_id,
                                          static_cast<std::int32_t>(created.error().code));
                    return false;
                }
                uploaded = *created;
                context.assets.clouds.emplace_back(std::string{asset_id}, uploaded);
                deren::utility::log("gaussian: '{}' uploaded - {} splats, SH degree {}", asset_id,
                                    uploaded->source().particles.size(), uploaded->source().sh_degree);
            }
            // Tie the placement to the ECS node so undo/delete cannot leave a ghost cloud.
            if (!deren::engine::scene_tree::components().try_emplace<managed_cloud_binding>(
                    parent.node_id(), managed_cloud_binding{uploaded, context.assets.next_cloud_id++})) {
                return false;
            }
            runtime.scene_changed();
            return true;
        }

        // Initialize before frame acquisition. Each placement has an independent playback clock and pose.
        void bind_animation(managed_bind_context& context, scene_node const& parent, std::string_view asset_id,
                            managed_asset_source const& source, glm::vec3 const& import_shift, std::uint64_t import_instance) {
            auto& runtime = *context.services.runtime;
            deren::engine::animation::backend const backend{
                .scene = &runtime.get_scene(),
                .morph_scratch_active = [&runtime]() { return static_cast<float*>(runtime.morph_scratch()); },
                .set_skin_matrices_active = [&runtime](std::span<glm::mat4 const> matrices,
                                                       std::uint32_t base) { runtime.set_skin_matrices_at(matrices, base); },
                .morph_scratch_slot =
                    [&runtime](std::uint32_t slot) { return static_cast<float*>(runtime.morph_scratch(slot)); },
                .set_skin_matrices_slot = [&runtime](std::span<glm::mat4 const> matrices,
                                                     std::uint32_t slot) { runtime.set_skin_matrices(matrices, slot); },
                .scene_changed = [&runtime]() { runtime.scene_changed(); },
                .run_tasks = [&runtime](std::span<std::function<void()>> tasks) { runtime.run_tasks(tasks); },
                .task_worker_count = [&runtime]() { return runtime.task_pool_threads(); },
            };
            auto const make_player = [&](std::uint32_t const block, std::uint32_t const morph) {
                auto candidate = std::make_unique<deren::engine::animation::controller>();
                candidate->init(*source.scenes, backend, import_shift, import_instance, block, morph);
                return candidate;
            };
            // Controller initialization determines the range sizes and stamps the mesh offsets.
            auto& animation = context.animation;
            auto const provisional = animation.buffers.provisional_base();
            auto player = make_player(provisional.skin, provisional.morph);
            auto const allocation = animation.buffers.allocate(player->skin_block_count(), player->morph_float_count());
            if (!allocation) {
                // No slice: take back whatever the provisional player stamped, so the meshes use
                // the identity block and the rest pose instead of reading another character's
                // joints (the exploded meshes a full skin buffer used to produce).
                player->detach_buffers();
                deren::utility::log("animation: '{}' has {} clip(s), but the animation buffers cannot fit it "
                                    "(skin cursor {} of {}) - the asset stays static",
                                    asset_id, source.scenes->animations.size(), provisional.skin,
                                    deren::engine::scene_skin_capacity);
            } else {
                if (allocation->base != provisional) {
                    // Rebuild the controller to stamp the recycled offsets into the meshes.
                    player = make_player(allocation->base.skin, allocation->base.morph);
                }
                animation_binding_state::animation_player_entry entry{};
                entry.player = std::move(player);

                entry.owner_node = packed_id(parent);
                entry.asset_id = std::string{asset_id};
                entry.allocation = *allocation;
                for (std::size_t index = 0; index < entry.player->playable_count(); ++index) {
                    entry.names.emplace_back(entry.player->playable_name(index));
                }
                std::string names;
                for (auto const& name : entry.names) {
                    if (!names.empty()) {
                        names += ", ";
                    }
                    names += '\'';
                    names += name;
                    names += '\'';
                }
                deren::utility::log("animation: '{}' placement {:#x} now drives {} clip(s) [{}], skin block {}", asset_id,
                                    entry.owner_node, entry.player->playable_count(), names, allocation->base.skin);
                {
                    std::lock_guard const lock{animation.mutex};
                    animation.players.push_back(std::move(entry));
                }
                animation.publish_snapshot();
            }
        }

        bool bind_model(managed_bind_context& context, scene_node& parent, std::string_view asset_id,
                        managed_asset_source const& source) {
            auto& runtime = *context.services.runtime;
            if (source.scenes == nullptr || source.materials.empty()) {
                return false;
            }
            deren::gltf::scene_node_iterator const node_first = source.scenes->nodes_begin();
            deren::gltf::scene_node_iterator const node_last;
            deren::gltf::drawable_iterator const drawable_first(*source.scenes, source.materials);
            deren::gltf::drawable_iterator const drawable_last;
            glm::vec3 const import_shift{source.import_shift[0], source.import_shift[1], source.import_shift[2]};
            // THE TOON MATERIAL LOOKUP, installed for the duration of this import. The runtime asks it,
            // by material name, for the maps and colours a `.toon.tsv` declares - the application layer
            // is the only layer that has read that file. A model without a sidecar gets the empty lookup,
            // which the import reads as "no lane is switched on" rather than as a block of white.
            if (source.toon != nullptr) {
                runtime.set_toon_lookup(deren::engine::runtime::toon_lookup{
                    .parent = const_cast<deren::app::detail::toon_lookup_state*>(source.toon),
                    .texture = deren::app::detail::toon_texture_callback,
                    .colour = deren::app::detail::toon_colour_callback,
                    .scalar = deren::app::detail::toon_scalar_callback});
            } else {
                runtime.set_toon_lookup(deren::engine::runtime::toon_lookup{});
            }
            deren::engine::scene_import_result const result =
                runtime.import_scene(node_first, node_last, drawable_first, drawable_last, import_shift, false, 0u, &parent);
            if (result.primitive_count == 0) {
                return false;
            }

            if (!source.scenes->animations.empty()) {
                bind_animation(context, parent, asset_id, source, import_shift, result.import_instance);
            }
            // Expand the shadow fit only when the new placement exceeds the previous bounds.
            if (source.scene_radius > context.assets.shadow_scene_radius) {
                context.assets.shadow_scene_radius = source.scene_radius;
                glm::vec3 const shadow_center{source.scene_center[0], source.scene_center[1], source.scene_center[2]};
                runtime.enable_shadows(shadow_center, source.scene_radius);
            }
            // The manifest's default pipeline takes effect at bind, so the asset looks as authored
            // from the first frame instead of after the script's first update.
            if (!source.default_pipeline.empty() && source.default_pipeline != "pbr" &&
                !apply_pipeline_to_subtree(runtime, context.materials.pipeline_bases, parent, source.default_pipeline)) {
                return false;
            }
            runtime.scene_changed();
            return true;
        }

        bool bind_managed_asset(void* opaque, scene_node& parent, std::string_view asset_id,
                                managed_asset_source const& source) {
            auto& context = *static_cast<managed_bind_context*>(opaque);
            auto& runtime = *context.services.runtime;
            // Live imports may grow GPU tables used by older frames. This wait is per import, not per frame.
            if (!context.starting) {
                runtime.rhi_face().wait_idle();
                // A structural edit can move the node containers every controller addresses, so the
                // existing players re-resolve their targets instead of being dropped: a second
                // character imported live must not stop the first one's animation.
                for (animation_binding_state::animation_player_entry& entry : context.animation.players) {
                    if (entry.player != nullptr) {
                        entry.player->rebind();
                    }
                }
            }

            if (source.cloud != nullptr) {
                return bind_cloud(context, parent, asset_id, source);
            }
            return bind_model(context, parent, asset_id, source);
        }

        bool contains_node(scene_node const& node, std::uint64_t id) {
            if (packed_id(node) == id) {
                return true;
            }
            for (auto const& child : node.children) {
                if (contains_node(child, id)) {
                    return true;
                }
            }
            return false;
        }

        void before_remove(void* opaque, scripting::node_handle node) {
            auto& context = *static_cast<managed_bind_context*>(opaque);
            // Invalidate players that reference the removed node, leaving unrelated placements running.
            std::vector<std::uint64_t> dropped;
            {
                std::lock_guard const lock(context.animation.mutex);
                for (auto const& entry : context.animation.players) {
                    if (entry.owner_node == node.value) {
                        dropped.push_back(entry.owner_node);
                        continue;
                    }
                    for (auto const& root : context.services.runtime->get_scene().roots) {
                        if (packed_id(root) == entry.owner_node && contains_node(root, node.value)) {
                            dropped.push_back(entry.owner_node);
                            break;
                        }
                    }
                }
            }
            if (!dropped.empty()) {
                // The players write GPU-visible buffers, so no frame may be in flight while
                // they die. Before the runtime starts no frame exists yet, so only then can
                // the idle wait be skipped - the players must still be dropped either way,
                // because they cache node pointers of the subtree that is going away.
                if (!context.starting) {
                    context.services.runtime->rhi_face().wait_idle();
                }
                context.animation.drop_players(dropped);
                context.animation.publish_snapshot();
            }
            // A removed leaf must not survive in the next frame's cached BVH.
            context.services.runtime->scene_changed();
        }
    } // namespace

    managed_asset_binder make_asset_binder(managed_bind_context& context) {
        return {.context = &context, .bind = bind_managed_asset, .before_remove = before_remove};
    }
} // namespace deren::app::bindings
