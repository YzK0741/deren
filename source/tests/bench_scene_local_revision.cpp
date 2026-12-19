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
#include <limits>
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
    bool g_correctness = true;

    struct stats {
        std::uint64_t iterations = 0;
        double best = 0.0, median = 0.0, min = 0.0, max = 0.0;
        std::uint64_t checksum = 0;
        std::uint64_t total_calls = 0;
        std::uint64_t positive_results = 0;
        double min_round_ns = 0.0;
    };

    [[nodiscard]] double elapsed_ns(std::chrono::steady_clock::time_point const start) {
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
    }

    template <class F> [[nodiscard]] stats measure(F&& action) {
        std::uint64_t volatile sink = 0;
        std::uint64_t total_calls = 0;
        std::uint64_t positive_results = 0;
        auto const call = [&] {
            std::uint64_t const result = action();
            sink ^= result;
            ++total_calls;
            if (result == 1) {
                ++positive_results;
            }
        };
        auto start = std::chrono::steady_clock::now();
        while (elapsed_ns(start) < warmup_ns) {
            for (int i = 0; i < 64; ++i) {
                call();
            }
        }
        std::uint64_t calibrated = 0;
        start = std::chrono::steady_clock::now();
        do {
            for (int i = 0; i < 64; ++i) {
                call();
                ++calibrated;
            }
        } while (elapsed_ns(start) < calibration_ns);
        double const per_call = elapsed_ns(start) / static_cast<double>(calibrated);
        std::uint64_t iterations =
            std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::ceil(target_round_ns / std::max(per_call, 1.0))));

        std::vector<double> samples;
        samples.reserve(trials);
        double min_round = 0.0;
        for (;;) {
            samples.clear();
            min_round = std::numeric_limits<double>::infinity();
            for (int trial = 0; trial < trials; ++trial) {
                start = std::chrono::steady_clock::now();
                for (std::uint64_t i = 0; i < iterations; ++i) {
                    call();
                }
                double const round_ns = elapsed_ns(start);
                min_round = std::min(min_round, round_ns);
                samples.push_back(round_ns / static_cast<double>(iterations));
            }
            if (min_round >= target_round_ns) {
                break;
            }
            double const scale = target_round_ns / std::max(min_round, 1.0) * 1.05;
            iterations = std::max<std::uint64_t>(iterations + 1, static_cast<std::uint64_t>(std::ceil(iterations * scale)));
        }
        std::sort(samples.begin(), samples.end());
        return {.iterations = iterations,
                .best = samples.front(),
                .median = samples[trials / 2],
                .min = samples.front(),
                .max = samples.back(),
                .checksum = sink,
                .total_calls = total_calls,
                .positive_results = positive_results,
                .min_round_ns = min_round};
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
#if defined(DEREN_BENCH_LAYOUT_B)
    constexpr char const* variant_name = "layout";
#else
    constexpr char const* variant_name = "before";
#endif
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
#if defined(DEREN_BENCH_NORMAL_LOCAL)
    constexpr char const* variant_name = "normal";
#else
    constexpr char const* variant_name = "after";
