module;
#include <cmath>
#include <limits>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import deren.utility;
import deren.engine.scene_tree;

namespace deren::app {
    namespace {
        struct rotation_quaternion {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            double w = 1.0;
        };

        constexpr rotation_quaternion rotation_identity{0.0, 0.0, 0.0, 1.0};
        constexpr double local_rotation_tolerance_degrees = 0.001;
        constexpr double world_rotation_tolerance_degrees = 0.005;
        constexpr double noop_rotation_tolerance_degrees = 1.0e-5;
        constexpr double matrix_orthogonality_tolerance = 1.0e-4;
        constexpr double pose_linear_tolerance = 1.0e-4;

        rotation_quaternion conjugate(rotation_quaternion const& q) {
            return {-q.x, -q.y, -q.z, q.w};
        }

        rotation_quaternion multiply(rotation_quaternion const& a, rotation_quaternion const& b) {
            return {
                a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
        }

        bool normalize(rotation_quaternion const& q, rotation_quaternion& out) {
            if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
                return false;
            }
            double const magnitude = std::max(std::max(std::abs(q.x), std::abs(q.y)),
                                              std::max(std::abs(q.z), std::abs(q.w)));
            if (magnitude == 0.0 || !std::isfinite(magnitude)) {
                return false;
            }
            double const x = q.x / magnitude;
            double const y = q.y / magnitude;
            double const z = q.z / magnitude;
            double const w = q.w / magnitude;
            double const length = std::sqrt(x * x + y * y + z * z + w * w);
            if (!std::isfinite(length) || length == 0.0) {
                return false;
            }
            out = {x / length, y / length, z / length, w / length};
            return true;
        }

        rotation_quaternion from_euler_degrees(double x_degrees, double y_degrees, double z_degrees) {
            double const half_x = std::remainder(x_degrees, 360.0) * 0.5 * 3.14159265358979323846 / 180.0;
            double const half_y = std::remainder(y_degrees, 360.0) * 0.5 * 3.14159265358979323846 / 180.0;
            double const half_z = std::remainder(z_degrees, 360.0) * 0.5 * 3.14159265358979323846 / 180.0;
            rotation_quaternion const qx{std::sin(half_x), 0.0, 0.0, std::cos(half_x)};
            rotation_quaternion const qy{0.0, std::sin(half_y), 0.0, std::cos(half_y)};
            rotation_quaternion const qz{0.0, 0.0, std::sin(half_z), std::cos(half_z)};
            return multiply(multiply(qy, qx), qz);
        }

        rotation_quaternion from_euler_degrees(scripting::vector_3 const& degrees) {
            return from_euler_degrees(degrees.x, degrees.y, degrees.z);
        }

        void to_euler_degrees(rotation_quaternion q, float& x_degrees, float& y_degrees, float& z_degrees) {
            rotation_quaternion unit = rotation_identity;
            normalize(q, unit);
            double const a = unit.x;
            double const b = unit.y;
            double const c = unit.z;
            double const d = unit.w;
            double const pitch_sin = 2.0 * (d * a - b * c);
            double const yaw_sin = 2.0 * (a * c + d * b);
            double const yaw_cos = d * d + c * c - a * a - b * b;
            double const pitch_cos = std::sqrt(yaw_sin * yaw_sin + yaw_cos * yaw_cos);
            double const pitch = std::atan2(pitch_sin, pitch_cos);
            double yaw;
            double roll;
            if (pitch_cos > 1.0e-6) {
                yaw = std::atan2(yaw_sin, yaw_cos);
                roll = std::atan2(2.0 * (a * b + d * c), d * d + b * b - a * a - c * c);
            } else {
                yaw = std::atan2(2.0 * (d * b - a * c), d * d + a * a - b * b - c * c);
                roll = 0.0;
            }
            double const radians_to_degrees = 180.0 / 3.14159265358979323846;
            x_degrees = static_cast<float>(pitch * radians_to_degrees);
            y_degrees = static_cast<float>(yaw * radians_to_degrees);
            z_degrees = static_cast<float>(roll * radians_to_degrees);
        }

        double rotation_angle_error_degrees(rotation_quaternion const& a, rotation_quaternion const& b) {
            rotation_quaternion ua;
            rotation_quaternion ub;
            if (!normalize(a, ua) || !normalize(b, ub)) {
                return std::numeric_limits<double>::infinity();
            }
            rotation_quaternion const delta = multiply(conjugate(ua), ub);
            double const sine = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
            return 2.0 * std::atan2(sine, std::abs(delta.w)) * 180.0 / 3.14159265358979323846;
        }

