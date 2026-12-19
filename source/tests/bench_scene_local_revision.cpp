// Production Scene Tree local-matrix benchmark. The same source builds against the 37e46bec
// public-field baseline (DEREN_BENCH_BEFORE_LOCAL) and the encapsulated revision implementation.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <iomanip>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

import deren.utility.shared;
import deren.engine.scene_tree;
import deren.engine.animation;

using deren::engine::scene_tree::scene;
using deren::engine::scene_tree::scene_node;
using deren::utility::ecs::entity;

namespace {
    constexpr double warmup_ns = 250'000'000.0;
    constexpr double calibration_ns = 10'000'000.0;
    constexpr double target_round_ns = 30'000'000.0;
    constexpr int trials = 5;

    struct stats {
        std::uint64_t iterations = 0;
        double best = 0.0, median = 0.0, min = 0.0, max = 0.0;
        std::uint64_t checksum = 0;
    };

    [[nodiscard]] double elapsed_ns(std::chrono::steady_clock::time_point const start) {
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
    }

    template <class F> [[nodiscard]] stats measure(F&& action) {
        std::uint64_t volatile sink = 0;
        auto start = std::chrono::steady_clock::now();
        while (elapsed_ns(start) < warmup_ns) {
            for (int i = 0; i < 64; ++i) {
                sink ^= action();
            }
        }
        std::uint64_t calibrated = 0;
        start = std::chrono::steady_clock::now();
        do {
            for (int i = 0; i < 64; ++i) {
                sink ^= action();
                ++calibrated;
            }
        } while (elapsed_ns(start) < calibration_ns);
        double const per_call = elapsed_ns(start) / static_cast<double>(calibrated);
        std::uint64_t iterations = static_cast<std::uint64_t>(std::ceil(target_round_ns / std::max(per_call, 1.0)));

        std::vector<double> samples;
        samples.reserve(trials);
        for (int trial = 0; trial < trials; ++trial) {
            start = std::chrono::steady_clock::now();
            for (std::uint64_t i = 0; i < iterations; ++i) {
                sink ^= action();
            }
            samples.push_back(elapsed_ns(start) / static_cast<double>(iterations));
        }
        std::sort(samples.begin(), samples.end());
        return {.iterations = iterations,
                .best = samples.front(),
                .median = samples[trials / 2],
                .min = samples.front(),
                .max = samples.back(),
                .checksum = sink};
    }

#if defined(DEREN_BENCH_BEFORE_LOCAL)
    inline glm::mat4 const& read_local(scene_node const& node) noexcept {
        return node.local;
    }
    inline bool write_changed(scene_node& node, glm::mat4 const& value) noexcept {
        if (node.local == value) {
            return false;
        }
        node.local = value;
        return true;
    }
    inline bool write_unconditional(scene_node& node, glm::mat4 const& value) noexcept {
        node.local = value;
        return true;
    }
    inline std::uint64_t read_revision(scene_node const&) noexcept {
        return 0;
    }
    inline void write_initial(scene_node& node, glm::mat4 const& value) noexcept {
        node.local = value;
    }
    constexpr char const* variant_name = "before";
#else
    inline glm::mat4 const& read_local(scene_node const& node) noexcept {
        return node.local_matrix();
    }
    inline bool write_changed(scene_node& node, glm::mat4 const& value) noexcept {
        return node.set_local_matrix(value);
    }
    inline std::uint64_t read_revision(scene_node const& node) noexcept {
        return node.local_revision();
    }
    inline void write_initial(scene_node& node, glm::mat4 const& value) noexcept {
        (void)node.set_local_matrix(value);
    }
    constexpr char const* variant_name = "after";
#endif

