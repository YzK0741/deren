// Opt-in CPU benchmark for scene-tree node lookup.
//
// The indexed tree keeps a node_location record per attached node (owner, parent handle and the
// node pointer), so find_node(entity) is one lookup instead of a tree walk. The legacy scan below
// is the pre-index pre-order walk the index replaced, reproduced on the public tree fields and
// timed against the indexed path on the same world and the same target.
//
// This is a measurement tool, not a test: bench_scene_tree is EXCLUDE_FROM_ALL and is not in CTest.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <glm/glm.hpp>
#include <vector>

import deren.engine.scene_tree;

using deren::engine::scene_tree::scene;
using deren::engine::scene_tree::scene_node;
using deren::utility::ecs::entity;

namespace {
    constexpr int trials = 5;
    constexpr std::size_t warmup_calls = 64;

    // Before node_location, find_node(entity) walked the whole tree in pre-order with a pointer stack.
    [[nodiscard]] scene_node* legacy_find_node(scene& tree, entity const id) {
        if (!id.valid()) {
            return nullptr;
        }
        std::vector<scene_node*> stack;
        for (auto it = tree.roots.rbegin(); it != tree.roots.rend(); ++it) {
            stack.push_back(&*it);
        }
        while (!stack.empty()) {
            scene_node* const current = stack.back();
            stack.pop_back();
            if (current->node_id() == id) {
                return current;
            }
            for (auto it = current->children.rbegin(); it != current->children.rend(); ++it) {
                stack.push_back(&*it);
            }
        }
        return nullptr;
    }

    // Best-of-trials nanoseconds per call. The caller returns an integer so the timed loop stays
    // observable to the optimizer.
    template <class Call> [[nodiscard]] double best_nanoseconds(Call&& call, int const iterations) {
        std::uintptr_t volatile sink = 0;
        for (std::size_t i = 0; i < warmup_calls; ++i) {
            sink ^= static_cast<std::uintptr_t>(call());
        }
        double best = 0.0;
        for (int trial = 0; trial < trials; ++trial) {
            auto const start = std::chrono::steady_clock::now();
            for (int i = 0; i < iterations; ++i) {
                sink ^= static_cast<std::uintptr_t>(call());
            }
            auto const end = std::chrono::steady_clock::now();
            double const per_call = std::chrono::duration<double, std::nano>(end - start).count() / double(iterations);
            if (trial == 0 || per_call < best) {
                best = per_call;
            }
        }
        return best;
    }

    [[nodiscard]] bool report_lookup(char const* name, scene& world, entity const target, int const nodes, int const depth,
                                     int const iterations) {
        scene_node* const legacy = legacy_find_node(world, target);
        scene_node* const indexed = world.find_node(target);
        bool const match = legacy == indexed;
        double const legacy_ns = best_nanoseconds(
            [&]() -> std::uintptr_t { return reinterpret_cast<std::uintptr_t>(legacy_find_node(world, target)); }, iterations);
        double const indexed_ns = best_nanoseconds(
            [&]() -> std::uintptr_t { return reinterpret_cast<std::uintptr_t>(world.find_node(target)); }, iterations);
        std::printf("%-20s %7d %6d %9d %11.1f %11.1f %8.1fx %s\n", name, nodes, depth, iterations, legacy_ns, indexed_ns,
                    legacy_ns / indexed_ns, match ? "yes" : "NO");
        return match;
    }
} // namespace