        bool finite_matrix(glm::mat4 const& matrix) {
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) {
                    if (!std::isfinite(matrix[column][row])) {
                        return false;
                    }
                }
            }
            return true;
        }

        void clear_rotation(float* output) {
            for (int index = 0; index < 4; ++index) {
                output[index] = 0.0F;
            }
        }

        bool write_rotation(rotation_quaternion q, float output[4]) {
            rotation_quaternion unit;
            if (!normalize(q, unit)) {
                return false;
            }
            output[0] = static_cast<float>(unit.x);
            output[1] = static_cast<float>(unit.y);
            output[2] = static_cast<float>(unit.z);
            output[3] = static_cast<float>(unit.w);
            return std::isfinite(output[0]) && std::isfinite(output[1]) && std::isfinite(output[2]) &&
                   std::isfinite(output[3]);
        }

        bool input_rotation(float const* input, rotation_quaternion& out) {
            if (input == nullptr) {
                return false;
            }
            return normalize(rotation_quaternion{input[0], input[1], input[2], input[3]}, out);
        }

        bool pose_linear_matches(scripting::transform_value const& pose, glm::mat4 const& local) {
            if (!std::isfinite(pose.position.x) || !std::isfinite(pose.position.y) ||
                !std::isfinite(pose.position.z) || !std::isfinite(pose.rotation_degrees.x) ||
                !std::isfinite(pose.rotation_degrees.y) || !std::isfinite(pose.rotation_degrees.z) ||
                !std::isfinite(pose.scale.x) || !std::isfinite(pose.scale.y) || !std::isfinite(pose.scale.z) ||
                pose.scale.x == 0.0F || pose.scale.y == 0.0F || pose.scale.z == 0.0F) {
                return false;
            }
            glm::mat4 const expected = to_local_matrix(pose);
            glm::dvec3 expected_rows[3];
            glm::dvec3 actual_rows[3];
            double expected_lengths[3];
            double actual_lengths[3];
            for (int axis = 0; axis < 3; ++axis) {
                expected_rows[axis] = {expected[axis][0], expected[axis][1], expected[axis][2]};
                actual_rows[axis] = {local[axis][0], local[axis][1], local[axis][2]};
                expected_lengths[axis] = glm::length(expected_rows[axis]);
                actual_lengths[axis] = glm::length(actual_rows[axis]);
                if (!std::isfinite(expected_lengths[axis]) || !std::isfinite(actual_lengths[axis]) ||
                    expected_lengths[axis] == 0.0 || actual_lengths[axis] == 0.0) {
                    return false;
                }
                expected_rows[axis] /= expected_lengths[axis];
                actual_rows[axis] /= actual_lengths[axis];
            }
            for (int axis = 0; axis < 3; ++axis) {
                for (int other = axis + 1; other < 3; ++other) {
                    if (std::abs(glm::dot(actual_rows[axis], actual_rows[other])) > matrix_orthogonality_tolerance ||
                        std::abs(glm::dot(expected_rows[axis], expected_rows[other])) > matrix_orthogonality_tolerance) {
                        return false;
                    }
                }
            }
            for (int axis = 0; axis < 3; ++axis) {
                double const row_magnitude = std::max(expected_lengths[axis], actual_lengths[axis]);
                double tolerance = pose_linear_tolerance * row_magnitude;
                if (tolerance < static_cast<double>(std::numeric_limits<float>::denorm_min())) {
                    tolerance = static_cast<double>(std::numeric_limits<float>::denorm_min());
                }
                for (int component = 0; component < 3; ++component) {
                    double const difference =
                        std::abs(expected_rows[axis][component] * expected_lengths[axis] -
                                 actual_rows[axis][component] * actual_lengths[axis]);
                    if (!std::isfinite(difference) || difference > tolerance) {
                        return false;
                    }
                }
            }
            return true;
        }

        bool quaternion_from_matrix(glm::mat4 const& local, rotation_quaternion& out) {
            if (!finite_matrix(local)) {
                return false;
            }
            glm::dvec3 rows[3];
            double scale[3];
            double determinant_rows[3][3];
            for (int axis = 0; axis < 3; ++axis) {
                rows[axis] = {local[axis][0], local[axis][1], local[axis][2]};
                scale[axis] = glm::length(rows[axis]);
                if (!std::isfinite(scale[axis]) || scale[axis] == 0.0) {
                    return false;
                }
                rows[axis] /= scale[axis];
                determinant_rows[axis][0] = rows[axis].x;
                determinant_rows[axis][1] = rows[axis].y;
                determinant_rows[axis][2] = rows[axis].z;
            }
            for (int first = 0; first < 3; ++first) {
                for (int second = first + 1; second < 3; ++second) {
                    if (std::abs(glm::dot(rows[first], rows[second])) > matrix_orthogonality_tolerance) {
                        return false;
                    }
                }
            }
            double const determinant =
                determinant_rows[0][0] * (determinant_rows[1][1] * determinant_rows[2][2] -
                                           determinant_rows[1][2] * determinant_rows[2][1]) -
                determinant_rows[0][1] * (determinant_rows[1][0] * determinant_rows[2][2] -
                                           determinant_rows[1][2] * determinant_rows[2][0]) +
                determinant_rows[0][2] * (determinant_rows[1][0] * determinant_rows[2][1] -
                                           determinant_rows[1][1] * determinant_rows[2][0]);
            if (!std::isfinite(determinant) || determinant == 0.0) {
                return false;
            }
            if (determinant < 0.0) {
                int mirror_axis = 0;
                for (int axis = 1; axis < 3; ++axis) {
                    if (scale[axis] > scale[mirror_axis]) {
                        mirror_axis = axis;
                    }
                }
                rows[mirror_axis] = -rows[mirror_axis];
            }
            // rows[] are the C# row-vector rotation rows, which are the columns of the
            // equivalent GLM column-vector rotation matrix. Let GLM extract and re-check it.
            glm::dmat3 const rotation_matrix{rows[0], rows[1], rows[2]};
            glm::dquat const glm_rotation = glm::quat_cast(rotation_matrix);
            rotation_quaternion q{glm_rotation.x, glm_rotation.y, glm_rotation.z, glm_rotation.w};
            rotation_quaternion unit;
            if (!normalize(q, unit)) {
                return false;
            }
            glm::dmat3 const rebuilt = glm::mat3_cast(glm::dquat(unit.w, unit.x, unit.y, unit.z));
            for (int axis = 0; axis < 3; ++axis) {
                if (glm::length(rebuilt[axis] - rows[axis]) > 1.0e-4) {
                    return false;
                }
            }
            out = unit;
            return true;
        }
    } // namespace

    scripting::script_status script_scene::resolve_local_rotation(engine::scene_tree::scene const* scene,
                                                                   utility::ecs::entity id, float rotation[4]) {
        clear_rotation(rotation);
        if (scene == nullptr || !id.valid()) {
            return scripting::script_status::invalid_node;
        }
        auto const* const scene_node = scene->find_node(id);
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        if (auto const* const placement_value = engine::scene_tree::components().try_get<placement>(id)) {
            if (!pose_linear_matches(placement_value->transform, scene_node->local)) {
                return scripting::script_status::invalid_argument;
            }
            rotation_quaternion q = from_euler_degrees(placement_value->transform.rotation_degrees);
            rotation_quaternion unit;
            if (!normalize(q, unit) || !write_rotation(unit, rotation)) {
                return scripting::script_status::invalid_argument;
            }
            return scripting::script_status::success;
        }
        rotation_quaternion q;
        if (!quaternion_from_matrix(scene_node->local, q) || !write_rotation(q, rotation)) {
            return scripting::script_status::invalid_argument;
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::resolve_world_rotation(engine::scene_tree::scene const* scene,
                                                                   utility::ecs::entity id, float rotation[4]) {
        clear_rotation(rotation);
        if (scene == nullptr || !id.valid()) {
            return scripting::script_status::invalid_node;
        }
        rotation_quaternion world = rotation_identity;
        utility::ecs::entity current = id;
        while (current.valid()) {
            float local_float[4]{};
            auto const status = resolve_local_rotation(scene, current, local_float);
            if (status != scripting::script_status::success) {
                return status;
            }
            rotation_quaternion local{local_float[0], local_float[1], local_float[2], local_float[3]};
            rotation_quaternion unit_local;
            rotation_quaternion composed;
            rotation_quaternion unit_composed;
            if (!normalize(local, unit_local) || !normalize(multiply(unit_local, world), composed) ||
                !normalize(composed, unit_composed)) {
                return scripting::script_status::invalid_argument;
            }
            world = unit_composed;
            utility::ecs::entity parent{};
            if (!scene->find_parent(current, parent)) {
                return scripting::script_status::invalid_node;
            }
            current = parent;
        }
        if (!write_rotation(world, rotation)) {
            return scripting::script_status::invalid_argument;
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_local_rotation(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   float* const rotation) {
        if (rotation == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        clear_rotation(rotation);
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        float value[4]{};
        auto const status = resolve_local_rotation(scene, to_entity(node), value);
        if (status != scripting::script_status::success) {
            return status;
        }
        for (int index = 0; index < 4; ++index) {
            rotation[index] = value[index];
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_world_rotation(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   float* const rotation) {
        if (rotation == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        clear_rotation(rotation);
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        float value[4]{};
        auto const status = resolve_world_rotation(scene, to_entity(node), value);
        if (status != scripting::script_status::success) {
            return status;
        }
        for (int index = 0; index < 4; ++index) {
            rotation[index] = value[index];
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::assign_node_rotation(std::uint64_t const tree,
                                                                scripting::node_handle const node,
                                                                float const* const rotation, bool const world_space) {
        if (rotation == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        rotation_quaternion requested;
        if (!input_rotation(rotation, requested)) {
            return scripting::script_status::invalid_argument;
        }
        auto* entry = find_managed_tree_entry(tree);
        if (entry == nullptr || entry->value == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* scene = entry->value;
        auto const id = to_entity(node);
        auto* const scene_node = scene->find_node(id);
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto* const placement_value = engine::scene_tree::components().try_get<placement>(id);
        if (placement_value == nullptr) {
            return scripting::script_status::invalid_node;
        }
        float current_local_float[4]{};
        auto status = resolve_local_rotation(scene, id, current_local_float);
        if (status != scripting::script_status::success) {
            return status;
        }
        rotation_quaternion current_local{current_local_float[0], current_local_float[1],
                                          current_local_float[2], current_local_float[3]};
        rotation_quaternion parent_world = rotation_identity;
        rotation_quaternion desired_local = requested;
        if (world_space) {
            utility::ecs::entity parent{};
            if (!scene->find_parent(id, parent)) {
                return scripting::script_status::invalid_node;
            }
            if (parent.valid()) {
                float parent_float[4]{};
                status = resolve_world_rotation(scene, parent, parent_float);
                if (status != scripting::script_status::success) {
                    return status;
                }
                if (!normalize(rotation_quaternion{parent_float[0], parent_float[1], parent_float[2],
                                                   parent_float[3]},
                               parent_world) ||
                    !normalize(multiply(conjugate(parent_world), requested), desired_local)) {
                    return scripting::script_status::invalid_argument;
                }
            }
        }
        if (rotation_angle_error_degrees(current_local, desired_local) <= noop_rotation_tolerance_degrees) {
            return scripting::script_status::success;
        }
        float euler_x;
        float euler_y;
        float euler_z;
        to_euler_degrees(desired_local, euler_x, euler_y, euler_z);
        if (!std::isfinite(euler_x) || !std::isfinite(euler_y) || !std::isfinite(euler_z)) {
            return scripting::script_status::invalid_argument;
        }
        rotation_quaternion stored;
        if (!normalize(from_euler_degrees(euler_x, euler_y, euler_z), stored) ||
            rotation_angle_error_degrees(stored, desired_local) > local_rotation_tolerance_degrees) {
            return scripting::script_status::invalid_argument;
        }
        auto candidate_pose = placement_value->transform;
        candidate_pose.rotation_degrees = {.x = euler_x, .y = euler_y, .z = euler_z};
        glm::mat4 candidate_local = to_local_matrix(candidate_pose);
        candidate_local[3] = scene_node->local[3];
        if (!finite_matrix(candidate_local) || !pose_linear_matches(candidate_pose, candidate_local)) {
            return scripting::script_status::invalid_argument;
        }
        if (rotation_angle_error_degrees(stored, desired_local) > local_rotation_tolerance_degrees) {
            return scripting::script_status::invalid_argument;
        }
        if (world_space) {
            rotation_quaternion actual_world;
            rotation_quaternion actual_world_unit;
            if (!normalize(multiply(parent_world, stored), actual_world) ||
                !normalize(actual_world, actual_world_unit) ||
                rotation_angle_error_degrees(actual_world_unit, requested) > world_rotation_tolerance_degrees) {
                return scripting::script_status::invalid_argument;
            }
        }
        bool const changed = candidate_local != scene_node->local;
        placement_value->transform = candidate_pose;
        if (changed) {
            scene_node->local = candidate_local;
            if (entry->active && entry->owner != nullptr &&
                entry->owner->host.scene_transforms_changed != nullptr) {
                entry->owner->host.scene_transforms_changed(entry->owner->host.context);
            }
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_node_local_rotation(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   float const* const rotation) {
        return assign_node_rotation(tree, node, rotation, false);
    }

    scripting::script_status script_scene::set_node_world_rotation(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   float const* const rotation) {
        return assign_node_rotation(tree, node, rotation, true);
    }
} // namespace deren::app
