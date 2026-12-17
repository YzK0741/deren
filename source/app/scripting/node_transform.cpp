module;
#include <cmath>
#include <glm/glm.hpp>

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

    script_scene::module_table script_scene::get_node_transform_module() {
        struct node_transform_api {
            decltype(&script_scene::get_node_parent) get_parent;
            decltype(&script_scene::get_node_local_matrix) get_local_matrix;
            decltype(&script_scene::get_node_world_matrix) get_world_matrix;
            decltype(&script_scene::get_node_world_position) get_world_position;
        };
        static_assert(sizeof(node_transform_api) == 4 * sizeof(void*));
        static constexpr node_transform_api api{get_node_parent, get_node_local_matrix, get_node_world_matrix,
                                                get_node_world_position};
        return {.address = &api, .size = static_cast<std::uint32_t>(sizeof(api))};
    }
} // namespace deren::app
