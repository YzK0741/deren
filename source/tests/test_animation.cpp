// Headless unit tests: deren.engine.animation (pure CPU - format-neutral keyframe sampling)
// Exercises the glTF keyframe rules implemented by sample_channel / sample_node.
#include "vk_test.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

import deren.utility.shared;
import deren.engine.animation;
import deren.engine.animation.mmd_motion;
import deren.engine.scene_tree;
import deren.engine.primitive;

namespace {
    using namespace deren::engine::animation;
    using deren::engine::scene_tree::scene_node;
    using deren::utility::ecs::entity;

    struct cpu_primitive final : deren::engine::primitive {
        void draw(deren::engine::render_environment&) const override {
        }
        void destroy() noexcept override {
        }
        bool is_valid() const noexcept override {
            return true;
        }
    };
    struct test_attribute {
        deren::utility::vessel::vector<std::uint8_t> data;
    };
    struct test_target {
        deren::utility::vessel::unordered_map<deren::utility::vessel::string, test_attribute> attributes;
    };
    struct test_prim {
        deren::utility::vessel::unordered_map<deren::utility::vessel::string, test_attribute> vertex;
        deren::utility::vessel::vector<test_target> targets;
    };
    struct test_mesh {
        deren::utility::vessel::vector<test_prim> primitives;
        deren::utility::vessel::vector<float> weights;
    };
    struct test_node {
        glm::vec3 translation{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
        std::optional<std::size_t> skin_index;
        deren::utility::vessel::vector<test_mesh> meshes;
        std::optional<deren::utility::vessel::vector<float>> weights;
    };
    struct test_sampler {
        deren::utility::vessel::vector<float> times, values;
        std::size_t per_key;
        deren::engine::animation::interpolation interpolation;
    };
    struct test_clip {
        deren::utility::vessel::string name;
        deren::utility::vessel::vector<test_sampler> samplers;
        deren::utility::vessel::vector<channel> channels;
    };
    struct test_skin {
        deren::utility::vessel::string name;
        deren::utility::vessel::vector<std::size_t> joints;
        deren::utility::vessel::vector<glm::mat4> inverse_bind_matrices;
    };
    struct test_source {
        deren::utility::vessel::vector<test_clip> animations;
        deren::utility::vessel::vector<test_skin> skins;
        deren::utility::vessel::unordered_map<std::size_t, test_node const*> node_by_source;
    };
    struct controller_host {
        deren::engine::scene_tree::scene tree;
        deren::utility::vessel::array<deren::utility::vessel::array<float, 64>, 2> scratch{};
        deren::utility::vessel::vector<glm::mat4> matrices;
        std::size_t slot = 0;
        std::size_t scene_changes = 0;
        backend callbacks() {
            return {
                .scene = &tree,
                .morph_scratch_active = [this] { return scratch[slot].data(); },
                .set_skin_matrices_active =
                    [this](std::span<glm::mat4 const> m, uint32_t base) {
                        if (matrices.size() < base + m.size()) {
                            matrices.resize(base + m.size(), glm::mat4(0.0f));
                        }
                        std::ranges::copy(m, matrices.begin() + base);
                    },
                .morph_scratch_slot = [this](uint32_t s) { return scratch[s].data(); },
                .set_skin_matrices_slot = [](std::span<glm::mat4 const>, uint32_t) {},
                .scene_changed = [this] { ++scene_changes; },
                .run_tasks =
                    [](std::span<std::function<void()>> tasks) {
                        for (auto& task : tasks) {
                            task();
                        }
                    },
                .task_worker_count = [] { return 1; },
            };
        }
        void add_node(std::size_t index, float x, bool leaf = false) {
            auto& n = tree.add_root();
            n.source_index = index;
            (void)n.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(x, 0.0f, 0.0f)));
            if (leaf) {
                auto p = std::make_unique<cpu_primitive>();
                p->vertex_count = 1;
                n.primitive_leaf = std::move(p);
            }
        }
    };

    void test_two_controllers_drive_two_imports_independently() {
        controller_host h;
        h.add_node(0, 0.0f);
        h.add_node(0, 10.0f);
        h.tree.roots[0].import_instance = 1;
        h.tree.roots[1].import_instance = 2;
        test_node model;
        test_source src;
        src.node_by_source.emplace(0, &model);
        // One asset clip, two placements: each controller must sample it with its clock.
        src.animations.push_back({"move",
                                  {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                  {{channel_path::translation, 0, 0}}});
        controller first;
        controller second;
        first.init(src, h.callbacks(), glm::vec3(0.0f), 1, 4, 0);
        second.init(src, h.callbacks(), glm::vec3(0.0f), 2, 4 + first.skin_block_count(), first.morph_float_count());
        first.set_time(0.25f);
        second.set_time(0.75f);
        first.update(0.0f);
        second.update(0.0f);
        CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 2.5f) < 1e-4f);
        CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 7.5f) < 1e-4f);
        // Pause only the second: the first keeps moving while the second's pose stays put.
        second.set_playing(false);
        first.set_playing(true);
        first.update(0.1f);
        second.update(0.1f);
        CHECK(h.tree.roots[0].local_matrix()[3].x > 2.5f);
        CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 7.5f) < 1e-4f);
        first.set_playing(false);
    }

    void test_controller_does_not_animate_other_assets_or_synthetic_leaves() {
        controller_host h;
        h.add_node(0, 0.0f);
        auto& extra = h.tree.roots[0].add_child();
        extra.node_name = "model/prim";
        h.add_node(0, 90.0f); // another imported asset has the same asset-local index
        h.tree.roots[0].import_instance = 1;
        h.tree.roots[0].children[0].import_instance = 1;
        h.tree.roots[1].import_instance = 2;
        test_node model;
        test_source src;
        src.node_by_source.emplace(0, &model);
        src.animations.push_back({"move",
                                  {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                  {{channel_path::translation, 0, 0}}});
        controller c;
        c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
        c.set_time(0.5f);
        c.update(0.0f);
        CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 5.0f) < 1e-4f);
        CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 90.0f) < 1e-4f);
        CHECK(std::fabs(h.tree.roots[0].children[0].local_matrix()[3].x) < 1e-4f);
    }

    void test_controller_reports_only_actual_transform_changes() {
        controller_host h;
        h.add_node(0, 0.0f);
        h.add_node(0, 0.0f);
        for (auto& node : h.tree.roots) {
            node.import_instance = 1;
        }
        test_node model;
        test_source src;
        src.node_by_source.emplace(0, &model);
        src.animations.push_back({"move",
                                  {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                  {{channel_path::translation, 0, 0}}});
        src.animations.push_back({"constant",
                                  {{{0.0f, 1.0f}, {7.0f, 0.0f, 0.0f, 7.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                  {{channel_path::translation, 0, 0}}});
        controller c;
        c.init(src, h.callbacks(), glm::vec3(3.0f, 0.0f, 0.0f), 1);
        c.set_time(0.5f);
        c.update(0.0f);
        CHECK(h.tree.roots[0].local_matrix()[3].x == 8.0f);
        CHECK(h.tree.roots[1].local_matrix()[3].x == 8.0f);
        auto changes = h.scene_changes;
        CHECK(changes > 0);
        c.update(0.1f); // paused pose still samples, but changes neither target
        CHECK(h.scene_changes == changes);
        // The second target can be edited externally while the sampled time stays fixed.
        glm::mat4 edited = h.tree.roots[1].local_matrix();
        edited[3].x = 99.0f;
        CHECK(h.tree.roots[1].set_local_matrix(edited));
        c.update(0.0f);
        CHECK(h.scene_changes == ++changes);
        CHECK(h.tree.roots[1].local_matrix()[3].x == 8.0f);
        c.set_time(0.25f); // scrub backwards must still invalidate
        c.update(0.0f);
        CHECK(h.scene_changes == ++changes);
        CHECK(h.tree.roots[0].local_matrix()[3].x == 5.5f);
        c.set_time(std::nextafter(std::nextafter(0.25f, 1.0f), 1.0f)); // motion survives TRS rounding
        c.update(0.0f);
        CHECK(h.scene_changes == ++changes);
        CHECK(h.tree.roots[0].local_matrix()[3].x > 5.5f);
        c.set_playing(true);
        c.update(0.1f);
        CHECK(h.scene_changes == ++changes);
        CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 6.5f) < 1e-5f);
        c.select(1);                         // a different clip at the same time can change the pose
        CHECK(h.scene_changes == ++changes); // select resets the previous clip to rest
        c.set_time(0.25f);
        c.update(0.0f);
        CHECK(h.scene_changes == ++changes);
        CHECK(h.tree.roots[0].local_matrix()[3].x == 10.0f);
        c.set_playing(true);
        c.update(0.1f); // time advances, constant channel does not move
        CHECK(h.scene_changes == changes);
        glm::mat4 invalid = h.tree.roots[1].local_matrix();
        invalid[3].x = std::nanf("");
        CHECK(h.tree.roots[1].set_local_matrix(invalid));
        c.update(0.0f); // invalid external data must not compare as an unchanged pose
        CHECK(h.scene_changes == ++changes);
        CHECK(h.tree.roots[1].local_matrix()[3].x == 10.0f);
    }

    void test_controller_morph_history_follows_frames_across_slots() {
        controller_host h;
        h.add_node(0, 0.0f, true);
        h.tree.roots[0].import_instance = 17; // legacy three-argument init infers a single import
        test_node model;
        test_prim p;
        p.vertex["POSITION"].data.resize(sizeof(glm::vec3));
        p.targets.resize(1); // zero deltas still carry a real weight block
        model.meshes.push_back({{p}, {0.1f}});
        test_source src;
        src.node_by_source.emplace(0, &model);
        src.animations.push_back(
            {"weights", {{{0.0f, 1.0f}, {0.0f, 1.0f}, 1, interpolation::linear}}, {{channel_path::weights, 0, 0}}});
        src.animations.push_back({"rest",
                                  {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                  {{channel_path::translation, 0, 0}}});
        controller c;
        c.init(src, h.callbacks(), glm::vec3(0.0f));
        float previous = 0.1f;
        for (std::size_t frame = 0; frame < 4; ++frame) {
            h.slot = frame % 2;
            float const current = 0.2f * static_cast<float>(frame + 1);
            c.set_time(current);
            c.update(0.0f);
            CHECK(std::fabs(h.scratch[h.slot][0] - current) < 1e-4f);
            CHECK(std::fabs(h.scratch[h.slot][1] - previous) < 1e-4f);
            previous = current;
        }
        c.select(1);
        h.slot = 0;
        c.update(0.0f);
        CHECK(std::fabs(h.scratch[0][0] - 0.1f) < 1e-4f);
        CHECK(std::fabs(h.scratch[0][1] - 0.8f) < 1e-4f);
        h.slot = 1;
        c.update(0.0f);
        CHECK(std::fabs(h.scratch[1][1] - 0.1f) < 1e-4f);
    }

    void test_controller_shared_skin_is_instance_independent() {
        controller_host h;
        h.add_node(0, 3.0f, true);
        h.add_node(1, -7.0f, true);
        h.add_node(2, 12.0f);
        h.add_node(0, 25.0f, true); // another runtime instance of the first mesh source
        for (auto& node : h.tree.roots) {
            node.import_instance = 1;
        }
        h.add_node(2, 80.0f); // background joint index collides, but is a different import
        h.tree.roots.back().import_instance = 2;
        test_node mesh1, mesh2, joint;
        mesh1.skin_index = 1;
        mesh2.skin_index = 1;
        test_source src;
        src.node_by_source = {{0, &mesh1}, {1, &mesh2}, {2, &joint}};
        src.skins.push_back({"unused", {2}, {glm::mat4(1.0f)}});
        src.skins.push_back({"shared", {2}, {glm::translate(glm::mat4(1.0f), glm::vec3(-2.0f, 0.0f, 0.0f))}});
        controller c;
        c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
        CHECK(c.skin_rig_count() == 2);
        CHECK(!c.joint_world(0, 0).has_value());
        for (int frame = 0; frame < 2; ++frame) {
            CHECK(h.tree.roots[1].set_local_matrix(
                glm::translate(glm::mat4(1.0f), glm::vec3(-7.0f + static_cast<float>(frame), 0.0f, 0.0f)) *
                glm::rotate(glm::mat4(1.0f), 0.3f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 1.0f))));
            c.update(0.0f);
            auto const joint_world = c.joint_world(1, 0);
            CHECK(joint_world.has_value());
            if (joint_world) {
                CHECK(std::fabs((*joint_world)[3].x - 12.0f) < 1e-4f);
            }
            for (std::size_t mesh : {std::size_t(0), std::size_t(1), std::size_t(3)}) {
                auto const* leaf = static_cast<deren::engine::primitive*>(h.tree.roots[mesh].primitive_leaf.get());
                CHECK(leaf->push.skin_base < h.matrices.size());
                if (leaf->push.skin_base >= h.matrices.size()) {
                    continue;
                }
                // This is the shader's actual `skin * position` chain; the mesh's world is applied
                // on top of it by `push.model`. The block is instance independent: it deforms in the
                // asset's bind space (relative to the joint's bind product), so the same vertex must
                // always land on the same asset-space point no matter which mesh world draws it.
                glm::vec4 const local = h.matrices[leaf->push.skin_base] * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
                CHECK(std::fabs(local.x - 1.0f) < 1e-4f);
                CHECK(std::fabs(local.y) < 1e-4f);
                CHECK(std::fabs(local.z) < 1e-4f);
            }
        }
    }

    void test_cross_fade_advances_the_destination() {
        controller_host host;
        host.add_node(0, 0.0f, true);
        test_node model;
        test_source source;
        source.node_by_source.emplace(0, &model);
        source.animations.push_back({"strike",
                                     {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 8.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                     {{channel_path::translation, 0, 0}}});
        source.animations.push_back({"walk",
                                     {{{0.0f, 1.0f}, {2.0f, 0.0f, 0.0f, 8.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                     {{channel_path::translation, 0, 0}}});
        controller player;
        player.init(source, host.callbacks(), glm::vec3(0.0f));
        player.set_time(1.0f);
        player.update(0.0f);
        player.cross_fade(1, 0.5f);
        player.set_playing(true);
        player.update(0.0f);
        CHECK(std::fabs(host.tree.roots[0].local_matrix()[3].x - 8.0f) < 1e-4f);
        player.update(0.25f);
        CHECK(std::fabs(host.tree.roots[0].local_matrix()[3].x - 5.75f) < 1e-4f);
        player.update(0.25f);
        CHECK(std::fabs(host.tree.roots[0].local_matrix()[3].x - 5.0f) < 1e-4f);
    }

    void test_skin_palette_excludes_moving_placement() {
        controller_host host;
        auto& placement = host.tree.add_root();
        CHECK(placement.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.0f, 0.0f))));
        auto& mesh = placement.add_child();
        mesh.import_instance = 13;
        mesh.source_index = 0;
        mesh.primitive_leaf = std::make_unique<cpu_primitive>();
        auto& joint = placement.add_child();
        joint.import_instance = 13;
        joint.source_index = 1;
        CHECK(joint.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f))));

        test_node source_mesh, source_joint;
        source_mesh.skin_index = 0;
        test_source source;
        source.node_by_source = {{0, &source_mesh}, {1, &source_joint}};
        source.skins.push_back({"skin", {1}, {glm::translate(glm::mat4(1.0f), glm::vec3(-2.0f, 0.0f, 0.0f))}});
        controller player;
        player.init(source, host.callbacks(), glm::vec3(0.0f), 13);
        player.update(0.0f);

        CHECK(placement.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 4.0f, 7.0f)) *
                                         glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                                         glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 1.0f, 3.0f))));
        player.update(0.0f);
        auto const* leaf = static_cast<deren::engine::primitive*>(placement.children[0].primitive_leaf.get());
        glm::vec4 const vertex(1.0f, 0.0f, 0.0f, 1.0f);
        auto const moved = host.matrices.at(leaf->push.skin_base) * vertex;
        CHECK(glm::length(moved - vertex) < 1e-4f);
        auto const world = player.joint_world(0, 0);
        CHECK(world.has_value());
        if (world) {
            CHECK(glm::length((*world)[3] - placement.local_matrix() * placement.children[1].local_matrix()[3]) < 1e-4f);
        }
    }

    void test_controller_local_revision_contract() {
        // Every target is sampled independently: a change in the first target cannot short-circuit later ones.
        {
            controller_host h;
            h.add_node(0, 0.0f);
            h.add_node(1, 0.0f);
            for (auto& node : h.tree.roots) {
                node.import_instance = 1;
            }
            test_node first_model, second_model;
            test_source src;
            src.node_by_source = {{0, &first_model}, {1, &second_model}};
            src.animations.push_back({"move",
                                      {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}, {channel_path::translation, 0, 1}}});
            controller c;
            c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
            c.set_time(0.5f);
            c.update(0.0f);
            CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 5.0f) < 1e-4f);
            CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 5.0f) < 1e-4f);
            CHECK(h.tree.roots[0].local_revision() == 1);
            CHECK(h.tree.roots[1].local_revision() == 1);
            auto changes = h.scene_changes;

            c.update(0.0f); // paused, same sampled pose
            CHECK(h.tree.roots[0].local_revision() == 1);
            CHECK(h.tree.roots[1].local_revision() == 1);
            CHECK(h.scene_changes == changes);

            glm::mat4 edited0 = h.tree.roots[0].local_matrix();
            edited0[3].x = 99.0f;
            CHECK(h.tree.roots[0].set_local_matrix(edited0));
            glm::mat4 edited1 = h.tree.roots[1].local_matrix();
            edited1[3].x = 101.0f;
            CHECK(h.tree.roots[1].set_local_matrix(edited1));
            auto const rev0 = h.tree.roots[0].local_revision();
            auto const rev1 = h.tree.roots[1].local_revision();
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == rev0 + 1);
            CHECK(h.tree.roots[1].local_revision() == rev1 + 1);
            CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 5.0f) < 1e-4f);
            CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 5.0f) < 1e-4f);
            CHECK(h.scene_changes == changes + 1);

            glm::mat4 only_second = h.tree.roots[1].local_matrix();
            only_second[3].x = 222.0f;
            CHECK(h.tree.roots[1].set_local_matrix(only_second));
            changes = h.scene_changes;
            auto const first_rev = h.tree.roots[0].local_revision();
            auto const second_rev = h.tree.roots[1].local_revision();
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == first_rev);
            CHECK(h.tree.roots[1].local_revision() == second_rev + 1);
            CHECK(h.scene_changes == changes + 1);

            c.set_playing(false);
            changes = h.scene_changes;
            auto const paused0 = h.tree.roots[0].local_revision();
            auto const paused1 = h.tree.roots[1].local_revision();
            c.update(0.25f);
            CHECK(h.tree.roots[0].local_revision() == paused0);
            CHECK(h.tree.roots[1].local_revision() == paused1);
            CHECK(h.scene_changes == changes);

            glm::mat4 paused_external = h.tree.roots[1].local_matrix();
            paused_external[3].x = 333.0f;
            CHECK(h.tree.roots[1].set_local_matrix(paused_external));
            CHECK(h.tree.roots[1].local_revision() == paused1 + 1);
            c.set_playing(true);
            c.update(0.0f);
            CHECK(h.tree.roots[1].local_revision() == paused1 + 2);
            CHECK(std::fabs(h.tree.roots[1].local_matrix()[3].x - 5.0f) < 1e-4f);
        }

        // A constant channel keeps publishing every frame without bumping revision after the first sample.
        {
            controller_host h;
            h.add_node(0, 0.0f);
            h.tree.roots[0].import_instance = 1;
            test_node model;
            test_source src;
            src.node_by_source.emplace(0, &model);
            src.animations.push_back({"constant",
                                      {{{0.0f, 1.0f}, {7.0f, 0.0f, 0.0f, 7.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}}});
            controller c;
            c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
            c.set_time(0.0f);
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == 1);
            auto changes = h.scene_changes;
            c.set_playing(true);
            for (int frame = 0; frame < 4; ++frame) {
                c.update(0.1f);
            }
            CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 7.0f) < 1e-4f);
            CHECK(h.tree.roots[0].local_revision() == 1);
            CHECK(h.scene_changes == changes);
        }

        // Clip switching resets to the base pose and samples the new clip, bumping only on actual changes.
        {
            controller_host h;
            h.add_node(0, 0.0f);
            h.tree.roots[0].import_instance = 1;
            test_node model;
            test_source src;
            src.node_by_source.emplace(0, &model);
            src.animations.push_back({"base",
                                      {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}}});
            src.animations.push_back({"offset",
                                      {{{0.0f, 1.0f}, {7.0f, 0.0f, 0.0f, 7.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}}});
            controller c;
            c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
            c.set_time(0.0f);
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == 0);
            auto changes = h.scene_changes;

            c.select(1); // reset to base 0: matrix unchanged, existing notification retained
            CHECK(h.tree.roots[0].local_revision() == 0);
            CHECK(h.scene_changes == changes + 1);
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == 1);
            CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 7.0f) < 1e-4f);
            CHECK(h.scene_changes == changes + 2);

            changes = h.scene_changes;
            c.select(0); // reset to base 0: matrix changes
            CHECK(h.tree.roots[0].local_revision() == 2);
            CHECK(h.tree.roots[0].local_matrix()[3].x == 0.0f);
            CHECK(h.scene_changes == changes + 1);
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == 2);
            CHECK(h.scene_changes == changes + 1);

            changes = h.scene_changes;
            c.select(1); // reset to base 0 again: matrix unchanged, notification still retained
            CHECK(h.tree.roots[0].local_revision() == 2);
            CHECK(h.scene_changes == changes + 1);
            c.update(0.0f);
            CHECK(h.tree.roots[0].local_revision() == 3);
            CHECK(h.scene_changes == changes + 2);
        }

        // Rebind follows moved nodes after a structural edit, and a removed target is skipped safely.
        {
            controller_host h;
            h.add_node(0, 0.0f);
            h.tree.roots[0].import_instance = 1;
            entity const first_id = h.tree.roots[0].node_id();
            test_node model;
            test_source src;
            src.node_by_source.emplace(0, &model);
            src.animations.push_back({"move",
                                      {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}}});
            controller c;
            c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
            for (int i = 0; i < 32; ++i) {
                h.add_node(99, 50.0f + static_cast<float>(i));
            }
            c.rebind();
            c.set_time(0.5f);
            c.update(0.0f);
            scene_node* const moved = h.tree.find_node(first_id);
            CHECK(moved != nullptr);
            if (moved != nullptr) {
                CHECK(std::fabs(moved->local_matrix()[3].x - 5.0f) < 1e-4f);
                CHECK(moved->local_revision() == 1);
            }
            for (std::size_t i = 1; i < h.tree.roots.size(); ++i) {
                CHECK(h.tree.roots[i].local_matrix()[3].x == 50.0f + static_cast<float>(i - 1));
                CHECK(h.tree.roots[i].local_revision() == 1);
            }

            CHECK(h.tree.destroy_node(first_id));
            h.add_node(0, 0.0f);
            h.tree.roots.back().import_instance = 1;
            entity const replacement_id = h.tree.roots.back().node_id();
            c.rebind();
            c.set_time(0.5f);
            c.update(0.0f);
            scene_node* const replacement = h.tree.find_node(replacement_id);
            CHECK(replacement != nullptr);
            if (replacement != nullptr) {
                CHECK(std::fabs(replacement->local_matrix()[3].x - 5.0f) < 1e-4f);
                CHECK(replacement->local_revision() == 1);
            }
        }
        {
            controller_host h;
            h.add_node(0, 0.0f);
            h.add_node(1, 0.0f);
            for (auto& node : h.tree.roots) {
                node.import_instance = 1;
            }
            test_node first_model, second_model;
            test_source src;
            src.node_by_source = {{0, &first_model}, {1, &second_model}};
            src.animations.push_back({"both",
                                      {{{0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f}, 3, interpolation::linear}},
                                      {{channel_path::translation, 0, 0}, {channel_path::translation, 0, 1}}});
            controller c;
            c.init(src, h.callbacks(), glm::vec3(0.0f), 1);
            entity const removed_id = h.tree.roots[1].node_id();
            CHECK(h.tree.destroy_node(removed_id));
            c.rebind();
            c.set_time(0.5f);
            c.update(0.0f);
            CHECK(h.tree.roots.size() == 1);
            CHECK(std::fabs(h.tree.roots[0].local_matrix()[3].x - 5.0f) < 1e-4f);
            CHECK(h.tree.roots[0].local_revision() == 1);
        }
    }

    [[nodiscard]] bool approx(float a, float b, float const eps = 1e-4f) {
        return std::fabs(a - b) <= eps;
    }
    [[nodiscard]] bool approx(glm::vec3 const& a, glm::vec3 const& b, float const eps = 1e-4f) {
        return approx(a.x, b.x, eps) && approx(a.y, b.y, eps) && approx(a.z, b.z, eps);
    }
    [[nodiscard]] bool approx(glm::quat const& a, glm::quat const& b, float const eps = 1e-4f) {
        return approx(a.w, b.w, eps) && approx(a.x, b.x, eps) && approx(a.y, b.y, eps) && approx(a.z, b.z, eps);
    }

    void test_camera_world_lookup_selects_the_requested_import() {
        deren::engine::scene_tree::scene tree;
        auto& background = tree.add_root();
        background.import_instance = 2;
        CHECK(background.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(100.0f, 0.0f, 0.0f))));
        auto& background_camera = background.add_child();
        background_camera.import_instance = 2;
        background_camera.source_index = 7;
        CHECK(background_camera.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f))));

        auto& model = tree.add_root();
        model.import_instance = 1;
        CHECK(model.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(10.0f, 20.0f, 30.0f)) *
                                     glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f))));
        auto& parent = model.add_child();
        parent.import_instance = 1;
        CHECK(parent.set_local_matrix(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 4.0f))));
        auto& camera = parent.add_child();
        camera.import_instance = 1;
        camera.source_index = 7;
        CHECK(camera.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f))));

        glm::mat4 world(1.0f);
        CHECK(deren::engine::scene_tree::find_world(tree, 1, 7, world));
        CHECK(approx(glm::vec3(world[3]), glm::vec3(4.0f, 22.0f, 42.0f)));
        CHECK(approx(glm::vec3(world[0]), glm::vec3(0.0f, 2.0f, 0.0f)));
        CHECK(approx(glm::vec3(world[1]), glm::vec3(-3.0f, 0.0f, 0.0f)));
        CHECK(approx(glm::vec3(world[2]), glm::vec3(0.0f, 0.0f, 4.0f)));
        CHECK(deren::engine::scene_tree::find_world(tree, 2, 7, world));
        CHECK(approx(glm::vec3(world[3]), glm::vec3(101.0f, 0.0f, 0.0f)));
        CHECK(!deren::engine::scene_tree::find_world(tree, 3, 7, world));
        CHECK(approx(glm::vec3(world[3]), glm::vec3(101.0f, 0.0f, 0.0f)));
        CHECK(!deren::engine::scene_tree::find_world(tree, 1, 8, world));
    }

    void test_linear_translation_interpolates_and_clamps() {
        sampler const s = {.times = {0.0f, 2.0f},
                           .values = {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f},
                           .per_key = 3,
                           .interp = interpolation::linear};
        channel_sample const mid = sample_channel(s, channel_path::translation, 1.0f);
        CHECK(mid.valid);
        CHECK(approx(mid.vec3, glm::vec3(5.0f, 0.0f, 0.0f)));
        // t outside the keyframe range clamps to the nearest key
        CHECK(approx(sample_channel(s, channel_path::translation, -1.0f).vec3, glm::vec3(0.0f, 0.0f, 0.0f)));
        CHECK(approx(sample_channel(s, channel_path::translation, 3.0f).vec3, glm::vec3(10.0f, 0.0f, 0.0f)));
    }

    void test_step_holds_previous_keyframe() {
        sampler const s = {.times = {0.0f, 2.0f},
                           .values = {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f},
                           .per_key = 3,
                           .interp = interpolation::step};
        CHECK(approx(sample_channel(s, channel_path::translation, 1.0f).vec3,
                     glm::vec3(0.0f, 0.0f, 0.0f))); // holds the first key
        CHECK(approx(sample_channel(s, channel_path::translation, 2.0f).vec3,
                     glm::vec3(10.0f, 0.0f, 0.0f))); // last key at the end
    }

    void test_rotation_linear_slerps_and_normalizes() {
        // keyframe values are stored (x, y, z, w): identity -> +90 degrees around Y
        sampler const s = {
            .times = {0.0f, 1.0f},
            .values = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.70710678f, 0.0f, 0.70710678f},
            .per_key = 4,
            .interp = interpolation::linear,
        };
        channel_sample const q0 = sample_channel(s, channel_path::rotation, 0.0f);
        CHECK(approx(q0.quat, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
        // half-way = 45 degrees around Y: y = sin(22.5), w = cos(22.5)
        channel_sample const mid = sample_channel(s, channel_path::rotation, 0.5f);
        CHECK(approx(mid.quat.y, 0.38268343f, 1e-3f));
        CHECK(approx(mid.quat.w, 0.92387953f, 1e-3f));
        CHECK(approx(glm::length(mid.quat), 1.0f, 1e-4f)); // always normalized
        channel_sample const q1 = sample_channel(s, channel_path::rotation, 1.0f);
        CHECK(approx(q1.quat, glm::quat(0.70710678f, 0.0f, 0.70710678f, 0.0f)));
    }

    void test_weights_linear_per_target_scalars() {
        sampler const s = {
            .times = {0.0f, 1.0f}, .values = {0.0f, 0.0f, 1.0f, 0.5f}, .per_key = 2, .interp = interpolation::linear};
        channel_sample const mid = sample_channel(s, channel_path::weights, 0.5f);
        CHECK(mid.valid);
        CHECK(mid.scalars.size() == 2);
        CHECK(approx(mid.scalars[0], 0.5f));
        CHECK(approx(mid.scalars[1], 0.25f));
    }

    void test_cubic_translation_matches_lerp_for_zero_tangents() {
        // per cubic key: [in tangent (3), value (3), out tangent (3)]
        sampler const s = {
            .times = {0.0f, 1.0f},
            .values =
                {
                    0.0f,
                    0.0f,
                    0.0f,
                    2.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    5.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                },
            .per_key = 3,
            .interp = interpolation::cubic_spline,
        };
        channel_sample const mid = sample_channel(s, channel_path::translation, 0.5f);
        CHECK(mid.valid);
        CHECK(approx(mid.vec3.x, 3.5f)); // zero tangents reduce the Hermite spline to a lerp
    }

    void test_sample_node_merges_channels_onto_base_pose() {
        clip const c = {
            .name = "test",
            .samplers = {sampler{.times = {0.0f, 1.0f},
                                 .values = {0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0.0f},
                                 .per_key = 3,
                                 .interp = interpolation::linear}},
            .channels = {channel{.path = channel_path::translation, .sampler = 0, .target_node = 0}},
        };
        node_pose const base = {.translation = glm::vec3(1.0f, 2.0f, 3.0f)};

        node_pose const posed = sample_node(c, 0, base, 0.5f);
        CHECK(posed.any_channel);
        CHECK(posed.any_transform);
        CHECK(approx(posed.translation, glm::vec3(2.0f, 0.0f, 0.0f)));    // base overridden by the channel
        CHECK(approx(posed.rotation, glm::quat(1.0f, 0.0f, 0.0f, 0.0f))); // untouched paths keep the base
        CHECK(posed.weights.empty());

        node_pose const untouched = sample_node(c, 1, base, 0.5f); // node without a channel
        CHECK(!untouched.any_channel);
        CHECK(approx(untouched.translation, base.translation));
    }

    void test_broken_samplers_report_invalid() {
        sampler const empty = {.times = {}, .values = {}, .per_key = 3, .interp = interpolation::linear};
        CHECK(!sample_channel(empty, channel_path::translation, 0.0f).valid);
        sampler const short_values = {.times = {0.0f, 1.0f}, .values = {1.0f}, .per_key = 3, .interp = interpolation::linear};
        CHECK(!sample_channel(short_values, channel_path::translation, 0.5f).valid);
    }

    // --- deren.engine.animation.mmd_motion (VMD) ------------------------------------------------
    // The two format details below are the ones that fail silently on a real file, so the
    // synthetic motion writes decoys exactly where a wrong reader would look: bytes 2 and 3 of
    // the interpolation block (which hold the physics flags, not Z's and R's first control
    // point) and the 9-byte property-keyframe header that precedes the IK state list.

    /** @brief a minimal well-formed VMD 0002 motion, built byte by byte */
    [[nodiscard]] deren::utility::vessel::vector<std::uint8_t> build_vmd() {
        deren::utility::vessel::vector<std::uint8_t> d;
        auto push = [&d](std::size_t const count, std::uint8_t const value) {
            for (std::size_t i = 0; i < count; ++i) {
                d.push_back(value);
            }
        };
        auto text = [&d](std::string_view const s, std::size_t const width) {
            for (char const c : s) {
                d.push_back(static_cast<std::uint8_t>(c));
            }
            for (std::size_t i = s.size(); i < width; ++i) {
                d.push_back(0);
            }
        };
        auto u32 = [&d](std::uint32_t const value) {
            d.push_back(static_cast<std::uint8_t>(value & 0xffu));
            d.push_back(static_cast<std::uint8_t>((value >> 8u) & 0xffu));
            d.push_back(static_cast<std::uint8_t>((value >> 16u) & 0xffu));
            d.push_back(static_cast<std::uint8_t>((value >> 24u) & 0xffu));
        };
        auto f32 = [&u32](float const value) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            u32(bits);
        };
        // MMD's default linear curve on all four channels, at the offsets the format uses; the
        // physics flags are decoys that a uniform-stride reader would mistake for Z and R.
        auto interp_block = [&](std::uint8_t const physics_lo, std::uint8_t const physics_hi) {
            deren::utility::vessel::vector<std::uint8_t> block(64, 0);
            block[0] = 20;
            block[4] = 20;
            block[8] = 107;
            block[12] = 107; // X
            block[1] = 20;
            block[5] = 20;
            block[9] = 107;
            block[13] = 107; // Y
            block[17] = 20;
            block[6] = 20;
            block[10] = 107;
            block[14] = 107; // Z
            block[18] = 20;
            block[7] = 20;
            block[11] = 107;
            block[15] = 107; // R
            block[2] = physics_lo;
            block[3] = physics_hi;
            for (std::uint8_t const byte : block) {
                d.push_back(byte);
            }
        };
        auto bone = [&](std::string_view const n, std::uint32_t const frame, float const px, float const py, float const pz) {
            text(n, 15);
            u32(frame);
            f32(px);
            f32(py);
            f32(pz);
            f32(0.0f);
            f32(0.0f);
            f32(0.0f);
            f32(1.0f); // identity quaternion, stored x, y, z, w
            interp_block(5, 6);
        };
        auto morph = [&](std::string_view const n, std::uint32_t const frame, float const weight) {
            text(n, 15);
            u32(frame);
            f32(weight);
        };

        text("Vocaloid Motion Data 0002", 30);
        text("test_model", 20);
        u32(3); // bone keyframes
        bone("B0", 0, 0.0f, 0.0f, 0.0f);
        bone("B0", 10, 1.0f, 2.0f, 3.0f);
        bone("B1", 0, 0.0f, 0.0f, 0.0f);
        u32(2); // morph keyframes
        morph("M0", 0, 0.0f);
        morph("M0", 10, 1.0f);
        u32(0);     // camera keyframes
        u32(0);     // light keyframes
        u32(0);     // self-shadow keyframes
        u32(1);     // property keyframes
        u32(7);     //   frame
        push(1, 1); // visible
        u32(1);     //   IK state count
        text("IK0", 20);
        push(1, 1); //   IK enabled
        return d;
    }

    void test_mmd_motion_parses_synthetic_vmd() {
        std::optional<mmd_motion> const parsed = parse_mmd_motion(build_vmd());
        CHECK(parsed.has_value());
        if (!parsed.has_value()) {
            return;
        }
        mmd_motion const& m = *parsed;

        CHECK(m.model_name == "test_model");
        // the last section must consume the file exactly; a nonzero count here means the parse
        // walked the sections wrongly and quietly left bytes behind
        CHECK(m.unparsed_bytes == 0);
        CHECK(m.bones.size() == 2);
        CHECK(m.bones[0].name == "B0");
        CHECK(m.bones[0].keys.size() == 2);
        CHECK(m.bones[1].name == "B1");
        CHECK(m.last_frame == 10);
        CHECK(m.morphs.size() == 1);
        CHECK(m.morphs[0].keys.size() == 2);

        // bytes 2 and 3 of the block are the physics flags, so Z's and R's first control point
        // live at 17 and 18; the decoys in bytes 2 and 3 fail these CHECKs if a reader goes back
        // to reading every channel at a uniform stride
        mmd_bone_key const& key = m.bones[0].keys[0];
        float const lo = 20.0f / 127.0f;
        float const hi = 107.0f / 127.0f;
        CHECK(approx(key.ease_x.x1, lo));
        CHECK(approx(key.ease_y.x1, lo));
        CHECK(approx(key.ease_z.x1, lo));
        CHECK(approx(key.ease_r.x1, lo));
        CHECK(approx(key.ease_x.y1, lo));
        CHECK(approx(key.ease_z.y1, lo));
        CHECK(approx(key.ease_x.x2, hi));
        CHECK(approx(key.ease_y.x2, hi));
        CHECK(approx(key.ease_z.x2, hi));
        CHECK(approx(key.ease_r.x2, hi));
        CHECK(approx(key.ease_x.y2, hi));
        CHECK(approx(key.ease_z.y2, hi));
        CHECK(key.physics_flags == 0x0605u);

        // the IK list is preceded by a property keyframe header (frame, visibility, state count)
        // and its names are 20 bytes wide; a bare "count then 21-byte records" reader reports a
        // garbage name and an impossible frame number here
        CHECK(m.ik.size() == 1);
        CHECK(m.ik[0].name == "IK0");
        CHECK(m.ik[0].frame == 7);
        CHECK(m.ik[0].enabled);

        // default-linear easing is symmetric, so frame 5 sits exactly halfway between the keys
        mmd_pose pose;
        CHECK(m.sample_bone("B0", 5.0f, pose));
        CHECK(approx(pose.translation, glm::vec3(0.5f, 1.0f, 1.5f)));
        CHECK(approx(pose.rotation, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
        CHECK(m.sample_bone("B0", -5.0f, pose));
        CHECK(approx(pose.translation, glm::vec3(0.0f)));
        CHECK(m.sample_bone("B0", 100.0f, pose));
        CHECK(approx(pose.translation, glm::vec3(1.0f, 2.0f, 3.0f)));
        CHECK(!m.sample_bone("missing", 0.0f, pose));

        CHECK(approx(m.sample_morph("M0", 5.0f), 0.5f));
        CHECK(approx(m.sample_morph("missing", 5.0f), 0.0f));
    }

    void test_mmd_bezier_solver() {
        mmd_bezier const linear = mmd_bezier::linear();
        CHECK(approx(linear.evaluate(0.0f), 0.0f));
        CHECK(approx(linear.evaluate(1.0f), 1.0f));
        CHECK(approx(linear.evaluate(0.5f), 0.5f));
        // A curve the test motion does not contain: every key in the real motion is default
        // linear, so the solver is pinned here against values cross-checked with an independent
        // double-precision implementation.
        mmd_bezier const curve{0.1f, 0.9f, 0.9f, 0.1f};
        CHECK(approx(curve.evaluate(0.5f), 0.5f, 1e-6f));
        CHECK(approx(curve.evaluate(0.25f), 0.44682231f, 1e-6f));
        CHECK(approx(curve.evaluate(0.75f), 0.55317769f, 1e-6f));
    }

    void test_mmd_motion_rejects_bad_input() {
        deren::utility::vessel::vector<std::uint8_t> const valid = build_vmd();
        CHECK(!parse_mmd_motion(deren::utility::vessel::vector<std::uint8_t>{}).has_value());

        deren::utility::vessel::vector<std::uint8_t> wrong_signature = valid;
        wrong_signature[0] = 'X';
        CHECK(!parse_mmd_motion(wrong_signature).has_value());

        // Every prefix must either be rejected or parse cleanly; a prefix that is accepted with
        // bytes left over would mean the section walk had silently gone wrong.
        for (std::size_t cut = 0; cut < valid.size(); cut += 7) {
            deren::utility::vessel::vector<std::uint8_t> const truncated(valid.begin(),
                                                                         valid.begin() + static_cast<std::ptrdiff_t>(cut));
            std::optional<mmd_motion> const r = parse_mmd_motion(truncated);
            CHECK(!r.has_value() || r->unparsed_bytes == 0);
        }

        // trailing bytes are reported rather than ignored, so a malformed file cannot look clean
        deren::utility::vessel::vector<std::uint8_t> padded = valid;
        padded.push_back(0);
        padded.push_back(0);
        padded.push_back(0);
        std::optional<mmd_motion> const r = parse_mmd_motion(padded);
        CHECK(r.has_value());
        CHECK(r.has_value() && r->unparsed_bytes == 3);
    }

    // The 20 MB motion this parser was written against lives outside the repo, so the check that
    // needs it is opt-in: set VR_MMD_MOTION to its path to run it.
    void test_mmd_motion_real_file_when_available() {
#if defined(_MSC_VER)
        // MSVC's <cstdlib> marks std::getenv deprecated (C4996, an error under /WX), so the MSVC build asks the
        // same question with its secure twin and receives the copy the CRT hands back; clang keeps std::getenv below.
        char* value = nullptr;
        std::size_t value_size = 0;
        if (_dupenv_s(&value, &value_size, "VR_MMD_MOTION") != 0) {
            value = nullptr;
        }
        deren::utility::vessel::string const value_text =
            value == nullptr ? deren::utility::vessel::string{} : deren::utility::vessel::string(value);
        std::free(value);
        char const* const path = value_text.empty() ? nullptr : value_text.c_str();
#else
        char const* const path = std::getenv("VR_MMD_MOTION");
#endif
        if (path == nullptr || *path == '\0') {
            deren::vk_test::write_line("  (VR_MMD_MOTION is not set - the real-motion check was skipped)");
            return;
        }
        std::optional<mmd_motion> const m = load_mmd_motion(path);
        CHECK_MSG(m.has_value(), "VR_MMD_MOTION is set but the file could not be parsed");
        if (!m.has_value()) {
            return;
        }
        std::size_t bone_keys = 0;
        for (auto const& track : m->bones) {
            bone_keys += track.keys.size();
        }
        std::size_t morph_keys = 0;
        for (auto const& track : m->morphs) {
            morph_keys += track.keys.size();
        }
        CHECK(m->bones.size() == 168);
        CHECK(bone_keys == 193525);
        CHECK(m->morphs.size() == 29);
        CHECK(morph_keys == 3349);
        CHECK(m->last_frame == 3954);
        CHECK(m->unparsed_bytes == 0);
        CHECK(m->ik.size() == 4);

        // Every alias entry must match a bone in the real motion. This is the check that catches a
        // mistyped byte in the alias table: the synthetic test only compares the table with a file
        // built from the same table, so it would agree with itself.
        deren::utility::vessel::vector<deren::utility::vessel::string> aliased;
        aliased.reserve(mmd_bone_aliases().size());
        for (mmd_bone_alias const& alias : mmd_bone_aliases()) {
            aliased.emplace_back(alias.joint_name);
        }
        mmd_retarget const retarget = build_mmd_retarget(*m, aliased);
        CHECK(mmd_bone_aliases().size() == 90);
        CHECK(retarget.mapped == mmd_bone_aliases().size());
        CHECK(retarget.unmapped == m->bones.size() - mmd_bone_aliases().size());
    }

    void test_mmd_name_escape_is_an_unambiguous_literal() {
        // 右足ＩＫ in Shift-JIS. The byte right after the first escape is 'E', itself a literal hex
        // digit, so without a separator the two merge into the single escape 0x89E - which is
        // exactly what a retarget table generated from this output would then contain.
        deren::utility::vessel::string const raw("\x89\x45\x91\xab\x82\x68\x82\x6a", 8);
        auto const escaped = escape_mmd_name(raw);
        CHECK(escaped == "\\x89\"\"E\\x91\\xab\\x82h\\x82j");

        // The invariant behind that one case: no escape may be followed by a literal hex digit.
        // An escape spans i..i+3, so the character after it is at i+4.
        for (std::size_t i = 0; i + 4 < escaped.size(); ++i) {
            if (escaped[i] != '\\' || escaped[i + 1] != 'x') {
                continue;
            }
            char const after = escaped[i + 4];
            bool const hex = (after >= '0' && after <= '9') || (after >= 'a' && after <= 'f') || (after >= 'A' && after <= 'F');
            CHECK(!hex);
        }
    }

    /** @brief a VMD holding one keyframe per given bone name and nothing else */
    [[nodiscard]] deren::utility::vessel::vector<std::uint8_t>
    build_vmd_named(deren::utility::vessel::vector<deren::utility::vessel::string> const& names) {
        deren::utility::vessel::vector<std::uint8_t> d;
        auto text = [&d](std::string_view const s, std::size_t const width) {
            for (char const c : s) {
                d.push_back(static_cast<std::uint8_t>(c));
            }
            for (std::size_t i = s.size(); i < width; ++i) {
                d.push_back(0);
            }
        };
        auto u32 = [&d](std::uint32_t const value) {
            for (int32_t byte = 0; byte < 4; ++byte) {
                d.push_back(static_cast<std::uint8_t>((value >> (8 * byte)) & 0xffu));
            }
        };
        // position and weight fields are floats: writing an integer into one stores its bit
        // pattern (u32(1) reads back as 1.4e-45), which looks like a zero and not like a mistake
        auto f32 = [&u32](float const value) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            u32(bits);
        };
        text("Vocaloid Motion Data 0002", 30);
        text("named", 20);
        u32(static_cast<std::uint32_t>(names.size()));
        std::uint32_t frame = 0;
        for (auto const& name : names) {
            text(name, 15);
            u32(frame);                             // frame: one key per entry, 30 frames apart
            f32(static_cast<float>(frame) / 30.0f); // position x advances with the frame
            u32(0);
            u32(0);
            u32(0);
            u32(0);
            u32(0);
            u32(0x3f800000u); // rotation x, y, z, w = 0, 0, 0, 1
            frame += 30u;
            for (int32_t byte = 0; byte < 64; ++byte) {
                d.push_back(0); // interpolation block
            }
        }
        u32(0); // morph keyframes
        u32(0); // camera keyframes
        u32(0); // light keyframes
        u32(0); // self-shadow keyframes
        u32(0); // property keyframes
        return d;
    }

    void test_mmd_retarget_resolves_by_alias() {
        // センター, 頭, 首 - the third one deliberately has no joint to land on
        deren::utility::vessel::vector<std::uint8_t> const bytes = build_vmd_named({
            deren::utility::vessel::string("\x83\x5a\x83\x93\x83\x5e\x81\x5b", 8), // センター
            deren::utility::vessel::string("\x93\xaa", 2),                         // 頭
            deren::utility::vessel::string("\x8e\xf1", 2),                         // 首
        });
        std::optional<mmd_motion> const motion = parse_mmd_motion(bytes);
        CHECK(motion.has_value());
        if (!motion.has_value()) {
            return;
        }
        // order matters: the joint index is the position in this list, not the alias table's
        deren::utility::vessel::vector<deren::utility::vessel::string> const joints = {"head", "center"};
        mmd_retarget const retarget = build_mmd_retarget(*motion, joints);

        CHECK(retarget.joint_of_bone.size() == 3);
        CHECK(retarget.joint_of(0) == 1);  // センター -> joints[1]
        CHECK(retarget.joint_of(1) == 0);  // 頭 -> joints[0]
        CHECK(retarget.joint_of(2) == -1); // 首 -> mmd_neck, which the skeleton does not have
        CHECK(retarget.mapped == 2);
        CHECK(retarget.unmapped == 1);
        CHECK(retarget.unresolved_bones.size() == 1);
        CHECK(!retarget.unresolved_bones.empty() && retarget.unresolved_bones[0] == 2);
        CHECK(retarget.joint_of(99) == -1); // out of range reads as unmapped, never out of bounds

        // a skeleton whose joints carry none of the alias names maps nothing, and says so
        mmd_retarget const empty = build_mmd_retarget(*motion, {"nope_a", "nope_b"});
        CHECK(empty.mapped == 0);
        CHECK(empty.unmapped == 3);
        CHECK(empty.joint_of(0) == -1);
    }
    void test_mmd_bake_feeds_the_controller() {
        // センター twice: frame 0 at x=0 and frame 30 at x=1, so the bake has a span to sample
        deren::utility::vessel::string const centre("\x83\x5a\x83\x93\x83\x5e\x81\x5b", 8);
        deren::utility::vessel::vector<std::uint8_t> const bytes = build_vmd_named({centre, centre});
        std::optional<mmd_motion> const motion = parse_mmd_motion(bytes);
        CHECK(motion.has_value());
        if (!motion.has_value()) {
            return;
        }
        mmd_retarget const retarget = build_mmd_retarget(*motion, {"center"});
        CHECK(retarget.mapped == 1);

        clip const baked = bake_mmd_clip(*motion, retarget);
        CHECK(baked.samplers.size() == 2); // translation and rotation
        CHECK(baked.channels.size() == 2);
        if (baked.samplers.size() != 2 || baked.channels.size() != 2) {
            return; // indexing below would read out of bounds and segfault rather than fail
        }
        CHECK(baked.channels[0].target_node == 0); // the joint the retarget resolved
        CHECK(baked.channels[1].target_node == 0);
        CHECK(baked.channels[0].path == channel_path::translation);
        CHECK(baked.channels[1].path == channel_path::rotation);
        // frame 30 is 1.0 s at MMD's source rate, so 0..30 is 31 samples one frame apart
        CHECK(baked.samplers[0].times.size() == 31);
        CHECK(approx(baked.samplers[0].times.back(), 1.0f));
        CHECK(baked.samplers[1].times.size() == 31);

        // Play it through the controller's sampler, which is what consumes a clip.
        node_pose const base;
        CHECK(approx(sample_node(baked, 0, base, 0.0f).translation, glm::vec3(0.0f)));
        CHECK(approx(sample_node(baked, 0, base, 0.5f).translation, glm::vec3(0.5f, 0.0f, 0.0f)));
        CHECK(approx(sample_node(baked, 0, base, 1.0f).translation, glm::vec3(1.0f, 0.0f, 0.0f)));
        // past the last key it holds, like any other clip
        CHECK(approx(sample_node(baked, 0, base, 9.0f).translation, glm::vec3(1.0f, 0.0f, 0.0f)));
        // a node nothing targets stays untouched
        CHECK(!sample_node(baked, 7, base, 0.5f).any_channel);

        // Half the rate still spans the same motion, in half as many samples.
        clip const coarse = bake_mmd_clip(*motion, retarget, mmd_bake_options{.frames_per_second = 15.0f});
        CHECK(coarse.samplers[0].times.size() == 16);
        CHECK(approx(coarse.samplers[0].times.back(), 1.0f));
        CHECK(approx(sample_node(coarse, 0, base, 0.5f).translation, glm::vec3(0.5f, 0.0f, 0.0f)));
    }
    void test_mmd_two_bone_ik() {
        // a 0.5 + 0.5 chain hanging straight down, knee free to swing towards -Z
        glm::vec3 const hip(0.0f, 1.0f, 0.0f);
        glm::vec3 const knee(0.0f, 0.5f, 0.0f);
        glm::vec3 const ankle(0.0f, 0.0f, 0.0f);
        glm::vec3 const pole(0.0f, 0.0f, -1.0f);
        glm::vec3 const target(0.2f, 0.1f, -0.3f);

        mmd_two_bone_solution const s = solve_two_bone(hip, knee, ankle, target, pole);
        CHECK(!s.clamped);
        CHECK(approx(glm::length(s.upper), 1.0f, 1e-4f)); // unit directions
        CHECK(approx(glm::length(s.lower), 1.0f, 1e-4f));
        // bone lengths are preserved and the end lands on the target
        CHECK(approx(hip + s.upper * 0.5f + s.lower * 0.5f, target, 1e-3f));
        // the knee swung towards the pole side, not away from it
        CHECK(glm::dot(s.upper, pole) > 0.0f);

        // an unreachable target is pulled onto the reachable sphere and reported, not ignored
        mmd_two_bone_solution const far = solve_two_bone(hip, knee, ankle, glm::vec3(5.0f), pole);
        CHECK(far.clamped);
        // measured FROM THE HIP: the reachable sphere is centred there, not on the origin
        CHECK(approx(glm::length((hip + far.upper * 0.5f + far.lower * 0.5f) - hip), 1.0f, 1e-3f));

        // a degenerate chain must not produce NaN
        mmd_two_bone_solution const flat = solve_two_bone(hip, hip, hip, target, pole);
        CHECK(approx(glm::length(flat.upper), 0.0f, 1e-6f));
    }
    void test_mmd_leg_ik_lands_the_foot() {
        // hip at (0,1,0), a straight 0.4 + 0.4 leg hanging down, every rest rotation identity
        glm::quat const identity(1.0f, 0.0f, 0.0f, 0.0f);
        glm::vec3 const knee_offset(0.0f, -0.4f, 0.0f);
        glm::vec3 const ankle_offset(0.0f, -0.4f, 0.0f);
        glm::vec3 const hip_world(0.0f, 1.0f, 0.0f);
        glm::vec3 const target(0.2f, 0.3f, -0.2f);
        glm::vec3 const pole(0.0f, 0.0f, -1.0f);

        mmd_ik_result const r = solve_leg_ik(identity, knee_offset, identity, ankle_offset, identity, hip_world, target, pole);
        CHECK(!r.clamped);

        // forward-kinematics the returned LOCAL rotations: the ankle must land on the target
        glm::vec3 const knee_world = hip_world + r.hip_local * knee_offset;
        glm::vec3 const ankle_world = knee_world + (r.hip_local * r.knee_local) * ankle_offset;
        CHECK(approx(ankle_world, target, 1e-3f));
        // and the chain kept its bone lengths
        CHECK(approx(glm::length(knee_world - hip_world), 0.4f, 1e-4f));
        CHECK(approx(glm::length(ankle_world - knee_world), 0.4f, 1e-4f));
        // the knee bent towards the pole side rather than away from it
        CHECK(glm::dot(knee_world - hip_world, pole) > 0.0f);

        // a target already at the rest position leaves the chain alone
        mmd_ik_result const same = solve_leg_ik(identity, knee_offset, identity, ankle_offset, identity, hip_world,
                                                hip_world + knee_offset + ankle_offset, pole);
        glm::vec3 const same_ankle =
            hip_world + same.hip_local * knee_offset + (same.hip_local * same.knee_local) * ankle_offset;
        CHECK(approx(same_ankle, hip_world + knee_offset + ankle_offset, 1e-3f));
    }
} // namespace