#endif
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
        std::uint64_t external_edits = 0;
        std::uint64_t external_restores = 0;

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
                glm::mat4 const before_edit = edited;
                edited[3].x += 100.0f;
                (void)write_changed(host.tree.roots[target], edited);
                ++external_edits;
                controller->update(0.0f);
                if (read_local(host.tree.roots[target]) == before_edit) {
                    ++external_restores;
                }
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
        std::ofstream correctness;
        explicit writer(std::string const& directory)
            : output(directory + "/native.csv")
            , correctness(directory + "/correctness.csv") {
            output << "variant,layer,case,nodes,iterations,best_ns,median_ns,min_ns,max_ns,checksum,changed_nodes,"
                      "unchanged_nodes,revision_delta,notifications,total_calls,positive_results,min_round_ns\n";
            correctness << "variant,layer,case,nodes,changed_nodes,unchanged_nodes,revision_delta,notifications,"
                           "external_edits,external_restores,valid,reason\n";
        }
        void row(std::string const& layer, std::string const& name, std::size_t const nodes, stats const& s,
                 long long const changed, long long const unchanged, long long const revision_delta,
                 long long const notifications) {
            output << variant_name << ',' << layer << ',' << name << ',' << nodes << ',' << s.iterations << ',' << std::fixed
                   << std::setprecision(3) << s.best << ',' << s.median << ',' << s.min << ',' << s.max << ',' << s.checksum
                   << ',' << changed << ',' << unchanged << ',' << revision_delta << ',' << notifications << ','
                   << s.total_calls << ',' << s.positive_results << ',' << s.min_round_ns << '\n';
        }
        void correctness_row(std::string const& layer, std::string const& name, std::size_t const nodes,
                             long long const changed, long long const unchanged, long long const revision_delta,
                             long long const notifications, long long const external_edits, long long const external_restores,
                             bool const valid, std::string const& reason) {
            correctness << variant_name << ',' << layer << ',' << name << ',' << nodes << ',' << changed << ',' << unchanged
                        << ',' << revision_delta << ',' << notifications << ',' << external_edits << ',' << external_restores
                        << ',' << (valid ? 1 : 0) << ',' << reason << '\n';
        }
    };

    void local_cases(writer& out) {
        scene world;
        constexpr std::size_t node_count = 8;
        for (std::size_t i = 0; i < node_count; ++i) {
            auto& node = world.add_root();
            write_initial(node, glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(i + 1), 0.0f, 0.0f)));
        }
        scene_node& node = world.roots[0];
        std::vector<glm::mat4> matrices;
        matrices.reserve(256);
        for (int i = 0; i < 256; ++i) {
            float const f = static_cast<float>(i + 1);
            matrices.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(f, f * 0.5f, -f)) *
                               glm::rotate(glm::mat4(1.0f), f * 0.01f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                               glm::scale(glm::mat4(1.0f), glm::vec3(1.0f + f * 0.001f)));
        }
        write_initial(node, matrices[0]);
        std::size_t cursor = 1;
        auto next = [&]() -> glm::mat4 const& {
            glm::mat4 const& value = matrices[cursor % matrices.size()];
            ++cursor;
            return value;
        };
        auto hash_matrix = [](glm::mat4 const& m) {
            std::uint64_t h = 1469598103934665603ull;
            for (int i = 0; i < 16; ++i) {
                h ^= std::bit_cast<std::uint32_t>(m[i / 4][i % 4]);
                h *= 1099511628211ull;
            }
            return h;
        };
        std::size_t visit_index = 0;
        auto visit = [&]() -> scene_node& {
            std::size_t const index = (visit_index++ * 5u) & (node_count - 1);
            return world.roots[index];
        };
        out.row("local", "baseline_noop", 1, measure([&] { return static_cast<std::uint64_t>(visit_index++ & 0xffffu); }), -1,
                -1, -1, -1);
        out.row("local", "read_local_ref", 1, measure([&] { return hash_matrix(read_local(visit())); }), -1, -1, -1, -1);
        std::vector<glm::mat4> copy_buffer(64, glm::mat4(1.0f));
        stats copy_stats = measure([&] {
            std::size_t const slot = visit_index & 63u;
            copy_buffer[slot] = read_local(visit());
            return hash_matrix(copy_buffer[(slot + 17u) & 63u]);
        });
        for (glm::mat4 const& stored : copy_buffer) {
            copy_stats.checksum ^= hash_matrix(stored);
        }
        out.row("local", "read_local_copy", 1, copy_stats, -1, -1, -1, -1);
        out.row("local", "read_translation", 1, measure([&] {
                    glm::mat4 const& m = read_local(visit());
                    std::uint64_t h = 1469598103934665603ull;
                    for (float const value : {m[3].x, m[3].y, m[3].z}) {
                        h ^= std::bit_cast<std::uint32_t>(value);
                        h *= 1099511628211ull;
                    }
                    return h;
                }),
                -1, -1, -1, -1);
