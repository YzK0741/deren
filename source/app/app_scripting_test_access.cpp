module;
#include "scripting/test_access.hpp"

#include <cstring>

module deren.app.scripting;
import deren.vstd;
import deren.scripting.managed_host;
import deren.engine.scene_tree;

namespace deren::app {
    struct scripting_test_access {
        static deren::scripting::native_api native_callbacks() {
            return script_scene::native_callbacks();
        }

        static engine::scene_tree::scene* active_tree(script_scene& scene) noexcept {
            return scene.tree;
        }

        static std::uint64_t active_tree_id(script_scene const& scene) noexcept {
            return scene.tree_id;
        }

        static engine::scene_tree::scene* tree(std::uint64_t const id) {
            return script_scene::find_managed_tree(id);
        }
    };
} // namespace deren::app

namespace {
    deren::app::script_scene test_scene;

    deren::scripting::node_handle to_module_handle(deren_test_handle const value) {
        return {.value = value.value};
    }

    deren::scripting::transform_value to_module_pose(deren_test_pose const& value) {
        return {
            .position = {.x = value.position[0], .y = value.position[1], .z = value.position[2]},
            .rotation_degrees = {.x = value.rotation_degrees[0],
                                 .y = value.rotation_degrees[1],
                                 .z = value.rotation_degrees[2]},
            .scale = {.x = value.scale[0], .y = value.scale[1], .z = value.scale[2]},
        };
    }

    deren_test_pose from_module_pose(deren::scripting::transform_value const& value) {
        return {
            .position = {value.position.x, value.position.y, value.position.z},
            .rotation_degrees = {value.rotation_degrees.x, value.rotation_degrees.y, value.rotation_degrees.z},
            .scale = {value.scale.x, value.scale.y, value.scale.z},
        };
    }

    deren::scripting::scene_api const* scene_api() {
        static deren::scripting::native_api const callbacks = deren::app::scripting_test_access::native_callbacks();
        static deren::scripting::scene_api const* const table = [] {
            void const* address = nullptr;
            std::uint32_t size = 0;
            if (callbacks.get_module(static_cast<std::uint32_t>(deren::scripting::native_module::scene), &address, &size) !=
                    deren::scripting::script_status::success ||
                address == nullptr || size < sizeof(deren::scripting::scene_api)) {
                return static_cast<deren::scripting::scene_api const*>(nullptr);
            }
            return static_cast<deren::scripting::scene_api const*>(address);
        }();
        return table;
    }

    struct node_transform_api {
        deren::scripting::script_status (*get_parent)(std::uint64_t, deren::scripting::node_handle,
                                                      deren::scripting::node_handle*) = nullptr;
        deren::scripting::script_status (*get_local_matrix)(std::uint64_t, deren::scripting::node_handle, float*) = nullptr;
        deren::scripting::script_status (*get_world_matrix)(std::uint64_t, deren::scripting::node_handle, float*) = nullptr;
        deren::scripting::script_status (*get_world_position)(std::uint64_t, deren::scripting::node_handle, float*) = nullptr;
        deren::scripting::script_status (*set_world_position)(std::uint64_t, deren::scripting::node_handle,
                                                              deren::scripting::vector_3 const*) = nullptr;
        deren::scripting::script_status (*get_local_position)(std::uint64_t, deren::scripting::node_handle,
                                                              deren::scripting::vector_3*) = nullptr;
        deren::scripting::script_status (*set_local_position)(std::uint64_t, deren::scripting::node_handle,
                                                              deren::scripting::vector_3 const*) = nullptr;
        deren::scripting::script_status (*get_local_rotation)(std::uint64_t, deren::scripting::node_handle, float*) = nullptr;
        deren::scripting::script_status (*set_local_rotation)(std::uint64_t, deren::scripting::node_handle,
                                                              float const*) = nullptr;
        deren::scripting::script_status (*get_world_rotation)(std::uint64_t, deren::scripting::node_handle, float*) = nullptr;
        deren::scripting::script_status (*set_world_rotation)(std::uint64_t, deren::scripting::node_handle,
                                                              float const*) = nullptr;
    };

    node_transform_api const* transform_api() {
        static deren::scripting::native_api const callbacks = deren::app::scripting_test_access::native_callbacks();
        static node_transform_api const* const table = [] {
            void const* address = nullptr;
            std::uint32_t size = 0;
            if (callbacks.get_module(static_cast<std::uint32_t>(deren::scripting::native_module::node_transform), &address,
                                     &size) != deren::scripting::script_status::success ||
                address == nullptr || size < sizeof(node_transform_api)) {
                return static_cast<node_transform_api const*>(nullptr);
            }
            return static_cast<node_transform_api const*>(address);
        }();
        return table;
    }

    int32_t status_code(deren::scripting::script_status const status) {
        return static_cast<int32_t>(status);
    }
} // namespace

