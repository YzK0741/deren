module;
#include <glm/glm.hpp>

module deren.app.scripting;

import deren.vstd;
import :scene_values;
import :validation;
import deren.engine.scene_tree;

namespace deren::app {
    scripting::script_status script_scene::pick_node(std::uint64_t tree, scripting::vector_3 const* origin,
                                                     scripting::vector_3 const* direction, scripting::node_handle* hit) {
        if (!origin || !direction || !hit) {
            return scripting::script_status::invalid_argument;
        }
        *hit = {};
        auto const* scene = find_managed_tree(tree);
        if (!scene) {
            return scripting::script_status::scene_not_found;
        }
        glm::vec3 const ray_origin{origin->x, origin->y, origin->z};
        glm::vec3 const ray_direction{direction->x, direction->y, direction->z};
        auto const finite_vector = [](glm::vec3 const& vector) {
            return is_finite(scripting::vector_3{.x = vector.x, .y = vector.y, .z = vector.z});
        };
        if (!is_finite(*origin) || !is_finite(*direction) || glm::dot(ray_direction, ray_direction) == 0.0F) {
            return scripting::script_status::invalid_argument;
        }

        auto nearest = std::numeric_limits<float>::infinity();
        auto visit = [&](auto&& self, engine::scene_tree::scene_node const& node, glm::mat4 const& parent) -> void {
            if (!node.visible) {
                return;
            }
            glm::mat4 const world = parent * node.local_matrix();
            if (auto const* bound = engine::scene_tree::components().try_get<pipeline_binding>(node.node_id());
                bound && glm::determinant(world) != 0.0F) {
                glm::mat4 const inverse = glm::inverse(world);
                glm::vec3 const local_origin = glm::vec3(inverse * glm::vec4(ray_origin, 1.0F)) - bound->bounds_center;
                // Keep the direction unnormalized so the ray parameter is comparable across nodes.
                glm::vec3 const local_direction = glm::vec3(inverse * glm::vec4(ray_direction, 0.0F));
                float entry = 0.0F;
                float exit = nearest;
                for (int axis = 0; axis < 3 && entry <= exit; ++axis) {
                    float const extent = bound->bounds_half_extent[axis];
                    float const start = local_origin[axis];
                    float const travel = local_direction[axis];
                    if (travel == 0.0F) {
                        if (std::abs(start) > extent) {
                            exit = -1.0F;
                        }
                        continue;
                    }
                    float const first = (-extent - start) / travel;
                    float const last = (extent - start) / travel;
                    entry = std::max(entry, std::min(first, last));
                    exit = std::min(exit, std::max(first, last));
                }
                if (entry <= exit && entry < nearest && finite_vector(local_origin) && finite_vector(local_direction)) {
                    nearest = entry;
                    *hit = to_handle(node.node_id());
                }
            }
            for (auto const& child : node.children) {
                self(self, child, world);
            }
        };
        for (auto const& root : scene->roots) {
            visit(visit, root, glm::mat4{1.0F});
        }
        return scripting::script_status::success;
    }

    scripting::script_status script_scene::query_node_bounds(std::uint64_t tree, scripting::node_handle node,
                                                             scripting::vector_3* center, float* radius) {
        if (!center || !radius) {
            return scripting::script_status::invalid_argument;
        }
        auto const* scene = find_managed_tree(tree);
        if (!scene) {
            return scripting::script_status::scene_not_found;
        }
        auto const id = to_entity(node);
        glm::vec3 low{}, high{}, pivot{};
        bool found = false;
        bool has_bounds = false;
        auto collect = [&](auto&& self, engine::scene_tree::scene_node const& current, glm::mat4 const& parent, bool selected,
                           bool visible) -> void {
            glm::mat4 const world = parent * current.local_matrix();
            if (current.node_id() == id) {
                pivot = glm::vec3(world[3]);
                found = true;
                selected = true;
            }
            visible = visible && current.visible;
            if (selected && visible) {
                if (auto const* bound = engine::scene_tree::components().try_get<pipeline_binding>(current.node_id());
                    bound && glm::dot(bound->bounds_half_extent, bound->bounds_half_extent) > 0.0F) {
                    glm::vec3 const c = glm::vec3(world * glm::vec4(bound->bounds_center, 1.0F));
                    glm::vec3 const extent = glm::abs(glm::vec3(world[0])) * bound->bounds_half_extent.x +
                                             glm::abs(glm::vec3(world[1])) * bound->bounds_half_extent.y +
                                             glm::abs(glm::vec3(world[2])) * bound->bounds_half_extent.z;
                    low = has_bounds ? glm::min(low, c - extent) : c - extent;
                    high = has_bounds ? glm::max(high, c + extent) : c + extent;
                    has_bounds = true;
                }
            }
            for (auto const& child : current.children) {
                self(self, child, world, selected, visible);
            }
        };
        for (auto const& root : scene->roots) {
            collect(collect, root, glm::mat4{1.0F}, false, true);
        }
        if (!found) {
            return scripting::script_status::invalid_node;
        }
        glm::vec3 const target = has_bounds ? (low + high) * 0.5F : pivot;
        *center = {.x = target.x, .y = target.y, .z = target.z};
        *radius = has_bounds ? glm::length(high - low) * 0.5F : 0.0F;
        return scripting::script_status::success;
    }

    script_scene::module_table script_scene::get_node_bounds_module() {
        struct node_bounds_api {
            decltype(&script_scene::query_node_bounds) query;
            decltype(&script_scene::pick_node) pick;
            decltype(&script_scene::query_node_space) space;
        };
        static_assert(sizeof(node_bounds_api) == 3 * sizeof(void*));
        static constexpr node_bounds_api bounds{query_node_bounds, pick_node, query_node_space};
        return {.address = &bounds, .size = static_cast<std::uint32_t>(sizeof(bounds))};
    }
} // namespace deren::app