#if !defined(DEREN_BENCH_BEFORE_LOCAL)
        out.row("local", "read_local_revision", 1, measure([&] { return read_revision(node); }), -1, -1, -1, -1);
#endif
        auto record_write = [&](char const* name, auto&& action, int const expected_kind) {
            std::uint64_t const revision_before = read_revision(node);
            stats const result = measure(action);
            std::uint64_t const revision_delta = read_revision(node) - revision_before;
            long long const changed = static_cast<long long>(result.positive_results);
            long long const unchanged = static_cast<long long>(result.total_calls - result.positive_results);
            bool valid = false;
            if (expected_kind == 1) {
                valid = changed == static_cast<long long>(result.total_calls);
            } else if (expected_kind == 0) {
                valid = changed == 0;
            } else {
                long long diff = changed * 2 - static_cast<long long>(result.total_calls);
                if (diff < 0) {
                    diff = -diff;
                }
                valid = diff <= 1;
            }
#if defined(DEREN_BENCH_BEFORE_LOCAL)
            if (valid && revision_delta != 0) {
                valid = false;
            }
#else
            if (valid && revision_delta != result.positive_results) {
                valid = false;
            }
#endif
            if (!valid) {
                g_correctness = false;
            }
            out.row("local", name, 1, result, changed, unchanged, static_cast<long long>(revision_delta), -1);
            out.correctness_row("local", name, 1, changed, unchanged, static_cast<long long>(revision_delta), -1, 0, 0, valid,
                                valid ? "write_ratio_ok" : "write_ratio_mismatch");
        };
        record_write("write_changed", [&] { return write_changed(node, next()) ? 1u : 0u; }, 1);
        glm::mat4 const fixed = read_local(node);
        record_write("write_unchanged", [&] { return write_changed(node, fixed) ? 1u : 0u; }, 0);
#if defined(DEREN_BENCH_BEFORE_LOCAL)
        record_write("write_unconditional", [&] { return write_unconditional(node, fixed) ? 1u : 0u; }, 1);
