module;
#include <glm/glm.hpp>
module deren.app.application;

import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.engine.runtime;
import deren.utility;
import deren.utility.shared;
import deren.app.renderer;
import deren.engine.primitive;
import deren.engine.render_layout;
import deren.scripting.managed_host;

namespace deren::app::bindings {
    namespace {
        // Keep the latest validated request per slot. An empty path selects the procedural sky.
        // The frame loop performs uploads between frames.
        auto set_managed_environment_hdr(void* opaque, std::string_view path, std::uint32_t environment_slot)
            -> deren::scripting::script_status {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return deren::scripting::script_status::module_unavailable;
            }
            if (environment_slot >= deren::engine::render_layout::heap_environment_capacity) {
                return deren::scripting::script_status::invalid_argument;
            }
            std::filesystem::path request{std::string(path)};
            if (!request.empty()) {
                // relative paths resolve against the executable, like the reflective probe asset
                if (request.is_relative()) {
                    request = deren::utility::executable_directory() / request;
                }
                std::error_code ec;
                if (!std::filesystem::is_regular_file(request, ec) || ec) {
                    return deren::scripting::script_status::asset_not_found;
                }
            }
            context->environment.pending[environment_slot] = std::move(request);
            return deren::scripting::script_status::success;
        }

        // A calibration change invalidates TAA's accumulated history for the same reason an
        // environment switch does: the history was lit by the old rotation/strength.
        auto set_managed_environment(void* opaque, float rotation_degrees, float strength, std::int32_t background,
                                     float color_r, float color_g, float color_b, float blur) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_environment(rotation_degrees, strength, background,
                                                     glm::vec3(color_r, color_g, color_b), blur);
            if (context->services.renderer != nullptr) {
                context->services.renderer->reset_temporal_history();
            }
            return true;
        }

        auto set_managed_sun_intensity(void* opaque, float scale) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_sun_intensity(scale);
            return true;
        }

        // Lighting changes relight the previous frame's samples, so TAA's history goes the way of the
        // environment switch: forward to the runtime, then drop the accumulated history.
        auto set_managed_sun_direction(void* opaque, float x, float y, float z) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_sun_direction(glm::vec3(x, y, z));
            if (context->services.renderer != nullptr) {
                context->services.renderer->reset_temporal_history();
            }
            return true;
        }

        auto set_managed_area_light(void* opaque, float centre_x, float centre_y, float centre_z, float half, bool irradiance,
                                    float axis_x, float axis_y, float axis_z, float penumbra) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_area_light(glm::vec3(centre_x, centre_y, centre_z), half, irradiance,
                                                    glm::vec3(axis_x, axis_y, axis_z), penumbra);
            if (context->services.renderer != nullptr) {
                context->services.renderer->reset_temporal_history();
            }
            return true;
        }

        auto set_managed_point_lights(void* opaque, deren::scripting::point_light_desc const* lights, std::uint32_t count)
            -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            // The ABI record is deliberately flat; this is the only place that knows both shapes, so
            // the conversion and the finiteness check live together. A bad record fails the whole
            // call instead of leaving half a rig applied.
            deren::utility::vessel::array<deren::engine::punctual_light, deren::engine::max_punctual_lights> converted{};
            for (std::uint32_t index = 0; index < count; ++index) {
                auto const& record = lights[index];
                if (!std::isfinite(record.position[0]) || !std::isfinite(record.position[1]) ||
                    !std::isfinite(record.position[2]) || !std::isfinite(record.direction[0]) ||
                    !std::isfinite(record.direction[1]) || !std::isfinite(record.direction[2]) ||
                    !std::isfinite(record.colour[0]) || !std::isfinite(record.colour[1]) || !std::isfinite(record.colour[2]) ||
                    !std::isfinite(record.intensity) || !std::isfinite(record.range) || record.range <= 0.0F ||
                    !std::isfinite(record.outer_cos) || !std::isfinite(record.inner_cos) || !std::isfinite(record.npr_mode) ||
                    !std::isfinite(record.npr_data[0]) || !std::isfinite(record.npr_data[1]) ||
                    !std::isfinite(record.npr_data[2]) || !std::isfinite(record.npr_data[3])) {
                    return false;
                }
                glm::vec3 const direction{record.direction[0], record.direction[1], record.direction[2]};
                if (record.spot != 0 && glm::dot(direction, direction) <= 1e-12F) {
                    return false;
                }
                auto& light = converted[index];
                light.position = glm::vec3{record.position[0], record.position[1], record.position[2]};
                light.range = record.range;
                light.color = glm::vec3{record.colour[0], record.colour[1], record.colour[2]};
                light.intensity = record.intensity;
                light.spot = record.spot != 0;
                light.spot_direction = light.spot ? glm::normalize(direction) : direction;
                light.spot_outer_cos = record.outer_cos;
                if (record.has_inner_cos != 0) {
                    light.spot_inner_cos = record.inner_cos;
                }
                light.npr_mode = record.npr_mode;
                light.npr_data = glm::vec4{record.npr_data[0], record.npr_data[1], record.npr_data[2], record.npr_data[3]};
            }
            context->services.runtime->set_point_lights(std::span<deren::engine::punctual_light const>{converted.data(), count});
            return true;
        }

        auto set_managed_clustered_lights(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_clustered_lights(enabled);
            return true;
        }

        auto set_managed_shadow_enabled(void* opaque, bool enabled) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_shadow_enabled(enabled);
            return true;
        }
    } // namespace

    void bind_lighting(managed_scene_host& host) {
        host.set_environment_hdr = set_managed_environment_hdr;
        host.set_environment = set_managed_environment;
        host.set_sun_intensity = set_managed_sun_intensity;
        host.set_sun_direction = set_managed_sun_direction;
        host.set_area_light = set_managed_area_light;
        host.set_point_lights = set_managed_point_lights;
        host.set_clustered_lights = set_managed_clustered_lights;
        host.set_shadow_enabled = set_managed_shadow_enabled;
    }
} // namespace deren::app::bindings
