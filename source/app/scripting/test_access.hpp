#pragma once
#include <cstdint>

// Test-only bridge compiled into app_support only when VR_BUILD_TESTS is enabled.
// These entry points are not part of any module interface, Managed API, or ABI table.
struct deren_test_pose {
    float position[3];
    float rotation_degrees[3];
    float scale[3];
};

struct deren_test_handle {
    std::uint64_t value;
};

enum deren_test_status {
    deren_test_success = 0,
    deren_test_invalid_argument = 1,
    deren_test_invalid_node = 2,
};

extern "C" {
bool deren_script_scene_test_start(char const* assembly, void* context, void (*notify)(void*), void** tree_output,
                                   std::uint64_t* tree_id_output);
void deren_script_scene_test_stop();
void* deren_script_scene_test_tree(std::uint64_t tree);
bool deren_script_scene_test_create_tree(std::uint64_t* tree);
bool deren_script_scene_test_destroy_tree(std::uint64_t tree);
int32_t deren_script_scene_test_create_node(std::uint64_t tree, deren_test_handle parent, char const* name,
                                            deren_test_pose const* pose, deren_test_handle* output);
int32_t deren_script_scene_test_destroy_node(std::uint64_t tree, deren_test_handle node);
int32_t deren_script_scene_test_get_transform(std::uint64_t tree, deren_test_handle node, deren_test_pose* output);
int32_t deren_script_scene_test_set_transform(std::uint64_t tree, deren_test_handle node, deren_test_pose const* value);
int32_t deren_script_scene_test_set_local_position(std::uint64_t tree, deren_test_handle node, float x, float y, float z);
int32_t deren_script_scene_test_set_world_position(std::uint64_t tree, deren_test_handle node, float x, float y, float z);
int32_t deren_script_scene_test_get_local_position(std::uint64_t tree, deren_test_handle node, float* xyz);
int32_t deren_script_scene_test_get_world_position(std::uint64_t tree, deren_test_handle node, float* xyz);
int32_t deren_script_scene_test_set_local_rotation(std::uint64_t tree, deren_test_handle node, float const quaternion[4]);
int32_t deren_script_scene_test_set_world_rotation(std::uint64_t tree, deren_test_handle node, float const quaternion[4]);
int32_t deren_script_scene_test_get_local_rotation(std::uint64_t tree, deren_test_handle node, float quaternion[4]);
int32_t deren_script_scene_test_get_world_rotation(std::uint64_t tree, deren_test_handle node, float quaternion[4]);
}