#endif
        std::size_t mixed_cursor = 0;
        glm::mat4 current = read_local(node);
        record_write(
            "write_mixed_50",
            [&] {
                if ((mixed_cursor++ & 1u) == 0) {
                    current = matrices[(mixed_cursor / 2) % matrices.size()];
                }
                return write_changed(node, current) ? 1u : 0u;
            },
            2);
        std::size_t translation_cursor = 0;
        std::vector<glm::mat4> translations;
        translations.reserve(256);
        for (int i = 0; i < 256; ++i) {
            translations.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(i + 1), 0.0f, 0.0f)));
        }
        record_write(
            "write_translation_only",
            [&] { return write_changed(node, translations[translation_cursor++ % translations.size()]) ? 1u : 0u; }, 1);
        std::vector<glm::mat4> rotations;
        rotations.reserve(256);
        for (int i = 0; i < 256; ++i) {
            rotations.push_back(glm::rotate(glm::mat4(1.0f), static_cast<float>(i + 1) * 0.01f, glm::vec3(0.0f, 1.0f, 0.0f)));
        }
        std::size_t rotation_cursor = 0;
        record_write(
            "write_rotation_only",
            [&] { return write_changed(node, rotations[rotation_cursor++ % rotations.size()]) ? 1u : 0u; }, 1);
        std::size_t full_cursor = 0;
        record_write(
            "write_full_trs", [&] { return write_changed(node, matrices[full_cursor++ % matrices.size()]) ? 1u : 0u; }, 1);
    }

    void hierarchy_cases(writer& out) {
        auto finite_matrix = [](glm::mat4 const& matrix) {
            for (int row = 0; row < 4; ++row) {
                for (int column = 0; column < 4; ++column) {
                    if (!std::isfinite(matrix[row][column])) {
                        return false;
                    }
                }
            }
            return true;
        };
        for (int depth : {1, 8, 32, 128, 1024}) {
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
            out.row("hierarchy", "find_world_chain", depth, measure([&] {
                        bool const found = world.find_world(target, world_matrix);
                        if (!found || !finite_matrix(world_matrix)) {
                            g_correctness = false;
                        }
                        return found ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
            entity parent{};
            if (depth > 1) {
                out.row("hierarchy", "parent_query_chain", depth, measure([&] {
                            bool const found = world.find_parent(target, parent);
                            if (!found) {
                                g_correctness = false;
                            }
                            return found ? 1u : 0u;
                        }),
                        1, 0, -1, -1);
            }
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
            out.row("hierarchy", "find_world_wide", nodes, measure([&] {
                        bool const found = world.find_world(target, world_matrix);
                        if (!found || !finite_matrix(world_matrix)) {
                            g_correctness = false;
                        }
                        return found ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
        }
        for (int nodes : {10000, 100000}) {
            scene world;
            scene_node& root = world.add_root();
            write_initial(root, glm::mat4(1.0f));
            std::vector<entity> targets;
            targets.reserve(static_cast<std::size_t>(nodes));
            for (int i = 0; i < nodes; ++i) {
                scene_node& child = root.add_child();
                write_initial(child, glm::mat4(1.0f));
                targets.push_back(child.node_id());
            }
            std::mt19937 rng(1234u + static_cast<unsigned>(nodes));
            std::shuffle(targets.begin(), targets.end(), rng);
            std::size_t cursor = 0;
            out.row("hierarchy", "find_node_random_wide", nodes, measure([&] {
                        entity const target = targets[cursor++ % targets.size()];
                        scene_node* const found = world.find_node(target);
                        if (found == nullptr) {
                            g_correctness = false;
                        }
                        return reinterpret_cast<std::uintptr_t>(found);
                    }),
                    1, 0, -1, -1);
            glm::mat4 world_matrix{1.0f};
            cursor = 0;
            out.row("hierarchy", "find_world_random_wide", nodes, measure([&] {
                        entity const target = targets[cursor++ % targets.size()];
                        bool const found = world.find_world(target, world_matrix);
                        if (!found || !finite_matrix(world_matrix)) {
                            g_correctness = false;
                        }
                        return found ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
        }
        for (int nodes : {10000, 100000}) {
            scene world;
            scene_node& root = world.add_root();
            write_initial(root, glm::mat4(1.0f));
            std::vector<entity> targets;
            targets.reserve(static_cast<std::size_t>(nodes));
            std::size_t const wide_count = static_cast<std::size_t>(nodes) / 2;
            for (std::size_t i = 0; i < wide_count; ++i) {
                scene_node& child = root.add_child();
                write_initial(child, glm::mat4(1.0f));
                targets.push_back(child.node_id());
            }
            std::size_t const chain_count = static_cast<std::size_t>(nodes) - wide_count;
            constexpr std::size_t mixed_chain_count = 512;
            std::size_t const base_length = chain_count / mixed_chain_count;
            std::size_t const extra = chain_count % mixed_chain_count;
            for (std::size_t chain = 0; chain < mixed_chain_count; ++chain) {
                scene_node* tail = &root;
                std::size_t const length = base_length + (chain < extra ? 1u : 0u);
                for (std::size_t i = 0; i < length; ++i) {
                    tail = &tail->add_child();
                    write_initial(*tail, glm::mat4(1.0f));
                    targets.push_back(tail->node_id());
                }
            }
            std::mt19937 rng(5678u + static_cast<unsigned>(nodes));
            std::shuffle(targets.begin(), targets.end(), rng);
            std::size_t cursor = 0;
            out.row("hierarchy", "find_node_random_mixed", nodes, measure([&] {
                        entity const target = targets[cursor++ % targets.size()];
                        scene_node* const found = world.find_node(target);
                        if (found == nullptr) {
                            g_correctness = false;
                        }
                        return reinterpret_cast<std::uintptr_t>(found);
                    }),
                    1, 0, -1, -1);
            glm::mat4 world_matrix{1.0f};
            cursor = 0;
            out.row("hierarchy", "find_world_random_mixed", nodes, measure([&] {
                        entity const target = targets[cursor++ % targets.size()];
                        bool const found = world.find_world(target, world_matrix);
                        if (!found || !finite_matrix(world_matrix)) {
                            g_correctness = false;
                        }
                        return found ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
        }
        {
            scene world;
            scene_node& parent_a = world.add_root();
            write_initial(parent_a, glm::mat4(1.0f));
            entity const parent_a_id = parent_a.node_id();
            scene_node& parent_b = world.add_root();
            write_initial(parent_b, glm::mat4(1.0f));
            entity const parent_b_id = parent_b.node_id();
            scene_node& child = world.find_node(parent_a_id)->add_child();
            write_initial(child, glm::mat4(1.0f));
            entity const child_id = child.node_id();
            out.row("hierarchy", "reparent_same_parent", 1, measure([&] {
                        bool const ok = world.reparent_node(child_id, parent_a_id);
                        if (!ok) {
                            g_correctness = false;
                        }
                        return ok ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
            std::size_t cross_index = 0;
            out.row("hierarchy", "reparent_cross_parent", 1, measure([&] {
                        ++cross_index;
                        entity const target = (cross_index & 1u) != 0 ? parent_b_id : parent_a_id;
                        bool const ok = world.reparent_node(child_id, target);
                        if (!ok) {
                            g_correctness = false;
                        }
                        return ok ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
            std::vector<glm::mat4> overrides;
            overrides.reserve(64);
            for (int i = 0; i < 64; ++i) {
                overrides.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(i + 1), 0.0f, 0.0f)));
            }
            std::size_t override_index = 0;
            out.row("hierarchy", "reparent_with_override", 1, measure([&] {
                        ++override_index;
                        entity const target = (override_index & 1u) != 0 ? parent_b_id : parent_a_id;
                        glm::mat4 const& replacement = overrides[override_index % overrides.size()];
                        bool const ok = world.reparent_node(child_id, target, &replacement);
                        if (!ok) {
                            g_correctness = false;
                        }
                        return ok ? 1u : 0u;
                    }),
                    1, 0, -1, -1);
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

                // Correctness uses its own fresh fixture and one observed step; timing uses a second fixture.
                auto correctness_fixture = std::make_unique<animation_fixture>(targets, mode);
                std::vector<glm::mat4> before_matrices;
                std::vector<std::uint64_t> before_revisions;
                before_matrices.reserve(targets);
                before_revisions.reserve(targets);
                for (std::size_t i = 0; i < targets; ++i) {
                    before_matrices.push_back(read_local(correctness_fixture->host.tree.roots[i]));
                    before_revisions.push_back(read_revision(correctness_fixture->host.tree.roots[i]));
                }
                std::uint64_t const notifications_before = correctness_fixture->host.scene_changes;
                correctness_fixture->step();
                std::size_t changed = 0;
                std::uint64_t revision_delta = 0;
                for (std::size_t i = 0; i < targets; ++i) {
                    auto const& root = correctness_fixture->host.tree.roots[i];
                    if (read_local(root) != before_matrices[i]) {
                        ++changed;
                    }
                    revision_delta += read_revision(root) - before_revisions[i];
                }
                std::uint64_t const notifications = correctness_fixture->host.scene_changes - notifications_before;
                std::size_t expected_changed = 0;
                [[maybe_unused]] std::uint64_t expected_revision = 0;
                std::uint64_t expected_notifications = 0;
                switch (mode) {
                case animation_case::paused:
                case animation_case::constant:
                    break;
                case animation_case::translation:
                case animation_case::rotation:
                case animation_case::full_trs:
                    expected_changed = targets;
                    expected_revision = targets;
                    expected_notifications = 1;
                    break;
                case animation_case::mixed:
                    expected_changed = targets / 2;
                    expected_revision = targets / 2;
                    expected_notifications = 1;
                    break;
                case animation_case::external_edit:
                    expected_revision = 2;
                    expected_notifications = 1;
                    break;
                case animation_case::clip_switch:
                    expected_changed = targets;
                    expected_revision = targets;
                    expected_notifications = 2;
                    break;
                }
                bool valid = changed == expected_changed && notifications == expected_notifications;
#if !defined(DEREN_BENCH_BEFORE_LOCAL)
                valid = valid && revision_delta == expected_revision;
#endif
                if (mode == animation_case::external_edit) {
                    valid = valid && correctness_fixture->external_edits == 1 && correctness_fixture->external_restores == 1;
                }
                if (!valid) {
                    g_correctness = false;
                }
                out.correctness_row("animation", case_name, targets, static_cast<long long>(changed),
                                    static_cast<long long>(targets - changed), static_cast<long long>(revision_delta),
                                    static_cast<long long>(notifications),
                                    static_cast<long long>(correctness_fixture->external_edits),
                                    static_cast<long long>(correctness_fixture->external_restores), valid,
                                    valid ? "animation_sample_ok" : "animation_sample_mismatch");

                auto timing_fixture = std::make_unique<animation_fixture>(targets, mode);
                stats const measured = measure([&] { return timing_fixture->step(); });
                out.row("animation", case_name, targets, measured, static_cast<long long>(changed),
                        static_cast<long long>(targets - changed), static_cast<long long>(revision_delta),
                        static_cast<long long>(notifications));
            }
        }
    }

    void write_layout_info(std::string const& directory) {
        scene world;
        constexpr std::size_t root_count = 64;
        for (std::size_t i = 0; i < root_count; ++i) {
            world.add_root();
        }
        scene_node& root = world.roots[0];
        for (std::size_t i = 0; i < root_count; ++i) {
            root.add_child();
        }
        auto const root0 = reinterpret_cast<std::uintptr_t>(&world.roots[0]);
        auto const root1 = reinterpret_cast<std::uintptr_t>(&world.roots[1]);
        auto const child0 = reinterpret_cast<std::uintptr_t>(&root.children[0]);
        auto const child1 = reinterpret_cast<std::uintptr_t>(&root.children[1]);
        auto const local_address = reinterpret_cast<std::uintptr_t>(&read_local(root)[0][0]);
        std::size_t local_aligned16 = 0;
        std::size_t local_aligned64 = 0;
        for (std::size_t i = 0; i < root_count; ++i) {
            auto const address = reinterpret_cast<std::uintptr_t>(&read_local(root.children[i])[0][0]);
            if ((address & 15u) == 0) {
                ++local_aligned16;
            }
            if ((address & 63u) == 0) {
                ++local_aligned64;
            }
        }
        std::ofstream layout(directory + "/layout.txt");
        layout << "variant=" << variant_name << '\n'
               << "sizeof_scene_node=" << sizeof(scene_node) << '\n'
               << "alignof_scene_node=" << alignof(scene_node) << '\n'
               << "local_offset_from_node=" << (local_address - root0) << '\n'
               << "root_stride_bytes=" << (root1 - root0) << '\n'
               << "child_stride_bytes=" << (child1 - child0) << '\n'
               << "root0_address_mod64=" << (root0 % 64u) << '\n'
               << "local_address_mod16=" << (local_address % 16u) << '\n'
               << "local_address_mod64=" << (local_address % 64u) << '\n'
               << "sampled_local_alignment16=" << local_aligned16 << "/" << root_count << '\n'
               << "sampled_local_alignment64=" << local_aligned64 << "/" << root_count << '\n';
    }

    void reference_cases(writer& out) {
        std::uint64_t state = 0x9e3779b97f4a7c15ull;
        out.row("reference", "fixed_compute_xorshift", 0, measure([&] {
                    std::uint64_t value = state;
                    for (int i = 0; i < 64; ++i) {
                        value ^= value << 13;
                        value ^= value >> 7;
                        value ^= value << 17;
                    }
                    state = value;
                    return value;
                }),
                -1, -1, -1, -1);
    }
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return 2;
    }
    std::string const directory = argv[1];
    write_layout_info(directory);
    writer out{directory};
    reference_cases(out);
    local_cases(out);
    hierarchy_cases(out);
    animation_cases(out);
    return g_correctness ? 0 : 1;
}