extern "C" {
bool deren_script_scene_test_start(char const* const assembly, void* const context, void (*notify)(void*),
                                   void** const tree_output, std::uint64_t* const tree_id_output) {
    if (assembly == nullptr || tree_output == nullptr || tree_id_output == nullptr) {
        return false;
    }
    deren::app::managed_scene_host host{};
    host.context = context;
    host.set_scene = [](void*, deren::engine::scene_tree::scene&) { return true; };
    host.scene_transforms_changed = notify;
    auto const started = test_scene.start(std::filesystem::path{assembly}, host);
    if (!started) {
        return false;
    }
    auto* const tree = deren::app::scripting_test_access::active_tree(test_scene);
    *tree_output = tree;
    *tree_id_output = deren::app::scripting_test_access::active_tree_id(test_scene);
    return tree != nullptr;
}

void deren_script_scene_test_stop() {
    test_scene.stop();
}

void* deren_script_scene_test_tree(std::uint64_t const tree) {
    return deren::app::scripting_test_access::tree(tree);
}

bool deren_script_scene_test_create_tree(std::uint64_t* const tree) {
    return tree != nullptr && scene_api() != nullptr &&
           scene_api()->create_scene_tree(tree) == deren::scripting::script_status::success;
}

bool deren_script_scene_test_destroy_tree(std::uint64_t const tree) {
    return scene_api() != nullptr && scene_api()->destroy_scene_tree(tree) == deren::scripting::script_status::success;
}

int32_t deren_script_scene_test_create_node(std::uint64_t const tree, deren_test_handle const parent, char const* const name,
                                            deren_test_pose const* const pose, deren_test_handle* const output) {
    if (scene_api() == nullptr || name == nullptr || pose == nullptr || output == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    deren::scripting::transform_value const value = to_module_pose(*pose);
    deren::scripting::node_handle added{};
    auto const status =
        scene_api()->create_node(tree, to_module_handle(parent),
                                 {.data = name, .length = static_cast<std::uint32_t>(std::strlen(name))}, &value, &added);
    if (status == deren::scripting::script_status::success) {
        output->value = added.value;
    }
    return status_code(status);
}

int32_t deren_script_scene_test_destroy_node(std::uint64_t const tree, deren_test_handle const node) {
    return scene_api() == nullptr ? status_code(deren::scripting::script_status::invalid_argument)
                                  : status_code(scene_api()->destroy_node(tree, to_module_handle(node)));
}

int32_t deren_script_scene_test_get_transform(std::uint64_t const tree, deren_test_handle const node,
                                              deren_test_pose* const output) {
    if (scene_api() == nullptr || output == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    deren::scripting::transform_value value{};
    auto const status = scene_api()->get_node_transform(tree, to_module_handle(node), &value);
    if (status == deren::scripting::script_status::success) {
        *output = from_module_pose(value);
    }
    return status_code(status);
}

int32_t deren_script_scene_test_set_transform(std::uint64_t const tree, deren_test_handle const node,
                                              deren_test_pose const* const value) {
    if (scene_api() == nullptr || value == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    auto const pose = to_module_pose(*value);
    return status_code(scene_api()->set_node_transform(tree, to_module_handle(node), &pose));
}

int32_t deren_script_scene_test_set_local_position(std::uint64_t const tree, deren_test_handle const node, float const x,
                                                   float const y, float const z) {
    if (transform_api() == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    deren::scripting::vector_3 const value{.x = x, .y = y, .z = z};
    return status_code(transform_api()->set_local_position(tree, to_module_handle(node), &value));
}

int32_t deren_script_scene_test_set_world_position(std::uint64_t const tree, deren_test_handle const node, float const x,
                                                   float const y, float const z) {
    if (transform_api() == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    deren::scripting::vector_3 const value{.x = x, .y = y, .z = z};
    return status_code(transform_api()->set_world_position(tree, to_module_handle(node), &value));
}

int32_t deren_script_scene_test_get_local_position(std::uint64_t const tree, deren_test_handle const node, float* const xyz) {
    if (transform_api() == nullptr || xyz == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    deren::scripting::vector_3 value{};
    auto const status = transform_api()->get_local_position(tree, to_module_handle(node), &value);
    if (status == deren::scripting::script_status::success) {
        xyz[0] = value.x;
        xyz[1] = value.y;
        xyz[2] = value.z;
    }
    return status_code(status);
}

int32_t deren_script_scene_test_get_world_position(std::uint64_t const tree, deren_test_handle const node, float* const xyz) {
    if (transform_api() == nullptr || xyz == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    float value[3]{};
    auto const status = transform_api()->get_world_position(tree, to_module_handle(node), value);
    if (status == deren::scripting::script_status::success) {
        xyz[0] = value[0];
        xyz[1] = value[1];
        xyz[2] = value[2];
    }
    return status_code(status);
}

int32_t deren_script_scene_test_set_local_rotation(std::uint64_t const tree, deren_test_handle const node,
                                                   float const quaternion[4]) {
    if (transform_api() == nullptr || quaternion == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    return status_code(transform_api()->set_local_rotation(tree, to_module_handle(node), quaternion));
}

int32_t deren_script_scene_test_set_world_rotation(std::uint64_t const tree, deren_test_handle const node,
                                                   float const quaternion[4]) {
    if (transform_api() == nullptr || quaternion == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    return status_code(transform_api()->set_world_rotation(tree, to_module_handle(node), quaternion));
}

int32_t deren_script_scene_test_get_local_rotation(std::uint64_t const tree, deren_test_handle const node,
                                                   float quaternion[4]) {
    if (transform_api() == nullptr || quaternion == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    return status_code(transform_api()->get_local_rotation(tree, to_module_handle(node), quaternion));
}

int32_t deren_script_scene_test_get_world_rotation(std::uint64_t const tree, deren_test_handle const node,
                                                   float quaternion[4]) {
    if (transform_api() == nullptr || quaternion == nullptr) {
        return status_code(deren::scripting::script_status::invalid_argument);
    }
    return status_code(transform_api()->get_world_rotation(tree, to_module_handle(node), quaternion));
}
}