    struct bench_attribute {
        deren::utility::vessel::vector<std::uint8_t> data;
    };
    struct bench_target {
        deren::utility::vessel::unordered_map<deren::utility::vessel::string, bench_attribute> attributes;
    };
    struct mesh_primitive {
        deren::utility::vessel::unordered_map<deren::utility::vessel::string, bench_attribute> vertex;
        deren::utility::vessel::vector<bench_target> targets;
    };
    struct mesh_source {
        deren::utility::vessel::vector<mesh_primitive> primitives;
        deren::utility::vessel::vector<float> weights;
    };
    struct source_node {
        glm::vec3 translation{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
        std::optional<std::size_t> skin_index;
        deren::utility::vessel::vector<mesh_source> meshes;
        std::optional<deren::utility::vessel::vector<float>> weights;
    };
    struct bench_sampler {
        std::vector<float> times;
        std::vector<float> values;
        std::size_t per_key = 0;
        deren::engine::animation::interpolation interpolation = deren::engine::animation::interpolation::linear;
    };
    struct bench_clip {
        std::string name;
        std::vector<bench_sampler> samplers;
        std::vector<deren::engine::animation::channel> channels;
    };
    struct bench_skin {
        std::string name;
        std::vector<std::size_t> joints;
        std::vector<glm::mat4> inverse_bind_matrices;
    };
    struct bench_source {
        std::vector<bench_clip> animations;
        std::vector<bench_skin> skins;
        std::unordered_map<std::size_t, source_node const*> node_by_source;
    };

    struct animation_host {
        scene tree;
        std::uint64_t scene_changes = 0;
        deren::engine::animation::backend callbacks() {
            return {
                .scene = &tree,
                .morph_scratch_active = [] { return static_cast<float*>(nullptr); },
                .set_skin_matrices_active = [](std::span<glm::mat4 const>, std::uint32_t) {},
                .morph_scratch_slot = [](std::uint32_t) { return static_cast<float*>(nullptr); },
                .set_skin_matrices_slot = [](std::span<glm::mat4 const>, std::uint32_t) {},
                .scene_changed = [this] { ++scene_changes; },
                .run_tasks =
                    [](std::span<std::function<void()>> tasks) {
                        for (auto& task : tasks) {
                            task();
                        }
                    },
                .task_worker_count = [] { return 1u; },
            };
        }
    };

    enum class animation_case { paused, constant, translation, rotation, full_trs, mixed, external_edit, clip_switch };

    struct animation_fixture {
        animation_host host;
        bench_source source;
        std::vector<source_node> source_nodes;
        std::unique_ptr<deren::engine::animation::controller> controller;
        animation_case mode = animation_case::paused;
        std::uint64_t step_index = 0;

        animation_fixture(std::size_t const targets, animation_case const requested)
            : mode(requested) {
            source_nodes.resize(targets);
            for (std::size_t i = 0; i < targets; ++i) {
                source.node_by_source.emplace(i, &source_nodes[i]);
                auto& node = host.tree.add_root();
                node.source_index = i;
                node.import_instance = 1;
                write_initial(node, glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(i % 11), 0.0f, 0.0f)));
            }

            auto translation_sampler = [](float const x0, float const x1) {
                return bench_sampler{.times = {0.0f, 1.0f},
                                     .values = {x0, 0.0f, 0.0f, x1, 0.0f, 0.0f},
                                     .per_key = 3,
                                     .interpolation = deren::engine::animation::interpolation::linear};
            };
            auto rotation_sampler = [] {
                return bench_sampler{.times = {0.0f, 1.0f},
                                     .values = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.70710678f, 0.0f, 0.70710678f},
                                     .per_key = 4,
                                     .interpolation = deren::engine::animation::interpolation::linear};
            };
            auto scale_sampler = [] {
                return bench_sampler{.times = {0.0f, 1.0f},
                                     .values = {1.0f, 1.0f, 1.0f, 2.0f, 2.0f, 2.0f},
                                     .per_key = 3,
                                     .interpolation = deren::engine::animation::interpolation::linear};
            };
            auto add_channels = [&](bench_clip& clip, deren::engine::animation::channel_path const path,
                                    std::size_t const sampler) {
                for (std::size_t i = 0; i < targets; ++i) {
                    clip.channels.push_back({.path = path, .sampler = sampler, .target_node = i});
                }
            };

