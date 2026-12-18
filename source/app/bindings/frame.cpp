module;
#include <glm/glm.hpp>
module deren.app.application;

import :bindings;
import deren.vstd;
import deren.utility;
import deren.engine.runtime;
import deren.engine.scene_tree;
import deren.engine.gaussian_splatting.raster;
import deren.promise.gui;

namespace deren::app::bindings {
    namespace {
        void sync_gaussian_assets(managed_bind_context& context) {
            auto& runtime = *context.services.runtime;
            if (!context.assets.clouds.empty()) {
                runtime.clear_gaussian_assets();
                auto stage_clouds = [&](auto&& self, deren::engine::scene_tree::scene_node const& node,
                                        glm::mat4 const& parent_world) -> void {
                    if (!node.visible) {
                        return;
                    }
                    auto const world = parent_world * node.local_matrix();
                    if (auto const* cloud =
                            deren::engine::scene_tree::components().try_get<managed_cloud_binding>(node.node_id())) {
                        runtime.add_gaussian_asset(cloud->asset, world, cloud->stable_id);
                    }
                    for (auto const& child : node.children) {
                        self(self, child, world);
                    }
                };
                for (auto const& root : runtime.get_scene().roots) {
                    stage_clouds(stage_clouds, root, glm::mat4(1.0f));
                }
            }
        }
    } // namespace

    void finish_script_frame(managed_bind_context& context) {
        auto& runtime = *context.services.runtime;
        for (auto it = context.ui.windows.begin(); it != context.ui.windows.end();) {
            if (!it->second.submitted) {
                runtime.debug_gui().remove_panel(*it->second.panel);
                it = context.ui.windows.erase(it);
            } else {
                it->second.submitted = false;
                ++it;
            }
        }
        context.ui.panel = nullptr;
        context.ui.panel_open = false;
    }

    void prepare_frame(managed_bind_context& context) {
        sync_gaussian_assets(context);
        apply_environment_requests(context);
        apply_toon_requests(context);
        apply_camera_requests(context);
        ensure_default_environment(context);
    }
} // namespace deren::app::bindings
