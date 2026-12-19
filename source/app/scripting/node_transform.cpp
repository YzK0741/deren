module;
#include <cmath>
#include <glm/glm.hpp>
#include <limits>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.utility;
import deren.engine.scene_tree;

namespace deren::app {
    namespace {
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

        void write_matrix(glm::mat4 const& matrix, float* output) {
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) {
                    output[column * 4 + row] = matrix[column][row];
                }
            }
        }

        void clear_output(float* output, std::size_t count) {
            for (std::size_t index = 0; index < count; ++index) {
                output[index] = 0.0F;
            }
        }

        bool finite_position(glm::vec3 const& value) {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        bool affine_parent_matrix(glm::mat4 const& matrix) {
            return std::abs(matrix[0][3]) <= 1.0e-5F && std::abs(matrix[1][3]) <= 1.0e-5F &&
                   std::abs(matrix[2][3]) <= 1.0e-5F && std::abs(matrix[3][3] - 1.0F) <= 1.0e-5F;
        }

        double float_ulp(float expected) {
            float const magnitude = std::abs(expected);
            if (!std::isfinite(magnitude)) {
                return 0.0;
            }
            // Move toward zero, not toward infinity: nextafter(MaxValue, infinity) is infinity,
            // which would turn the tolerance into infinity at the largest finite float.
            float const previous = std::nextafter(magnitude, 0.0F);
            double const ulp = static_cast<double>(magnitude) - static_cast<double>(previous);
            if (!std::isfinite(ulp) || ulp <= 0.0) {
                return static_cast<double>(std::numeric_limits<float>::denorm_min());
            }
            return ulp;
        }

        // Per-coordinate final-position contract: compare the world position that the actual
        // getter would produce from the candidate local matrix, using scene::find_world's
        // candidate-first, parent-local-then-current-world multiplication order and float precision.
        bool reconstructed_world_position_matches(glm::mat4 const& candidate_world, glm::vec3 const& target) {
            double const reconstructed_x = candidate_world[3][0];
            double const reconstructed_y = candidate_world[3][1];
            double const reconstructed_z = candidate_world[3][2];
            auto const matches = [](double reconstructed, float expected) {
                if (!std::isfinite(expected)) {
                    return false;
                }
                double const tolerance = std::max(1.0e-4, 32.0 * float_ulp(expected));
                return std::isfinite(tolerance) &&
                       std::isfinite(reconstructed) &&
                       std::abs(reconstructed - static_cast<double>(expected)) <= tolerance;
            };
            return matches(reconstructed_x, target.x) && matches(reconstructed_y, target.y) &&
                   matches(reconstructed_z, target.z);
        }

        // Reproduce scene::find_world from the candidate local matrix without mutating the tree.
        // The first world is candidate * identity; every ancestor is then multiplied in the same
        // local * current-world order as find_world uses while climbing the parent chain.
        bool compose_candidate_world(engine::scene_tree::scene const* scene, utility::ecs::entity id,
                                     glm::mat4 const& candidate_local, glm::mat4& output) {
            if (scene == nullptr || !id.valid()) {
                return false;
            }
            auto const* const node = scene->find_node(id);
            if (node == nullptr) {
                return false;
            }
            glm::mat4 world{1.0F};
            world = candidate_local * world;
            utility::ecs::entity current = id;
            utility::ecs::entity parent{};
            if (!scene->find_parent(current, parent)) {
                return false;
            }
            while (parent.valid()) {
                auto const* const parent_node = scene->find_node(parent);
                if (parent_node == nullptr) {
                    return false;
                }
                world = parent_node->local * world;
                current = parent;
                if (!scene->find_parent(current, parent)) {
                    return false;
                }
            }
            output = world;
            return true;
        }

        // Solve A * local = world_position - parent_translation in double precision.
        // This avoids subtracting a large translation through a full float 4x4 inverse.
        bool local_position_from_parent_world(glm::mat4 const& parent_world, glm::vec3 const& world_position,
                                              glm::vec3& local_position) {
            if (!affine_parent_matrix(parent_world)) {
                return false;
            }
            double const a00 = parent_world[0][0];
            double const a01 = parent_world[1][0];
            double const a02 = parent_world[2][0];
            double const a10 = parent_world[0][1];
            double const a11 = parent_world[1][1];
            double const a12 = parent_world[2][1];
            double const a20 = parent_world[0][2];
            double const a21 = parent_world[1][2];
            double const a22 = parent_world[2][2];
            double const b0 = static_cast<double>(world_position.x) - static_cast<double>(parent_world[3][0]);
            double const b1 = static_cast<double>(world_position.y) - static_cast<double>(parent_world[3][1]);
            double const b2 = static_cast<double>(world_position.z) - static_cast<double>(parent_world[3][2]);
            double const determinant = a00 * (a11 * a22 - a12 * a21) -
                                       a01 * (a10 * a22 - a12 * a20) +
                                       a02 * (a10 * a21 - a11 * a20);
            if (!std::isfinite(determinant) || determinant == 0.0) {
                return false;
            }
            double const x0 = (b0 * (a11 * a22 - a12 * a21) + b1 * (a02 * a21 - a01 * a22) +
                               b2 * (a01 * a12 - a02 * a11)) / determinant;
            double const x1 = (b0 * (a12 * a20 - a10 * a22) + b1 * (a00 * a22 - a02 * a20) +
                               b2 * (a02 * a10 - a00 * a12)) / determinant;
            double const x2 = (b0 * (a10 * a21 - a11 * a20) + b1 * (a01 * a20 - a00 * a21) +
                               b2 * (a00 * a11 - a01 * a10)) / determinant;
            if (!std::isfinite(x0) || !std::isfinite(x1) || !std::isfinite(x2) ||
                std::abs(x0) > std::numeric_limits<float>::max() ||
                std::abs(x1) > std::numeric_limits<float>::max() ||
                std::abs(x2) > std::numeric_limits<float>::max()) {
                return false;
            }
            glm::vec3 const value{static_cast<float>(x0), static_cast<float>(x1), static_cast<float>(x2)};
            if (!finite_position(value)) {
                return false;
            }
            local_position = value;
            return true;
        }
    } // namespace

    scripting::script_status script_scene::get_node_parent(std::uint64_t const tree, scripting::node_handle const node,
                                                            scripting::node_handle* const parent) {
        if (parent == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *parent = {};
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        utility::ecs::entity parent_entity{};
        if (!scene->find_parent(to_entity(node), parent_entity)) {
            return scripting::script_status::invalid_node;
        }
        *parent = to_handle(parent_entity);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_local_matrix(std::uint64_t const tree,
                                                                 scripting::node_handle const node,
                                                                 float* const matrix) {
        if (matrix == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        clear_output(matrix, 16);
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const* const found = scene->find_node(to_entity(node));
        if (found == nullptr) {
            return scripting::script_status::invalid_node;
        }
        glm::mat4 const& local = found->local;
        if (!finite_matrix(local)) {
            return scripting::script_status::script_failure;
        }
        write_matrix(local, matrix);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_world_matrix(std::uint64_t const tree,
                                                                 scripting::node_handle const node,
                                                                 float* const matrix) {
        if (matrix == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        clear_output(matrix, 16);
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        glm::mat4 world{1.0F};
        if (!scene->find_world(to_entity(node), world)) {
            return scripting::script_status::invalid_node;
        }
        if (!finite_matrix(world)) {
            return scripting::script_status::script_failure;
        }
        write_matrix(world, matrix);
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_world_position(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   float* const position) {
        if (position == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        clear_output(position, 3);
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        glm::mat4 world{1.0F};
        if (!scene->find_world(to_entity(node), world)) {
            return scripting::script_status::invalid_node;
        }
        glm::vec3 const value{world[3][0], world[3][1], world[3][2]};
        if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z)) {
            return scripting::script_status::script_failure;
        }
        position[0] = value.x;
        position[1] = value.y;
        position[2] = value.z;
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::get_node_local_position(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   scripting::vector_3* const position) {
        if (position == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        *position = {};
        auto const* scene = find_managed_tree(tree);
        if (scene == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto const* const found = scene->find_node(to_entity(node));
        if (found == nullptr) {
            return scripting::script_status::invalid_node;
        }
        glm::vec3 const value{found->local[3][0], found->local[3][1], found->local[3][2]};
        if (!finite_position(value)) {
            return scripting::script_status::script_failure;
        }
        *position = {.x = value.x, .y = value.y, .z = value.z};
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::assign_node_position(std::uint64_t const tree,
                                                               scripting::node_handle const node,
                                                               scripting::vector_3 const* const position,
                                                               bool const world_space) {
        if (position == nullptr) {
            return scripting::script_status::invalid_argument;
        }
        if (!std::isfinite(position->x) || !std::isfinite(position->y) || !std::isfinite(position->z)) {
            return scripting::script_status::invalid_argument;
        }
        auto* entry = find_managed_tree_entry(tree);
        if (entry == nullptr || entry->value == nullptr) {
            return scripting::script_status::scene_not_found;
        }
        auto* scene = entry->value;
        auto const id = to_entity(node);
        auto* scene_node = scene->find_node(id);
        if (scene_node == nullptr) {
            return scripting::script_status::invalid_node;
        }
        auto* const placement_value = engine::scene_tree::components().try_get<placement>(id);
        if (placement_value == nullptr) {
            return scripting::script_status::invalid_node;
        }
        glm::vec3 const target{position->x, position->y, position->z};
        glm::vec3 local_position = target;
        glm::mat4 parent_world{1.0F};
        if (world_space) {
            utility::ecs::entity parent_entity{};
            if (!scene->find_parent(id, parent_entity)) {
                return scripting::script_status::invalid_node;
            }
            if (parent_entity.valid()) {
                if (!scene->find_world(parent_entity, parent_world)) {
                    return scripting::script_status::invalid_node;
                }
                if (!finite_matrix(parent_world)) {
                    return scripting::script_status::script_failure;
                }
                if (!local_position_from_parent_world(parent_world, local_position, local_position)) {
                    return scripting::script_status::invalid_argument;
                }
            }
        }
        if (!finite_position(local_position)) {
            return scripting::script_status::invalid_argument;
        }
        glm::mat4 candidate = scene_node->local;
        candidate[3][0] = local_position.x;
        candidate[3][1] = local_position.y;
        candidate[3][2] = local_position.z;
        if (!finite_matrix(candidate)) {
            return scripting::script_status::script_failure;
        }
        if (world_space) {
            glm::mat4 candidate_world{1.0F};
            if (!compose_candidate_world(scene, id, candidate, candidate_world)) {
                return scripting::script_status::invalid_node;
            }
            if (!reconstructed_world_position_matches(candidate_world, target)) {
                return scripting::script_status::invalid_argument;
            }
        }
        bool const changed = candidate != scene_node->local;
        placement_value->transform.position = {.x = local_position.x, .y = local_position.y, .z = local_position.z};
        if (changed) {
            scene_node->local = candidate;
            if (entry->active && entry->owner != nullptr &&
                entry->owner->host.scene_transforms_changed != nullptr) {
                entry->owner->host.scene_transforms_changed(entry->owner->host.context);
            }
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::set_node_world_position(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   scripting::vector_3 const* const position) {
        return assign_node_position(tree, node, position, true);
    }

    scripting::script_status script_scene::set_node_local_position(std::uint64_t const tree,
                                                                   scripting::node_handle const node,
                                                                   scripting::vector_3 const* const position) {
        return assign_node_position(tree, node, position, false);
    }

    script_scene::module_table script_scene::get_node_transform_module() {
        struct node_transform_api {
            decltype(&script_scene::get_node_parent) get_parent;
            decltype(&script_scene::get_node_local_matrix) get_local_matrix;
            decltype(&script_scene::get_node_world_matrix) get_world_matrix;
            decltype(&script_scene::get_node_world_position) get_world_position;
            decltype(&script_scene::set_node_world_position) set_world_position;
            decltype(&script_scene::get_node_local_position) get_local_position;
            decltype(&script_scene::set_node_local_position) set_local_position;
            decltype(&script_scene::get_node_local_rotation) get_local_rotation;
            decltype(&script_scene::set_node_local_rotation) set_local_rotation;
            decltype(&script_scene::get_node_world_rotation) get_world_rotation;
            decltype(&script_scene::set_node_world_rotation) set_world_rotation;
        };
        static_assert(sizeof(node_transform_api) == 11 * sizeof(void*));
        static constexpr node_transform_api api{get_node_parent, get_node_local_matrix, get_node_world_matrix,
                                                get_node_world_position, set_node_world_position,
                                                get_node_local_position, set_node_local_position,
                                                get_node_local_rotation, set_node_local_rotation,
                                                get_node_world_rotation, set_node_world_rotation};
        return {.address = &api, .size = static_cast<std::uint32_t>(sizeof(api))};
    }
} // namespace deren::app