            auto make_clip = [&](char const* name, animation_case const wanted) {
                bench_clip clip{};
                clip.name = name;
                using path = deren::engine::animation::channel_path;
                switch (wanted) {
                case animation_case::constant:
                    clip.samplers.push_back(translation_sampler(5.0f, 5.0f));
                    add_channels(clip, path::translation, 0);
                    break;
                case animation_case::translation:
                    clip.samplers.push_back(translation_sampler(0.0f, 10.0f));
                    add_channels(clip, path::translation, 0);
                    break;
                case animation_case::rotation:
                    clip.samplers.push_back(rotation_sampler());
                    add_channels(clip, path::rotation, 0);
                    break;
                case animation_case::full_trs:
                    clip.samplers.push_back(translation_sampler(0.0f, 10.0f));
                    clip.samplers.push_back(rotation_sampler());
                    clip.samplers.push_back(scale_sampler());
                    add_channels(clip, path::translation, 0);
                    add_channels(clip, path::rotation, 1);
                    add_channels(clip, path::scale, 2);
                    break;
                case animation_case::mixed:
                    clip.samplers.push_back(translation_sampler(5.0f, 5.0f));
                    clip.samplers.push_back(translation_sampler(0.0f, 10.0f));
                    for (std::size_t i = 0; i < targets; ++i) {
                        clip.channels.push_back({.path = path::translation, .sampler = i % 2 == 0 ? 1u : 0u, .target_node = i});
                    }
                    break;
                case animation_case::paused:
                case animation_case::external_edit:
                    clip.samplers.push_back(translation_sampler(5.0f, 5.0f));
                    add_channels(clip, path::translation, 0);
                    break;
                case animation_case::clip_switch:
                    clip.samplers.push_back(translation_sampler(0.0f, 0.0f));
                    add_channels(clip, path::translation, 0);
                    break;
                }
                return clip;
            };

            if (mode == animation_case::clip_switch) {
                source.animations.push_back(make_clip("zero", animation_case::clip_switch));
                source.animations.push_back(make_clip("five", animation_case::constant));
            } else {
                source.animations.push_back(make_clip("case", mode));
            }
            controller = std::make_unique<deren::engine::animation::controller>();
            controller->init(source, host.callbacks(), glm::vec3(0.0f), 1);
            if (mode == animation_case::paused || mode == animation_case::external_edit) {
                controller->set_time(0.5f);
                controller->update(0.0f);
            } else if (mode == animation_case::clip_switch) {
                controller->set_time(0.0f);
                controller->update(0.0f);
            } else {
                controller->set_time(0.0f);
                controller->update(0.0f);
                controller->set_playing(true);
            }
        }

        std::uint64_t step() {
            if (mode == animation_case::external_edit) {
                std::size_t const target = static_cast<std::size_t>(step_index % host.tree.roots.size());
                glm::mat4 edited = read_local(host.tree.roots[target]);
                edited[3].x += 100.0f;
                (void)write_changed(host.tree.roots[target], edited);
                controller->update(0.0f);
            } else if (mode == animation_case::clip_switch) {
                ++step_index;
                controller->select(static_cast<std::size_t>(step_index & 1u));
                controller->update(0.0f);
                return host.scene_changes;
            } else if (mode == animation_case::paused) {
                controller->update(0.0f);
            } else {
                controller->update(0.001f);
            }
            ++step_index;
            return host.scene_changes;
        }
    };

    struct writer {
        std::ofstream output;
        explicit writer(std::string const& path)
            : output(path) {
            output << "variant,layer,case,nodes,iterations,best_ns,median_ns,min_ns,max_ns,checksum,changed_nodes,"
                      "unchanged_nodes,revision_delta,notifications\n";
        }
        void row(std::string const& layer, std::string const& name, std::size_t const nodes, stats const& s,
                 long long const changed, long long const unchanged, long long const revision_delta,
                 long long const notifications) {
            output << variant_name << ',' << layer << ',' << name << ',' << nodes << ',' << s.iterations << ',' << std::fixed
                   << std::setprecision(3) << s.best << ',' << s.median << ',' << s.min << ',' << s.max << ',' << s.checksum
                   << ',' << changed << ',' << unchanged << ',' << revision_delta << ',' << notifications << '\n';
        }
    };

    void local_cases(writer& out) {
        scene_node node;
        std::vector<glm::mat4> matrices;
        matrices.reserve(256);
        for (int i = 0; i < 256; ++i) {
            float const f = static_cast<float>(i + 1);
            matrices.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(f, f * 0.5f, -f)) *
                               glm::rotate(glm::mat4(1.0f), f * 0.01f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                               glm::scale(glm::mat4(1.0f), glm::vec3(1.0f + f * 0.001f)));
        }
        write_initial(node, matrices[0]);
        std::size_t cursor = 0;
        auto next = [&]() -> glm::mat4 const& {
            glm::mat4 const& value = matrices[cursor % matrices.size()];
            ++cursor;
            return value;
        };
        auto hash = [](glm::mat4 const& m) { return static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(m[3].x)); };
        out.row("local", "read_local_ref", 1,
                measure([&] { return static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(read_local(node)[3].x)); }), -1,
                -1, -1, -1);
        out.row("local", "read_local_copy", 1, measure([&] {
                    glm::mat4 const copy = read_local(node);
                    return hash(copy);
                }),
                -1, -1, -1, -1);
        out.row("local", "read_translation", 1, measure([&] { return hash(read_local(node)); }), -1, -1, -1, -1);
