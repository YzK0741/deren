module;
#include <cmath>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
module deren.app.scripting:scene_values;

import deren.vstd;
import deren.utility;
import deren.scripting.managed_host;

namespace deren::app {
    namespace {
        float reduced_radians(float degrees) {
            double const reduced = std::remainder(static_cast<double>(degrees), 360.0);
            return static_cast<float>(reduced * 3.14159265358979323846 / 180.0);
        }
    } // namespace

    /** Marks a bind_asset() wrapper root and remembers the pipelines it may switch to. */
    struct pipeline_binding {
        utility::vessel::vector<std::string> pipelines;
        glm::vec3 bounds_center{};
        glm::vec3 bounds_half_extent{};
    };

    scripting::node_handle to_handle(utility::ecs::entity id) {
        if (!id.valid()) {
            return {};
        }
        return {.value = (static_cast<std::uint64_t>(id.generation) << 32) | id.index};
    }

    utility::ecs::entity to_entity(scripting::node_handle handle) {
        if (handle.value == 0) {
            return {};
        }
        utility::ecs::entity const id{static_cast<std::uint32_t>(handle.value), static_cast<std::uint32_t>(handle.value >> 32)};
        return id.valid() ? id : utility::ecs::entity{};
    }

    glm::mat4 to_local_matrix(scripting::transform_value const& value) {
        glm::mat4 local = glm::translate(glm::mat4(1.0f), glm::vec3{value.position.x, value.position.y, value.position.z});
        local = glm::rotate(local, reduced_radians(value.rotation_degrees.y), glm::vec3{0.0f, 1.0f, 0.0f});
        local = glm::rotate(local, reduced_radians(value.rotation_degrees.x), glm::vec3{1.0f, 0.0f, 0.0f});
        local = glm::rotate(local, reduced_radians(value.rotation_degrees.z), glm::vec3{0.0f, 0.0f, 1.0f});
        return glm::scale(local, glm::vec3{value.scale.x, value.scale.y, value.scale.z});
    }

    std::optional<scripting::transform_value> pose_from_matrix(glm::mat4 const& matrix) {
        glm::vec3 scale{1.0f, 1.0f, 1.0f};
        glm::vec3 translation{0.0f, 0.0f, 0.0f};
        glm::vec3 skew{0.0f, 0.0f, 0.0f};
        glm::vec4 perspective{0.0f, 0.0f, 0.0f, 1.0f};
        glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
        if (!glm::decompose(matrix, scale, orientation, translation, skew, perspective) || !std::isfinite(translation.x) ||
            !std::isfinite(translation.y) || !std::isfinite(translation.z) || !std::isfinite(scale.x) ||
            !std::isfinite(scale.y) || !std::isfinite(scale.z) || !std::isfinite(orientation.w) ||
            !std::isfinite(orientation.x) || !std::isfinite(orientation.y) || !std::isfinite(orientation.z) ||
            scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f) {
            return std::nullopt;
        }
        // Invert to_local_matrix's Y * X * Z product. At a pitch pole, fold roll into yaw.
        // GLM indexes by column first. Keep small cosine terms in double precision near the poles.
        auto const axes = glm::mat3_cast(glm::normalize(glm::dquat(orientation)));
        double const cos_pitch = std::sqrt(axes[2][0] * axes[2][0] + axes[2][2] * axes[2][2]);
        double const pitch = std::atan2(-axes[2][1], cos_pitch);
        double const yaw = cos_pitch > 1e-6 ? std::atan2(axes[2][0], axes[2][2]) : std::atan2(-axes[0][2], axes[0][0]);
        double const roll = cos_pitch > 1e-6 ? std::atan2(axes[0][1], axes[1][1]) : 0.0;
        glm::vec3 const rotation{glm::degrees(glm::dvec3{pitch, yaw, roll})};
        return scripting::transform_value{{.x = translation.x, .y = translation.y, .z = translation.z},
                                          {.x = rotation.x, .y = rotation.y, .z = rotation.z},
                                          {.x = scale.x, .y = scale.y, .z = scale.z}};
    }
} // namespace deren::app