int main() {
    bool ok = true;

    std::printf("find_node(entity): best of %d trials\n", trials);
    std::printf("%-20s %7s %6s %9s %11s %11s %9s %s\n", "case", "nodes", "depth", "iters", "scan ns", "indexed ns", "speedup",
                "match");

    {
        scene world;
        scene_node* tail = &world.add_root();
        constexpr int depth = 128;
        for (int i = 0; i < depth; ++i) {
            tail = &tail->add_child();
        }
        ok &= report_lookup("chain-128", world, tail->node_id(), depth + 1, depth, 10000);
    }
    {
        scene world;
        scene_node* tail = &world.add_root();
        constexpr int depth = 1024;
        for (int i = 0; i < depth; ++i) {
            tail = &tail->add_child();
        }
        ok &= report_lookup("chain-1024", world, tail->node_id(), depth + 1, depth, 1000);
    }
    {
        scene world;
        scene_node& root = world.add_root();
        constexpr int children = 10000;
        for (int i = 0; i < children; ++i) {
            root.add_child();
        }
        // The last child is the legacy scan's worst case.
        ok &= report_lookup("wide-10000", world, root.children.back().node_id(), children + 1, 1, 1000);
    }
    {
        scene world;
        scene_node& root = world.add_root();
        constexpr int branching = 20;
        entity target{};
        for (int i = 0; i < branching; ++i) {
            scene_node& branch = root.add_child();
            for (int j = 0; j < branching; ++j) {
                scene_node& middle = branch.add_child();
                for (int k = 0; k < branching; ++k) {
                    target = middle.add_child().node_id();
                }
            }
        }
        constexpr int nodes = 1 + branching + branching * branching + branching * branching * branching;
        ok &= report_lookup("mixed-8421", world, target, nodes, 3, 1000);
    }
    {
        scene world;
        scene_node& root = world.add_root();
        entity const stale = root.add_child().node_id();
        world.destroy_node(stale);
        ok &= report_lookup("stale-handle", world, stale, 1, 1, 20000);
    }

    std::printf("\nfind_world(entity): indexed composition, best of %d trials\n", trials);
    std::printf("%-20s %7s %6s %12s %s\n", "case", "nodes", "depth", "ns/call", "ok");

    auto report_world = [&](char const* name, scene& world, entity const target, int const nodes, int const depth,
                            int const iterations) {
        glm::mat4 composed{1.0f};
        glm::mat4 parent{1.0f};
        bool const found = world.find_world(target, composed, &parent);
        double const ns = best_nanoseconds(
            [&]() -> std::uintptr_t { return world.find_world(target, composed, &parent) ? 1u : 0u; }, iterations);
        std::printf("%-20s %7d %6d %12.1f %s\n", name, nodes, depth, ns, found ? "yes" : "NO");
        ok &= found;
    };

    {
        scene world;
        scene_node* tail = &world.add_root();
        constexpr int depth = 128;
        for (int i = 0; i < depth; ++i) {
            tail = &tail->add_child();
        }
        report_world("chain-128", world, tail->node_id(), depth + 1, depth, 10000);
    }
    {
        scene world;
        scene_node* tail = &world.add_root();
        constexpr int depth = 1024;
        for (int i = 0; i < depth; ++i) {
            tail = &tail->add_child();
        }
        report_world("chain-1024", world, tail->node_id(), depth + 1, depth, 2000);
    }
    // 5D.1: the same depths as the managed query benchmark, so the native composition layer can be
    // compared with the full C# ABI query without a resolver or module-lookup term.
    for (int const depth : {1, 8, 32}) {
        scene world;
        scene_node* tail = &world.add_root();
        for (int i = 0; i < depth; ++i) {
            tail = &tail->add_child();
        }
        char name[32];
        std::snprintf(name, sizeof(name), "chain-%d", depth);
        int const iterations = depth == 1 ? 100000 : depth == 8 ? 20000 : 4000;
        report_world(name, world, tail->node_id(), depth + 1, depth, iterations);
    }
    {
        scene world;
        scene_node& root = world.add_root();
        constexpr int branching = 20;
        entity target{};
        for (int i = 0; i < branching; ++i) {
            scene_node& branch = root.add_child();
            for (int j = 0; j < branching; ++j) {
                scene_node& middle = branch.add_child();
                for (int k = 0; k < branching; ++k) {
                    target = middle.add_child().node_id();
                }
            }
        }
        constexpr int nodes = 1 + branching + branching * branching + branching * branching * branching;
        report_world("mixed-8421", world, target, nodes, 3, 2000);
    }

    std::printf("\nstructural operations on a 4096-sibling tree (indexed path only)\n");
    {
        scene world;
        entity const first = world.add_root().node_id();
        entity const second = world.add_root().node_id();
        constexpr int siblings = 4096;
        for (int i = 0; i < siblings; ++i) {
            world.find_node(first)->add_child();
            world.find_node(second)->add_child();
        }
        entity const moving = world.find_node(first)->children.front().node_id();
        double const same_ns =
            best_nanoseconds([&]() -> std::uintptr_t { return world.reparent_node(moving, first) ? 1u : 0u; }, 2000);
        bool moved = true;
        double const cross_pair_ns = best_nanoseconds(
            [&]() -> std::uintptr_t {
                bool const to_second = world.reparent_node(moving, second);
                bool const to_first = world.reparent_node(moving, first);
                moved = moved && to_second && to_first;
                return to_second && to_first ? 1u : 0u;
            },
            1000);
        ok &= moved;
        std::printf("%-20s %12.1f ns/call\n", "reparent same-parent", same_ns);
        std::printf("%-20s %12.1f ns/call\n", "reparent cross-root", cross_pair_ns / 2.0);
    }
    {
        constexpr int children = 10000;
        auto destroy_cost = [&](bool from_front) -> double {
            double best = 0.0;
            for (int trial = 0; trial < 3; ++trial) {
                scene world;
                scene_node& root = world.add_root();
                for (int i = 0; i < children; ++i) {
                    root.add_child();
                }
                auto const start = std::chrono::steady_clock::now();
                for (int i = 0; i < children; ++i) {
                    entity const id = from_front ? root.children.front().node_id() : root.children.back().node_id();
                    if (!world.destroy_node(id)) {
                        ok = false;
                    }
                }
                auto const end = std::chrono::steady_clock::now();
                double const ns = std::chrono::duration<double, std::nano>(end - start).count() / double(children);
                if (trial == 0 || ns < best) {
                    best = ns;
                }
            }
            return best;
        };
        std::printf("%-20s %12.1f ns/call\n", "destroy front child", destroy_cost(true));
        std::printf("%-20s %12.1f ns/call\n", "destroy back child", destroy_cost(false));
    }

    std::printf("\nbulk removal of 10000 children\n");
    {
        constexpr int children = 10000;
        auto timed = [&](auto&& action) -> double {
            double best = 0.0;
            for (int trial = 0; trial < 3; ++trial) {
                scene world;
                scene_node& root = world.add_root();
                for (int i = 0; i < children; ++i) {
                    root.add_child();
                }
                auto const start = std::chrono::steady_clock::now();
                action(world, root);
                auto const end = std::chrono::steady_clock::now();
                double const seconds = std::chrono::duration<double>(end - start).count();
                if (trial == 0 || seconds < best) {
                    best = seconds;
                }
            }
            return best;
        };
        double const all = timed([&](scene& world, scene_node& root) {
            if (!world.destroy_children(root.node_id())) {
                ok = false;
            }
        });
        std::printf("%-28s %9.3f ms %9.1f ns/node\n", "destroy_children all", all * 1.0e3, all * 1.0e9 / children);
        double const half = timed([&](scene& world, scene_node& root) {
            if (!world.destroy_children(root.node_id(), 0, children / 2)) {
                ok = false;
            }
        });
        std::printf("%-28s %9.3f ms %9.1f ns/removed\n", "destroy_children front half", half * 1.0e3,
                    half * 1.0e9 / (children / 2));
    }

    std::printf("\n%s\n", ok ? "all benchmark checks passed" : "BENCHMARK CHECK FAILED");
    return ok ? 0 : 1;
}
