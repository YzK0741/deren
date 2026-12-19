#include "../app/scripting/test_access.hpp"
#include "vk_test.h"

#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

import deren.engine.scene_tree;

namespace {
    using deren::engine::scene_tree::scene;
    using deren::engine::scene_tree::scene_node;
    using deren::utility::ecs::entity;

    struct notification_probe {
        std::uint64_t notifications = 0;
        std::uint64_t committed_ok = 0;
        std::uint64_t committed_bad = 0;
        scene_node* watched = nullptr;
        deren_test_handle watched_handle{};
        std::uint64_t tree_id = 0;
        glm::mat4 before_matrix{1.0f};
        deren_test_pose before_pose{};
        bool verify = false;
    };

    deren_test_pose identity_pose() {
        return {
            .position = {0.0f, 0.0f, 0.0f},
            .rotation_degrees = {0.0f, 0.0f, 0.0f},
            .scale = {1.0f, 1.0f, 1.0f},
        };
    }

    bool same_pose(deren_test_pose const& a, deren_test_pose const& b) {
        for (int i = 0; i < 3; ++i) {
            if (a.position[i] != b.position[i] || a.rotation_degrees[i] != b.rotation_degrees[i] || a.scale[i] != b.scale[i]) {
                return false;
            }
        }
        return true;
    }

    entity to_entity(deren_test_handle const handle) {
        if (handle.value == 0) {
            return {};
        }
        return {static_cast<std::uint32_t>(handle.value), static_cast<std::uint32_t>(handle.value >> 32)};
    }

    deren_test_handle to_handle(entity const id) {
        return {.value = (static_cast<std::uint64_t>(id.generation) << 32) | id.index};
    }

    void on_transforms_changed(void* const context) {
        auto& probe = *static_cast<notification_probe*>(context);
        ++probe.notifications;
        if (!probe.verify || probe.watched == nullptr) {
            return;
        }
        deren_test_pose current{};
        bool const committed =
            probe.watched->local_matrix() != probe.before_matrix &&
            deren_script_scene_test_get_transform(probe.tree_id, probe.watched_handle, &current) == deren_test_success &&
            !same_pose(current, probe.before_pose);
        if (committed) {
            ++probe.committed_ok;
        } else {
            ++probe.committed_bad;
        }
    }

    bool set_position(deren_test_handle const node, std::uint64_t const tree_id, float const x, float const y, float const z) {
        return deren_script_scene_test_set_local_position(tree_id, node, x, y, z) == deren_test_success;
    }

    bool set_world_position(deren_test_handle const node, std::uint64_t const tree_id, float const x, float const y,
                            float const z) {
        return deren_script_scene_test_set_world_position(tree_id, node, x, y, z) == deren_test_success;
    }
} // namespace