int32_t main() {
    test_two_controllers_drive_two_imports_independently();
    test_controller_does_not_animate_other_assets_or_synthetic_leaves();
    test_controller_reports_only_actual_transform_changes();
    test_controller_local_revision_contract();
    test_controller_morph_history_follows_frames_across_slots();
    test_controller_shared_skin_is_instance_independent();
    test_cross_fade_advances_the_destination();
    test_skin_palette_excludes_moving_placement();
    test_camera_world_lookup_selects_the_requested_import();
    test_linear_translation_interpolates_and_clamps();
    test_step_holds_previous_keyframe();
    test_rotation_linear_slerps_and_normalizes();
    test_weights_linear_per_target_scalars();
    test_cubic_translation_matches_lerp_for_zero_tangents();
    test_sample_node_merges_channels_onto_base_pose();
    test_broken_samplers_report_invalid();
    test_mmd_motion_parses_synthetic_vmd();
    test_mmd_bezier_solver();
    test_mmd_motion_rejects_bad_input();
    test_mmd_motion_real_file_when_available();
    test_mmd_name_escape_is_an_unambiguous_literal();
    test_mmd_retarget_resolves_by_alias();
    test_mmd_two_bone_ik();
    test_mmd_leg_ik_lands_the_foot();
    test_mmd_bake_feeds_the_controller();
    return deren::vk_test::finish("test_animation");
}
