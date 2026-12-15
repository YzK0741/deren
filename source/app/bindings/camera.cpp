module;
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
module deren.app.application;

import :bindings;
import deren.vstd;
import deren.utility.shared;
import deren.app.scripting;
import deren.engine.runtime;
import deren.engine.math;
import deren.scripting.managed_host;

namespace deren::app::bindings {
    namespace {
        // Projection uses the unjittered camera and render extent, including capture overrides.
        auto query_viewport_size(void* opaque, std::uint32_t& width, std::uint32_t& height) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            auto const extent = context->services.runtime->query_frame_diagnostics().render;
            width = extent.width;
            height = extent.height;
            return width != 0 && height != 0;
        }

        auto query_project_point(void* opaque, float const world[3], float screen[3]) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || world == nullptr || screen == nullptr) {
                return false;
            }
            auto const& runtime = *context->services.runtime;
            auto const extent = runtime.query_frame_diagnostics().render;
            auto const camera = runtime.frame_camera();
            glm::vec4 const point{world[0], world[1], world[2], 1.0f};
            glm::vec4 const clip = camera.view_proj_unjittered * point;
            glm::vec4 const eye = camera.view * point;
            if (std::abs(clip.w) < 1.0e-6F) {
                return false;
            }
            // The projection already carries the y flip (see make_orbit_camera_ubo), so NDC -> pixel is the
            // plain scale with the origin at the TOP-left, the same convention input events arrive in.
            float const inverse_w = 1.0f / clip.w;
            screen[0] = (clip.x * inverse_w * 0.5f + 0.5f) * static_cast<float>(extent.width);
            screen[1] = (clip.y * inverse_w * 0.5f + 0.5f) * static_cast<float>(extent.height);
            screen[2] = -eye.z; // view-space depth; negative means the point is BEHIND the camera
            return true;
        }

        auto query_screen_ray(void* opaque, float x, float y, float origin[3], float direction[3]) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || origin == nullptr || direction == nullptr) {
                return false;
            }
            auto const& runtime = *context->services.runtime;
            auto const extent = runtime.query_frame_diagnostics().render;
            if (extent.width == 0 || extent.height == 0) {
                return false;
            }
            auto const camera = runtime.frame_camera();
            float const ndc_x = (x / static_cast<float>(extent.width)) * 2.0f - 1.0f;
            float const ndc_y = (y / static_cast<float>(extent.height)) * 2.0f - 1.0f;
            // Vulkan's 0..1 depth: z = 0 is the near plane, so the unprojected near point minus the eye IS the
            // direction. Solving it through the inverse matrix keeps the y flip and the jitter-free matrix in
            // one place instead of re-deriving the frustum here.
            glm::vec4 const near_point = glm::inverse(camera.view_proj_unjittered) * glm::vec4{ndc_x, ndc_y, 0.0f, 1.0f};
            if (std::abs(near_point.w) < 1.0e-6F) {
                return false;
            }
            glm::vec3 const eye = glm::vec3{camera.camera_pos};
            glm::vec3 const ray = glm::vec3{near_point} / near_point.w - eye;
            if (glm::dot(ray, ray) < 1.0e-12F) {
                return false;
            }
            glm::vec3 const unit = glm::normalize(ray);
            origin[0] = eye.x;
            origin[1] = eye.y;
            origin[2] = eye.z;
            direction[0] = unit.x;
            direction[1] = unit.y;
            direction[2] = unit.z;
            return true;
        }

        auto get_managed_camera(void* opaque, deren::scripting::camera_state* value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || value == nullptr) {
                return false;
            }
            auto const& camera = context->services.runtime->camera;
            value->yaw_degrees = glm::degrees(camera.yaw);
            value->pitch_degrees = glm::degrees(camera.pitch);
            value->distance = camera.distance;
            value->vertical_fov_degrees = camera.vertical_fov_degrees;
            value->target = {.x = camera.target.x, .y = camera.target.y, .z = camera.target.z};
            return true;
        }

        auto set_managed_camera(void* opaque, deren::scripting::camera_state const* value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || value == nullptr ||
                !std::isfinite(value->yaw_degrees) || !std::isfinite(value->pitch_degrees) || !std::isfinite(value->distance) ||
                value->distance <= 0.0F || !std::isfinite(value->target.x) || !std::isfinite(value->target.y) ||
                !std::isfinite(value->target.z) ||
                (value->vertical_fov_degrees != 0.0F &&
                 !(value->vertical_fov_degrees >= 5.0F && value->vertical_fov_degrees <= 150.0F))) {
                return false;
            }
            auto& camera = context->services.runtime->camera;
            camera.yaw = glm::radians(value->yaw_degrees);
            camera.pitch = glm::radians(value->pitch_degrees);
            camera.distance = value->distance;
            if (value->vertical_fov_degrees != 0.0F) {
                camera.vertical_fov_degrees = value->vertical_fov_degrees;
            }
            camera.target = glm::vec3(value->target.x, value->target.y, value->target.z);
            return true;
        }

        // The projection aspect: a bare float the frame-start camera setup reads, queued so it lands
        // with the other managed writes. 0 clears the override and restores the window's aspect.
        auto set_managed_scene_aspect(void* opaque, float aspect) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->camera.pending_aspect = aspect;
            return true;
        }
    } // namespace

    void apply_camera_requests(managed_bind_context& context) {
        // The projection aspect, for a game that shows the scene inside a sub-rectangle of the
        // window: the render covers the window, but the world is built for this aspect so the
        // stretched image looks right. Zero restores the window's own aspect.
        if (context.camera.pending_aspect.has_value()) {
            float const aspect = *context.camera.pending_aspect;
            context.camera.pending_aspect.reset();
            context.services.runtime->set_scene_aspect(aspect != 0.0F ? std::optional<float>{aspect} : std::nullopt);
            // A drag queues one request per frame; the engine call is cheap, the log line is not,
            // so only a value that differs from the last logged one is reported.
            if (context.camera.logged_aspect != aspect) {
                context.camera.logged_aspect = aspect;
                deren::utility::log("scene: projection aspect {} from managed code",
                                    aspect != 0.0F ? std::format("{:.4f}", aspect) : std::string{"follows the window"});
            }
        }
    }

    void bind_camera(managed_scene_host& host) {
        host.get_camera = get_managed_camera;
        host.set_camera = set_managed_camera;
        host.viewport_size = query_viewport_size;
        host.project_point = query_project_point;
        host.screen_ray = query_screen_ray;
        host.set_scene_aspect = set_managed_scene_aspect;
    }
} // namespace deren::app::bindings