int main() {
    notification_probe probe;
    void* tree_pointer = nullptr;
    std::uint64_t tree_id = 0;
    if (!deren_script_scene_test_start(VR_SCENE_TRANSFORM_TEST_GAME, &probe, &on_transforms_changed, &tree_pointer, &tree_id)) {
        deren::vk_test::write_line("scene transform revision: managed start failed");
        return deren::vk_test::finish("test_scene_transform_revision");
    }

    scene* const tree = static_cast<scene*>(tree_pointer);
    CHECK(tree != nullptr);
    CHECK(tree_id != 0);
    if (tree == nullptr) {
        deren_script_scene_test_stop();
        return deren::vk_test::finish("test_scene_transform_revision");
    }
    probe.tree_id = tree_id;

    deren_test_pose const identity = identity_pose();
    deren_test_handle root{};
    CHECK(deren_script_scene_test_create_node(tree_id, {}, "root", &identity, &root) == deren_test_success);
    CHECK(root.value != 0);
    scene_node* const root_node = tree->find_node(to_entity(root));
    CHECK(root_node != nullptr);
    if (root_node == nullptr) {
        deren_script_scene_test_stop();
        return deren::vk_test::finish("test_scene_transform_revision");
    }

    auto arm = [&](scene_node* const node, deren_test_handle const handle) {
        probe.watched = node;
        probe.watched_handle = handle;
        probe.before_matrix = node->local_matrix();
        CHECK(deren_script_scene_test_get_transform(tree_id, handle, &probe.before_pose) == deren_test_success);
        probe.verify = true;
    };
    auto disarm = [&] { probe.verify = false; };
    auto expect_committed_once = [&](std::uint64_t const notifications_before, std::uint64_t const ok_before,
                                     std::uint64_t const bad_before) {
        CHECK(probe.notifications == notifications_before + 1);
        CHECK(probe.committed_ok == ok_before + 1);
        CHECK(probe.committed_bad == bad_before);
    };

    // Local Position: success once, no-op, invalid input, and readback.
    {
        auto const revision = root_node->local_revision();
        auto const notifications = probe.notifications;
        auto const ok = probe.committed_ok;
        auto const bad = probe.committed_bad;
        arm(root_node, root);
        CHECK(set_position(root, tree_id, 1.0f, 2.0f, 3.0f));
        CHECK(root_node->local_revision() == revision + 1);
        expect_committed_once(notifications, ok, bad);
        float position[3]{};
        CHECK(deren_script_scene_test_get_local_position(tree_id, root, position) == deren_test_success);
        CHECK(position[0] == 1.0f && position[1] == 2.0f && position[2] == 3.0f);
        CHECK(deren_script_scene_test_get_local_position(tree_id, root, position) == deren_test_success);

        auto const same_revision = root_node->local_revision();
        auto const same_notifications = probe.notifications;
        disarm();
        CHECK(set_position(root, tree_id, 1.0f, 2.0f, 3.0f));
        CHECK(root_node->local_revision() == same_revision);
        CHECK(probe.notifications == same_notifications);

        auto const snapshot = root_node->local_matrix();
        deren_test_pose snapshot_pose{};
        CHECK(deren_script_scene_test_get_transform(tree_id, root, &snapshot_pose) == deren_test_success);
        CHECK(deren_script_scene_test_set_local_position(tree_id, root, std::nanf(""), 2.0f, 3.0f) ==
              deren_test_invalid_argument);
        CHECK(root_node->local_revision() == same_revision);
        CHECK(root_node->local_matrix() == snapshot);
        deren_test_pose invalid_pose{};
        CHECK(deren_script_scene_test_get_transform(tree_id, root, &invalid_pose) == deren_test_success);
        CHECK(same_pose(invalid_pose, snapshot_pose));
        CHECK(probe.notifications == same_notifications);
    }

    // World Position: a real world-space change on a root and its readback.
    {
        auto const revision = root_node->local_revision();
        auto const notifications = probe.notifications;
        auto const ok = probe.committed_ok;
        auto const bad = probe.committed_bad;
        arm(root_node, root);
        CHECK(set_world_position(root, tree_id, 4.0f, 5.0f, 6.0f));
        CHECK(root_node->local_revision() == revision + 1);
        expect_committed_once(notifications, ok, bad);
        float world_position[3]{};
        CHECK(deren_script_scene_test_get_world_position(tree_id, root, world_position) == deren_test_success);
        CHECK(world_position[0] == 4.0f && world_position[1] == 5.0f && world_position[2] == 6.0f);
        disarm();
        CHECK(set_world_position(root, tree_id, 4.0f, 5.0f, 6.0f));
        CHECK(root_node->local_revision() == revision + 1);
        CHECK(probe.notifications == notifications + 1);
    }

    // Local/World Rotation: actual changes, repeat no-op, invalid quaternion, and readback.
    {
        float const quarter_turn[4]{0.0f, 0.70710678118f, 0.0f, 0.70710678118f};
        auto const revision = root_node->local_revision();
        auto const notifications = probe.notifications;
        auto const ok = probe.committed_ok;
        auto const bad = probe.committed_bad;
        arm(root_node, root);
        CHECK(deren_script_scene_test_set_local_rotation(tree_id, root, quarter_turn) == deren_test_success);
        CHECK(root_node->local_revision() == revision + 1);
        expect_committed_once(notifications, ok, bad);
        float readback[4]{};
        CHECK(deren_script_scene_test_get_local_rotation(tree_id, root, readback) == deren_test_success);
        CHECK(std::fabs(std::fabs(readback[0] * quarter_turn[0] + readback[1] * quarter_turn[1] +
                                  readback[2] * quarter_turn[2] + readback[3] * quarter_turn[3]) -
                        1.0f) < 1e-4f);

        auto const same_revision = root_node->local_revision();
        auto const same_notifications = probe.notifications;
        disarm();
        CHECK(deren_script_scene_test_set_local_rotation(tree_id, root, quarter_turn) == deren_test_success);
        CHECK(root_node->local_revision() == same_revision);
        CHECK(probe.notifications == same_notifications);

        float const zero_quaternion[4]{0.0f, 0.0f, 0.0f, 0.0f};
        auto const snapshot = root_node->local_matrix();
        deren_test_pose snapshot_pose{};
        CHECK(deren_script_scene_test_get_transform(tree_id, root, &snapshot_pose) == deren_test_success);
        CHECK(deren_script_scene_test_set_local_rotation(tree_id, root, zero_quaternion) == deren_test_invalid_argument);
        CHECK(root_node->local_revision() == same_revision);
        CHECK(root_node->local_matrix() == snapshot);
        deren_test_pose after_invalid{};
        CHECK(deren_script_scene_test_get_transform(tree_id, root, &after_invalid) == deren_test_success);
        CHECK(same_pose(after_invalid, snapshot_pose));
        CHECK(probe.notifications == same_notifications);

        deren_test_handle child{};
        CHECK(deren_script_scene_test_create_node(tree_id, root, "child", &identity, &child) == deren_test_success);
        scene_node* const child_node = tree->find_node(to_entity(child));
        CHECK(child_node != nullptr);
        if (child_node != nullptr) {
            float const world_turn[4]{0.38268343236f, 0.0f, 0.0f, 0.92387953251f};
            auto const child_revision = child_node->local_revision();
            auto const notifications_before = probe.notifications;
            auto const ok_before = probe.committed_ok;
            auto const bad_before = probe.committed_bad;
            arm(child_node, child);
            CHECK(deren_script_scene_test_set_world_rotation(tree_id, child, world_turn) == deren_test_success);
            CHECK(child_node->local_revision() == child_revision + 1);
            expect_committed_once(notifications_before, ok_before, bad_before);
            CHECK(deren_script_scene_test_get_world_rotation(tree_id, child, readback) == deren_test_success);
        }
    }

    // Full TRS: different Euler inputs that reconstruct the same matrix are matrix no-ops but still update Placement.
    {
        deren_test_pose value = identity_pose();
        value.position[0] = 10.0f;
        value.position[1] = 20.0f;
        value.position[2] = 30.0f;
        value.rotation_degrees[0] = 10.0f;
        value.rotation_degrees[1] = 20.0f;
        value.rotation_degrees[2] = 30.0f;
        value.scale[0] = 2.0f;
        value.scale[1] = 3.0f;
        value.scale[2] = 4.0f;
        auto const revision = root_node->local_revision();
        auto const notifications = probe.notifications;
        auto const ok = probe.committed_ok;
        auto const bad = probe.committed_bad;
        arm(root_node, root);
        CHECK(deren_script_scene_test_set_transform(tree_id, root, &value) == deren_test_success);
        CHECK(root_node->local_revision() == revision + 1);
        expect_committed_once(notifications, ok, bad);
        disarm();
        CHECK(deren_script_scene_test_set_transform(tree_id, root, &value) == deren_test_success);
        CHECK(root_node->local_revision() == revision + 1);
        CHECK(probe.notifications == notifications + 1);

        deren_test_pose equivalent = value;
        equivalent.rotation_degrees[1] += 720.0f;
        auto const equivalent_revision = root_node->local_revision();
        auto const equivalent_notifications = probe.notifications;
        CHECK(deren_script_scene_test_set_transform(tree_id, root, &equivalent) == deren_test_success);
        CHECK(root_node->local_revision() == equivalent_revision);
        CHECK(probe.notifications == equivalent_notifications);
        deren_test_pose readback{};
        CHECK(deren_script_scene_test_get_transform(tree_id, root, &readback) == deren_test_success);
        CHECK(readback.rotation_degrees[1] == equivalent.rotation_degrees[1]);

        deren_test_pose invalid = value;
        invalid.position[0] = std::nanf("");
        auto const snapshot = root_node->local_matrix();
        CHECK(deren_script_scene_test_set_transform(tree_id, root, &invalid) == deren_test_invalid_argument);
        CHECK(root_node->local_revision() == equivalent_revision);
        CHECK(root_node->local_matrix() == snapshot);
        CHECK(probe.notifications == equivalent_notifications);
    }

    // Inactive scene: native matrix/revision update succeeds, active-scene notification stays zero.
    {
        std::uint64_t inactive_tree_id = 0;
        CHECK(deren_script_scene_test_create_tree(&inactive_tree_id));
        scene* const inactive_tree = static_cast<scene*>(deren_script_scene_test_tree(inactive_tree_id));
        CHECK(inactive_tree != nullptr);
        deren_test_handle inactive_node{};
        CHECK(deren_script_scene_test_create_node(inactive_tree_id, {}, "inactive", &identity, &inactive_node) ==
              deren_test_success);
        scene_node* const inactive_node_ptr =
            inactive_tree == nullptr ? nullptr : inactive_tree->find_node(to_entity(inactive_node));
        CHECK(inactive_node_ptr != nullptr);
        if (inactive_node_ptr != nullptr) {
            auto const revision = inactive_node_ptr->local_revision();
            auto const notifications = probe.notifications;
            disarm();
            CHECK(set_position(inactive_node, inactive_tree_id, 7.0f, 8.0f, 9.0f));
            CHECK(inactive_node_ptr->local_revision() == revision + 1);
            CHECK(probe.notifications == notifications);
        }
        CHECK(deren_script_scene_test_destroy_tree(inactive_tree_id));
    }

    // Failure atomicity: singular parent, local shear, no-placement node, destroyed/stale handle.
    {
        deren_test_handle parent{};
        deren_test_handle child{};
        CHECK(deren_script_scene_test_create_node(tree_id, {}, "parent", &identity, &parent) == deren_test_success);
        CHECK(deren_script_scene_test_create_node(tree_id, parent, "child", &identity, &child) == deren_test_success);
        scene_node* const parent_node = tree->find_node(to_entity(parent));
        scene_node* const child_node = tree->find_node(to_entity(child));
        CHECK(parent_node != nullptr && child_node != nullptr);
        if (parent_node != nullptr && child_node != nullptr) {
            auto const parent_revision = parent_node->local_revision();
            CHECK(parent_node->set_local_matrix(glm::mat4(0.0f)));
            CHECK(parent_node->local_revision() == parent_revision + 1);
            auto const revision = child_node->local_revision();
            auto const notifications = probe.notifications;
            auto const matrix = child_node->local_matrix();
            deren_test_pose pose{};
            CHECK(deren_script_scene_test_get_transform(tree_id, child, &pose) == deren_test_success);
            disarm();
            CHECK(!set_world_position(child, tree_id, 1.0f, 2.0f, 3.0f));
            CHECK(child_node->local_revision() == revision);
            CHECK(child_node->local_matrix() == matrix);
            deren_test_pose after{};
            CHECK(deren_script_scene_test_get_transform(tree_id, child, &after) == deren_test_success);
            CHECK(same_pose(after, pose));
            CHECK(probe.notifications == notifications);
        }

        deren_test_handle sheared{};
        CHECK(deren_script_scene_test_create_node(tree_id, {}, "sheared", &identity, &sheared) == deren_test_success);
        scene_node* const sheared_node = tree->find_node(to_entity(sheared));
        CHECK(sheared_node != nullptr);
        if (sheared_node != nullptr) {
            glm::mat4 shear{1.0f};
            shear[1][0] = 0.5f;
            CHECK(sheared_node->set_local_matrix(shear));
            auto const revision = sheared_node->local_revision();
            auto const notifications = probe.notifications;
            auto const matrix = sheared_node->local_matrix();
            deren_test_pose pose{};
            CHECK(deren_script_scene_test_get_transform(tree_id, sheared, &pose) == deren_test_success);
            float const quarter_turn[4]{0.0f, 0.70710678118f, 0.0f, 0.70710678118f};
            CHECK(deren_script_scene_test_set_local_rotation(tree_id, sheared, quarter_turn) == deren_test_invalid_argument);
            CHECK(sheared_node->local_revision() == revision);
            CHECK(sheared_node->local_matrix() == matrix);
            deren_test_pose after{};
            CHECK(deren_script_scene_test_get_transform(tree_id, sheared, &after) == deren_test_success);
            CHECK(same_pose(after, pose));
            CHECK(probe.notifications == notifications);
        }

        scene_node& read_only = tree->add_root();
        CHECK(read_only.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f))));
        auto const read_only_handle = to_handle(read_only.node_id());
        auto const read_only_revision = read_only.local_revision();
        auto const read_only_notifications = probe.notifications;
        CHECK(deren_script_scene_test_set_local_position(tree_id, read_only_handle, 3.0f, 0.0f, 0.0f) ==
              deren_test_invalid_node);
        CHECK(read_only.local_revision() == read_only_revision);
        CHECK(probe.notifications == read_only_notifications);

        deren_test_handle stale{};
        CHECK(deren_script_scene_test_create_node(tree_id, {}, "stale", &identity, &stale) == deren_test_success);
        CHECK(deren_script_scene_test_destroy_node(tree_id, stale) == deren_test_success);
        auto const stale_notifications = probe.notifications;
        CHECK(!set_position(stale, tree_id, 9.0f, 0.0f, 0.0f));
        CHECK(probe.notifications == stale_notifications);
    }

    deren_script_scene_test_stop();
    return deren::vk_test::finish("test_scene_transform_revision");
}