#if !defined(DEREN_BENCH_BEFORE_LOCAL)
        out.row("local", "read_local_revision", 1, measure([&] { return read_revision(node); }), -1, -1, -1, -1);
#endif
        out.row("local", "write_changed", 1, measure([&] { return write_changed(node, next()) ? 1u : 0u; }), -1, -1, -1, -1);
        glm::mat4 const fixed = read_local(node);
        out.row("local", "write_unchanged", 1, measure([&] { return write_changed(node, fixed) ? 1u : 0u; }), -1, -1, -1, -1);
#if defined(DEREN_BENCH_BEFORE_LOCAL)
        out.row("local", "write_unconditional", 1, measure([&] { return write_unconditional(node, fixed) ? 1u : 0u; }), -1, -1,
                -1, -1);
#endif
        std::size_t mixed_cursor = 0;
        glm::mat4 current = read_local(node);
        out.row("local", "write_mixed_50", 1, measure([&] {
                    if ((mixed_cursor++ & 1u) == 0) {
                        current = matrices[(mixed_cursor / 2) % matrices.size()];
                    }
                    return write_changed(node, current) ? 1u : 0u;
                }),
                -1, -1, -1, -1);
        std::size_t translation_cursor = 0;
        std::vector<glm::mat4> translations;
        translations.reserve(256);
        for (int i = 0; i < 256; ++i) {
            translations.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(i + 1), 0.0f, 0.0f)));
        }
        out.row("local", "write_translation_only", 1, measure([&] {
                    return write_changed(node, translations[translation_cursor++ % translations.size()]) ? 1u : 0u;
                }),
                -1, -1, -1, -1);
        std::vector<glm::mat4> rotations;
        rotations.reserve(256);
        for (int i = 0; i < 256; ++i) {
            rotations.push_back(glm::rotate(glm::mat4(1.0f), static_cast<float>(i + 1) * 0.01f, glm::vec3(0.0f, 1.0f, 0.0f)));
        }
        std::size_t rotation_cursor = 0;
        out.row("local", "write_rotation_only", 1,
                measure([&] { return write_changed(node, rotations[rotation_cursor++ % rotations.size()]) ? 1u : 0u; }), -1, -1,
                -1, -1);
        std::size_t full_cursor = 0;
        out.row("local", "write_full_trs", 1,
                measure([&] { return write_changed(node, matrices[full_cursor++ % matrices.size()]) ? 1u : 0u; }), -1, -1, -1,
                -1);
    }

    void hierarchy_cases(writer& out) {
        for (int depth : {8, 32, 128, 1024}) {
            scene world;
            scene_node* tail = &world.add_root();
            write_initial(*tail, glm::mat4(1.0f));
            for (int i = 1; i < depth; ++i) {
                tail = &tail->add_child();
                write_initial(*tail, glm::mat4(1.0f));
            }
            entity const target = tail->node_id();
            out.row("hierarchy", "find_node_chain", depth,
                    measure([&] { return reinterpret_cast<std::uintptr_t>(world.find_node(target)); }), 1, 0, -1, -1);
            glm::mat4 world_matrix{1.0f};
            out.row("hierarchy", "find_world_chain", depth,
                    measure([&] { return world.find_world(target, world_matrix) ? 1u : 0u; }), 1, 0, -1, -1);
        }
        for (int nodes : {1000, 10000}) {
            scene world;
            scene_node& root = world.add_root();
            write_initial(root, glm::mat4(1.0f));
            entity target{};
            for (int i = 0; i < nodes; ++i) {
                scene_node& child = root.add_child();
                write_initial(child, glm::mat4(1.0f));
                target = child.node_id();
            }
            out.row("hierarchy", "find_node_wide", nodes,
                    measure([&] { return reinterpret_cast<std::uintptr_t>(world.find_node(target)); }), 1, 0, -1, -1);
            glm::mat4 world_matrix{1.0f};
            out.row("hierarchy", "find_world_wide", nodes,
                    measure([&] { return world.find_world(target, world_matrix) ? 1u : 0u; }), 1, 0, -1, -1);
        }
        for (int nodes : {1024}) {
            scene world;
            scene_node& root = world.add_root();
            write_initial(root, glm::mat4(1.0f));
            for (int i = 0; i < nodes; ++i) {
                scene_node& child = root.add_child();
                write_initial(child, glm::mat4(1.0f));
            }
            scene_node const& source = world.roots[0];
            out.row("hierarchy", "clone_children", nodes, measure([&] {
                        scene_node copy = source.clone();
                        return copy.children.size();
                    }),
                    0, 0, -1, -1);
        }
    }

    void animation_cases(writer& out) {
        for (std::size_t targets : {128u, 256u, 1024u}) {
            for (animation_case mode : {animation_case::paused, animation_case::constant, animation_case::translation,
                                        animation_case::rotation, animation_case::full_trs, animation_case::mixed,
                                        animation_case::external_edit, animation_case::clip_switch}) {
                auto fixture = std::make_unique<animation_fixture>(targets, mode);
                char const* case_name = "paused";
                switch (mode) {
                case animation_case::paused:
                    case_name = "paused";
                    break;
                case animation_case::constant:
                    case_name = "constant";
                    break;
                case animation_case::translation:
                    case_name = "translation";
                    break;
                case animation_case::rotation:
                    case_name = "rotation";
                    break;
                case animation_case::full_trs:
                    case_name = "full_trs";
                    break;
                case animation_case::mixed:
                    case_name = "mixed";
                    break;
                case animation_case::external_edit:
                    case_name = "external_edit";
                    break;
                case animation_case::clip_switch:
                    case_name = "clip_switch";
                    break;
                }

                std::vector<glm::mat4> before_matrices;
                std::vector<std::uint64_t> before_revisions;
                before_matrices.reserve(targets);
                before_revisions.reserve(targets);
                for (std::size_t i = 0; i < targets; ++i) {
                    before_matrices.push_back(read_local(fixture->host.tree.roots[i]));
                    before_revisions.push_back(read_revision(fixture->host.tree.roots[i]));
                }
                std::uint64_t const notifications_before = fixture->host.scene_changes;
                fixture->step();
                std::size_t changed = 0;
                std::uint64_t revision_delta = 0;
                for (std::size_t i = 0; i < targets; ++i) {
                    auto const& root = fixture->host.tree.roots[i];
                    if (read_local(root) != before_matrices[i]) {
                        ++changed;
                    }
                    if (read_revision(root) >= before_revisions[i]) {
                        revision_delta += read_revision(root) - before_revisions[i];
                    }
                }
                if (mode == animation_case::external_edit && changed == 0 && revision_delta >= 2) {
                    changed = 1;
                }
                stats const measured = measure([&] { return fixture->step(); });
                out.row("animation", case_name, targets, measured, static_cast<long long>(changed),
                        static_cast<long long>(targets - changed), static_cast<long long>(revision_delta),
                        static_cast<long long>(fixture->host.scene_changes - notifications_before));
            }
        }
    }
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return 2;
    }
    writer out(std::string(argv[1]) + "/native.csv");
    local_cases(out);
    hierarchy_cases(out);
    animation_cases(out);
    return 0;
}
