// Headless unit tests: scene_tree ECS ownership ==============================
// Covers the stable scene_node::node_id assignment, recursive subtree adoption, clone
// detachment, component lookup, and cascading component destruction.
#include "vk_test.h"

#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <type_traits>
#include <utility>
#include <vector>

import deren.engine.scene_tree;

using deren::engine::scene_tree::scene;
using deren::engine::scene_tree::scene_node;
using deren::engine::scene_tree::scene_node_list;
using deren::utility::ecs::entity;

// P1: neither a tree node nor its sibling list is replaceable/swappable from outside the tree.
// The storage wrapper and the index-maintaining scene methods are the only move path.
static_assert(!std::is_move_constructible_v<scene_node>);
static_assert(!std::is_move_assignable_v<scene_node>);
static_assert(!std::is_swappable_v<scene_node>);
static_assert(!std::is_move_constructible_v<scene_node_list>);
static_assert(!std::is_move_assignable_v<scene_node_list>);
static_assert(!std::is_swappable_v<scene_node_list>);
static_assert(std::is_convertible_v<scene_node_list::iterator, scene_node_list::const_iterator>);
static_assert(std::is_convertible_v<scene_node_list::reverse_iterator, scene_node_list::const_reverse_iterator>);
static_assert(std::is_same_v<std::iterator_traits<scene_node_list::iterator>::value_type, scene_node>);
static_assert(std::is_same_v<std::iterator_traits<scene_node_list::const_iterator>::reference, scene_node const&>);
static_assert(std::is_same_v<decltype(*std::declval<scene_node_list::iterator>()), scene_node&>);

template <typename T>
concept has_public_local = requires(T& node) { node.local; };

static_assert(!has_public_local<scene_node>);
static_assert(std::is_same_v<decltype(std::declval<scene_node&>().local_matrix()), glm::mat4 const&>);
static_assert(std::is_same_v<decltype(std::declval<scene_node const&>().local_matrix()), glm::mat4 const&>);
static_assert(std::is_same_v<decltype(std::declval<scene_node&>().local_revision()), std::uint64_t>);
static_assert(std::is_same_v<decltype(std::declval<scene_node&>().set_local_matrix(std::declval<glm::mat4 const&>())), bool>);
static_assert(noexcept(std::declval<scene_node&>().local_matrix()));
static_assert(noexcept(std::declval<scene_node const&>().local_matrix()));
static_assert(noexcept(std::declval<scene_node&>().local_revision()));
static_assert(noexcept(std::declval<scene_node&>().set_local_matrix(std::declval<glm::mat4 const&>())));

namespace {
    struct marker {
        int value = 0;
    };
} // namespace

int main() {
    using namespace deren::engine::scene_tree;

    deren::vk_test::write_line("scene_node sizeof={} alignof={}", sizeof(scene_node), alignof(scene_node));

    // A root added to a scene gets a live ECS entity immediately.
    {
        scene world;
        scene_node& root = world.add_root();
        CHECK(root.node_id().valid());
        CHECK(components().alive(root.node_id()));
        CHECK(components().size() == 1);
        CHECK(world.find_node(root.node_id()) == &root);
    }

    // Children added below an attached node are registered without an explicit scene call.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node& child = root.add_child();
        CHECK(child.node_id().valid());
        CHECK(components().alive(child.node_id()));
        CHECK(world.find_node(child.node_id()) == &child);
        CHECK(child.node_id() != root.node_id());
    }

    // A detached subtree is adopted recursively, and its clone starts detached.
    {
        scene world;
        scene_node detached;
        scene_node& detached_child = detached.add_child();
        CHECK(!detached.node_id().valid());
        CHECK(!detached_child.node_id().valid());

        scene_node* const adopted_ptr = world.add_root(std::move(detached));
        CHECK(adopted_ptr != nullptr);
        scene_node& adopted = *adopted_ptr;
        CHECK(adopted.node_id().valid());
        CHECK(adopted.children.size() == 1);
        CHECK(adopted.children[0].node_id().valid());
        CHECK(components().size() == 2);

        scene_node copy = adopted.clone();
        CHECK(!copy.node_id().valid());
        CHECK(copy.children.size() == 1);
        CHECK(!copy.children[0].node_id().valid());

        entity const original_root_id = adopted.node_id();
        entity const original_child_id = adopted.children[0].node_id();
        scene_node* const cloned_ptr = world.add_root(std::move(copy));
        CHECK(cloned_ptr != nullptr);
        scene_node& cloned = *cloned_ptr;
        CHECK(cloned.node_id().valid());
        CHECK(cloned.node_id() != original_root_id);
        CHECK(cloned.children[0].node_id().valid());
        CHECK(cloned.children[0].node_id() != original_child_id);
        CHECK(components().size() == 4);
    }

    // A detached subtree moved under an attached parent is adopted there.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node detached;
        detached.add_child();
        scene_node* const moved_ptr = root.add_child(std::move(detached));
        CHECK(moved_ptr != nullptr);
        scene_node& moved = *moved_ptr;
        CHECK(moved.node_id().valid());
        CHECK(moved.children[0].node_id().valid());
        CHECK(world.find_node(moved.node_id()) == &moved);
    }

    // Public adoption overloads refuse attached nodes. Moving an attached node is reparent_node's job.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node& child = root.add_child();
        entity const root_id = root.node_id();
        entity const child_id = child.node_id();
        scene_node& other = world.add_root();
        entity const other_id = other.node_id();
        auto* const root_ptr = world.find_node(root_id);
        auto* const child_ptr = world.find_node(child_id);
        auto* const other_ptr = world.find_node(other_id);
        CHECK(root_ptr != nullptr);
        CHECK(child_ptr != nullptr);
        CHECK(other_ptr != nullptr);
        CHECK(root_ptr->owner_scene() == &world);
        CHECK(child_ptr->is_attached());
        CHECK(other_ptr->add_child(std::move(*child_ptr)) == nullptr);
        CHECK(world.add_root(std::move(*root_ptr)) == nullptr);
        CHECK(world.find_node(root_id) == root_ptr);
        CHECK(world.find_node(child_id) == child_ptr);
        CHECK(other_ptr->children.empty());
        CHECK(world.roots.size() == 2);
        CHECK(root_ptr->owner_scene() == &world);
        CHECK(child_ptr->owner_scene() == &world);

        // Cross-scene attachment and repeated attachment of a detached node are refused too.
        scene second;
        scene_node& second_root = second.add_root();
        CHECK(second.add_root(std::move(*root_ptr)) == nullptr);
        CHECK(second_root.add_child(std::move(*child_ptr)) == nullptr);
        CHECK(world.find_node(child_id) == child_ptr);
        scene_node detached;
        scene_node* const adopted = world.add_root(std::move(detached));
        CHECK(adopted != nullptr);
        auto* const root_now = world.find_node(root_id);
        auto* const other_now = world.find_node(other_id);
        CHECK(root_now != nullptr);
        CHECK(other_now != nullptr);
        CHECK(second.add_root(std::move(*adopted)) == nullptr);
        CHECK(root_now->add_child(std::move(*adopted)) == nullptr);
        CHECK(world.find_node(adopted->node_id()) == adopted);

        // reparent_node remains the supported path for an attached node.
        CHECK(world.reparent_node(child_id, other_id));
        CHECK(root_now->children.empty());
        CHECK(other_now->children.size() == 1);
        CHECK(world.find_node(child_id) == &other_now->children[0]);
    }

    // Detached self/ancestor/descendant attachment cannot form a cycle or duplicate a slot.
    {
        scene_node parent;
        scene_node& child = parent.add_child();
        CHECK(parent.add_child(std::move(parent)) == nullptr);
        CHECK(child.add_child(std::move(parent)) == nullptr);
        CHECK(parent.add_child(std::move(child)) == nullptr);
        CHECK(parent.children.size() == 1);
        CHECK(child.owner_scene() == nullptr);
        CHECK(!child.node_id().valid());
    }

    // Controlled iterators: arithmetic, indexing, const conversion and reverse conversion.
    {
        scene world;
        scene_node& root = world.add_root();
        for (int i = 0; i < 5; ++i) {
            root.add_child();
        }
        auto begin = root.children.begin();
        auto end = root.children.end();
        CHECK(end - begin == static_cast<std::ptrdiff_t>(root.children.size()));
        CHECK(&root.children[2] == &*(begin + 2));
        CHECK(&root.children[2] == &begin[2]);
        scene_node_list::const_iterator const_begin = begin;
        CHECK(const_begin == begin);
        CHECK(&*const_begin == &root.children[0]);
        auto reverse = root.children.rbegin();
        scene_node_list::const_reverse_iterator const_reverse = reverse;
        CHECK(&*reverse == &root.children.back());
        CHECK(&*const_reverse == &root.children.back());
        CHECK((reverse + 2) - reverse == 2);
        ++reverse;
        CHECK(&*reverse == &root.children[root.children.size() - 2]);
        CHECK(root.children.crbegin() == root.children.rbegin());
    }

    // Components live in the process-wide registry and cascade with the subtree.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node& child = root.add_child();
        marker* const value = components().try_emplace<marker>(child.node_id(), 7);
        CHECK(value != nullptr);
        CHECK(value != nullptr && value->value == 7);
        CHECK(components().has<marker>(child.node_id()));

        entity const root_id = root.node_id();
        entity const child_id = child.node_id();
        CHECK(world.destroy_node(root_id));
        CHECK(!components().alive(root_id));
        CHECK(!components().alive(child_id));
        CHECK(world.find_node(root_id) == nullptr);
        CHECK(world.find_node(child_id) == nullptr);
        CHECK(world.roots.empty());
        CHECK(components().size() == 0);
    }

    // Destroying a child leaves its parent and the parent's components alive.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node& child = root.add_child();
        CHECK(components().try_emplace<marker>(root.node_id(), 1) != nullptr);
        CHECK(components().try_emplace<marker>(child.node_id(), 2) != nullptr);

        entity const root_id = root.node_id();
        entity const child_id = child.node_id();
        CHECK(world.destroy_node(child_id));
        CHECK(root.children.empty());
        CHECK(components().alive(root_id));
        CHECK(!components().alive(child_id));
        CHECK(components().try_get<marker>(root_id) != nullptr);
        CHECK(components().try_get<marker>(child_id) == nullptr);
    }

    // clear() destroys every node entity and leaves the scene reusable.
    {
        scene world;
        world.add_root().add_child();
        world.add_root();
        CHECK(components().size() == 3);
        world.clear();
        CHECK(world.roots.empty());
        CHECK(components().size() == 0);

        scene_node& fresh = world.add_root();
        CHECK(fresh.node_id().valid());
        CHECK(components().alive(fresh.node_id()));
    }

    // Rejecting null / stale handles is a safe false/null, not a panic.
    {
        scene world;
        CHECK(!world.destroy_node(entity{}));
        CHECK(world.find_node(entity{}) == nullptr);
        scene_node& root = world.add_root();
        entity const stale = root.node_id();
        CHECK(world.destroy_node(stale));
        CHECK(!world.destroy_node(stale));
        CHECK(world.find_node(stale) == nullptr);
    }

    // reparent_node moves a subtree between parents, root list included, without renaming the nodes.
    {
        scene world;
        world.add_root().add_child().add_child();
        scene_node& second = world.add_root();
        entity const second_id = second.node_id();
        // add_root can reallocate the root list, so every access below goes through ids again.
        entity const subject_id = world.roots[0].children[0].node_id();
        entity const grandchild_id = world.roots[0].children[0].children[0].node_id();
        CHECK(components().size() == 4);

        // Under the other root: the moved node keeps its identity, the whole subtree comes along.
        CHECK(world.reparent_node(subject_id, second_id));
        CHECK(world.find_node(subject_id) != nullptr);
        CHECK(world.roots[0].children.empty());
        CHECK(world.roots[1].children.size() == 1);
        CHECK(world.roots[1].children[0].node_id() == subject_id);
        CHECK(world.roots[1].children[0].children.size() == 1);
        CHECK(world.roots[1].children[0].children[0].node_id() == grandchild_id);
        CHECK(components().alive(subject_id));
        CHECK(components().alive(grandchild_id));

        // Back to the root list: a null parent means "no parent".
        CHECK(world.reparent_node(subject_id, entity{}));
        CHECK(world.find_node(subject_id) != nullptr);
        CHECK(world.roots.size() == 3);
        CHECK(world.roots[2].node_id() == subject_id);

        // Already a root: the repeat still succeeds and does not duplicate the node.
        CHECK(world.reparent_node(subject_id, entity{}));
        CHECK(world.roots.size() == 3);
    }

    // The transform supplied to reparent_node is the local one; the world result follows the new parent.
    {
        scene world;
        world.add_root();
        world.add_root();
        glm::mat4 const parent_local = glm::translate(glm::mat4{1.0f}, glm::vec3{10.0f, 0.0f, 0.0f});
        CHECK(world.roots[0].set_local_matrix(parent_local));
        glm::mat4 const local = glm::translate(glm::mat4{1.0f}, glm::vec3{1.0f, 2.0f, 3.0f});
        CHECK(world.reparent_node(world.roots[1].node_id(), world.roots[0].node_id(), &local));
        CHECK(world.roots[0].children.size() == 1);
        CHECK(world.roots[0].children[0].local_matrix() == local);
    }

    // Local matrix accessors and revision tracking; equality is exact, not tolerance-based.
    {
        scene_node node;
        CHECK(node.local_matrix() == glm::mat4(1.0f));
        CHECK(node.local_revision() == 0);

        glm::mat4 const first = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 4.0f));
        CHECK(node.set_local_matrix(first));
        CHECK(node.local_matrix() == first);
        CHECK(node.local_revision() == 1);
        CHECK(!node.set_local_matrix(first));
        CHECK(node.local_revision() == 1);

        glm::mat4 near = first;
        near[0][0] = std::nextafter(near[0][0], 2.0f);
        CHECK(near[0][0] > first[0][0]);
        CHECK(node.set_local_matrix(near));
        CHECK(node.local_matrix() == near);
        CHECK(node.local_revision() == 2);

        glm::mat4 const& self = node.local_matrix();
        CHECK(!node.set_local_matrix(self));
        CHECK(node.local_revision() == 2);

        glm::mat4 positive_zero = glm::mat4(0.0f);
        glm::mat4 negative_zero = positive_zero;
        negative_zero[0][0] = -0.0f;
        CHECK(node.set_local_matrix(positive_zero));
        CHECK(node.local_revision() == 3);
        CHECK(!node.set_local_matrix(negative_zero));
        CHECK(node.local_revision() == 3);
    }

    // The setter accepts non-TRS matrices and records each actual change.
    {
        scene_node node;
        glm::mat4 const negative = glm::scale(glm::mat4(1.0f), glm::vec3(-2.0f, 1.0f, 3.0f));
        CHECK(node.set_local_matrix(negative));
        CHECK(node.local_matrix() == negative);
        CHECK(node.local_revision() == 1);

        glm::mat4 const singular = glm::mat4(0.0f);
        CHECK(node.set_local_matrix(singular));
        CHECK(node.local_matrix() == singular);
        CHECK(node.local_revision() == 2);

        glm::mat4 shear = glm::mat4(1.0f);
        shear[1][0] = 0.5f;
        CHECK(node.set_local_matrix(shear));
        CHECK(node.local_matrix() == shear);
        CHECK(node.local_revision() == 3);
    }

    // Unrelated field edits and local/world reads do not change either node's revision.
    {
        scene world;
        scene_node& root = world.add_root();
        glm::mat4 const root_local = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(root.set_local_matrix(root_local));
        scene_node& child = root.add_child();
        glm::mat4 const child_local = glm::scale(glm::mat4(1.0f), glm::vec3(3.0f));
        CHECK(child.set_local_matrix(child_local));
        entity const root_id = root.node_id();
        entity const child_id = child.node_id();

        glm::mat4 const parent_changed = glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f));
        CHECK(root.set_local_matrix(parent_changed));
        CHECK(root.local_revision() == 2);
        CHECK(child.local_matrix() == child_local);
        CHECK(child.local_revision() == 1);

        root.node_name = "renamed";
        root.visible = false;
        root.flags = 42u;
        CHECK(root.local_revision() == 2);
        CHECK(child.local_revision() == 1);

        (void)root.local_matrix();
        (void)root.local_revision();
        (void)child.local_matrix();
        (void)child.local_revision();
        glm::mat4 world_matrix(0.0f);
        glm::mat4 parent_world(0.0f);
        CHECK(world.find_world(child_id, world_matrix, &parent_world));
        CHECK(parent_world == parent_changed);
        CHECK(world.find_world(child_id, world_matrix, &parent_world));
        CHECK(world.find_world(root_id, world_matrix));
        CHECK(root.local_revision() == 2);
        CHECK(child.local_revision() == 1);
    }

    // Clone copies the matrix but starts every cloned node at revision zero.
    {
        scene_node source;
        glm::mat4 const root_local = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(source.set_local_matrix(root_local));
        CHECK(source.set_local_matrix(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f))));
        scene_node& child = source.add_child();
        glm::mat4 const child_local = glm::rotate(glm::mat4(1.0f), 0.25f, glm::vec3(0.0f, 1.0f, 0.0f));
        CHECK(child.set_local_matrix(child_local));

        scene_node copy = source.clone();
        CHECK(copy.local_matrix() == source.local_matrix());
        CHECK(copy.local_revision() == 0);
        CHECK(copy.children.size() == 1);
        CHECK(copy.children[0].local_matrix() == child_local);
        CHECK(copy.children[0].local_revision() == 0);
        CHECK(source.local_revision() == 2);
        CHECK(child.local_revision() == 1);
    }

    // Cross-level revisions stay independent and a clone evolves without changing its source.
    {
        scene tree;
        scene_node& chain_root = tree.add_root();
        CHECK(chain_root.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
        scene_node& chain_parent = chain_root.add_child();
        CHECK(chain_parent.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f))));
        scene_node& chain_child = chain_parent.add_child();
        CHECK(chain_child.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.0f, 0.0f))));
        scene_node& chain_leaf = chain_child.add_child();
        CHECK(chain_leaf.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(4.0f, 0.0f, 0.0f))));
        entity const leaf_id = chain_leaf.node_id();
        entity const child_id = chain_child.node_id();
        entity const root_id = chain_root.node_id();

        CHECK(chain_root.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f))));
        CHECK(chain_parent.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(6.0f, 0.0f, 0.0f))));
        CHECK(chain_child.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(7.0f, 0.0f, 0.0f))));
        CHECK(!chain_child.set_local_matrix(chain_child.local_matrix()));
        CHECK(chain_root.local_revision() == 2);
        CHECK(chain_parent.local_revision() == 2);
        CHECK(chain_child.local_revision() == 2);
        CHECK(chain_leaf.local_revision() == 1);
        glm::mat4 leaf_world{1.0f};
        CHECK(tree.find_world(leaf_id, leaf_world));
        CHECK(leaf_world[3].x == 22.0f);

        CHECK(tree.reparent_node(child_id, root_id));
        scene_node* const moved_child = tree.find_node(child_id);
        scene_node* const moved_leaf = tree.find_node(leaf_id);
        CHECK(moved_child != nullptr && moved_leaf != nullptr);
        if (moved_child != nullptr && moved_leaf != nullptr) {
            CHECK(moved_child->local_revision() == 2);
            CHECK(moved_leaf->local_revision() == 1);
            CHECK(moved_leaf->set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(8.0f, 0.0f, 0.0f))));
            CHECK(moved_leaf->local_revision() == 2);
            CHECK(tree.find_world(leaf_id, leaf_world));
            CHECK(leaf_world[3].x == 20.0f);
        }

        scene_node* const original = tree.find_node(root_id);
        CHECK(original != nullptr);
        if (original != nullptr) {
            scene_node copy = original->clone();
            CHECK(copy.local_revision() == 0);
            CHECK(copy.children.size() == 2);
            CHECK(copy.children[0].local_revision() == 0);
            CHECK(copy.children[1].children[0].local_revision() == 0);
            CHECK(copy.set_local_matrix(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f))));
            CHECK(copy.local_revision() == 1);
            CHECK(original->local_revision() == 2);
            CHECK(copy.children[0].local_revision() == 0);
        }
    }

    // Internal moves preserve revision, including root-list reallocation and child adoption.
    {
        scene world;
        scene_node detached;
        glm::mat4 const root_local = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(detached.set_local_matrix(root_local));
        scene_node& nested = detached.add_child();
        glm::mat4 const nested_local = glm::scale(glm::mat4(1.0f), glm::vec3(3.0f, 2.0f, 1.0f));
        CHECK(nested.set_local_matrix(nested_local));

        scene_node* const adopted = world.add_root(std::move(detached));
        CHECK(adopted != nullptr);
        if (adopted != nullptr) {
            entity const adopted_id = adopted->node_id();
            CHECK(adopted->local_matrix() == root_local);
            CHECK(adopted->local_revision() == 1);
            CHECK(adopted->children.size() == 1);
            CHECK(adopted->children[0].local_matrix() == nested_local);
            CHECK(adopted->children[0].local_revision() == 1);

            for (int i = 0; i < 64; ++i) {
                world.add_root();
            }
            scene_node* const relocated = world.find_node(adopted_id);
            CHECK(relocated != nullptr);
            if (relocated != nullptr) {
                CHECK(relocated->local_matrix() == root_local);
                CHECK(relocated->local_revision() == 1);
                CHECK(relocated->children.size() == 1);
                CHECK(relocated->children[0].local_matrix() == nested_local);
                CHECK(relocated->children[0].local_revision() == 1);

                scene_node child_tree;
                glm::mat4 const child_local = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 3.0f, 0.0f));
                CHECK(child_tree.set_local_matrix(child_local));
                scene_node* const added = relocated->add_child(std::move(child_tree));
                CHECK(added != nullptr);
                if (added != nullptr) {
                    CHECK(added->local_matrix() == child_local);
                    CHECK(added->local_revision() == 1);
                }
            }
        }
    }

    // Reparent migrates same-parent and moved-node matrix updates to set_local_matrix().
    {
        scene world;
        scene_node& parent = world.add_root();
        entity const parent_id = parent.node_id();
        scene_node& child = parent.add_child();
        scene_node& grandchild = child.add_child();
        CHECK(grandchild.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 2.0f, 0.0f))));
        glm::mat4 const first = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(child.set_local_matrix(first));
        entity const child_id = child.node_id();

        glm::mat4 const same = first;
        CHECK(world.reparent_node(child_id, parent.node_id(), &same));
        scene_node* const unchanged = world.find_node(child_id);
        CHECK(unchanged != nullptr);
        if (unchanged != nullptr) {
            CHECK(unchanged->local_matrix() == first);
            CHECK(unchanged->local_revision() == 1);
        }

        glm::mat4 const second = glm::scale(glm::mat4(1.0f), glm::vec3(4.0f, 5.0f, 6.0f));
        CHECK(world.reparent_node(child_id, parent.node_id(), &second));
        scene_node* const changed = world.find_node(child_id);
        CHECK(changed != nullptr);
        if (changed != nullptr) {
            CHECK(changed->local_matrix() == second);
            CHECK(changed->local_revision() == 2);
        }

        CHECK(world.reparent_node(child_id, entity{}));
        scene_node* const moved = world.find_node(child_id);
        CHECK(moved != nullptr);
        if (moved != nullptr) {
            CHECK(moved->local_matrix() == second);
            CHECK(moved->local_revision() == 2);
            CHECK(moved->children.size() == 1);
            CHECK(moved->children[0].local_revision() == 1);
        }
        scene_node* const remaining_parent = world.find_node(parent_id);
        CHECK(remaining_parent != nullptr);
        if (remaining_parent != nullptr) {
            CHECK(remaining_parent->children.empty());
        }
    }

    // Reparent copies new_local before detaching a sibling, so an alias into the source children stays valid.
    {
        scene world;
        scene_node& parent = world.add_root();
        entity const parent_id = parent.node_id();
        entity const first_id = parent.add_child().node_id();
        entity const second_id = parent.add_child().node_id();
        scene_node* const first = world.find_node(first_id);
        scene_node* const second = world.find_node(second_id);
        CHECK(first != nullptr);
        CHECK(second != nullptr);
        if (first != nullptr && second != nullptr) {
            glm::mat4 const first_local = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            CHECK(first->set_local_matrix(first_local));
            glm::mat4 const alias_local = glm::translate(glm::mat4(1.0f), glm::vec3(7.0f, 8.0f, 9.0f));
            CHECK(second->set_local_matrix(alias_local));

            CHECK(world.reparent_node(first_id, entity{}, &second->local_matrix()));
            scene_node* const moved = world.find_node(first_id);
            scene_node* const sibling = world.find_node(second_id);
            CHECK(moved != nullptr);
            CHECK(sibling != nullptr);
            if (moved != nullptr) {
                CHECK(moved->local_matrix() == alias_local);
                CHECK(moved->local_revision() == 2);
            }
            if (sibling != nullptr) {
                CHECK(sibling->local_matrix() == alias_local);
                CHECK(sibling->local_revision() == 1);
            }
            scene_node* const remaining_parent = world.find_node(parent_id);
            CHECK(remaining_parent != nullptr);
            if (remaining_parent != nullptr) {
                CHECK(remaining_parent->children.size() == 1);
            }
            CHECK(world.roots.size() == 2);
        }
    }

    // Failed reparents leave hierarchy, local matrix and local revision untouched.
    {
        scene world;
        scene_node& root = world.add_root();
        glm::mat4 const root_local = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f));
        CHECK(root.set_local_matrix(root_local));
        scene_node& child = root.add_child();
        glm::mat4 const child_local = glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
        CHECK(child.set_local_matrix(child_local));
        entity const root_id = root.node_id();
        entity const child_id = child.node_id();
        glm::mat4 const replacement = glm::scale(glm::mat4(1.0f), glm::vec3(4.0f));
        entity const missing{999999u, 1u};

        CHECK(!world.reparent_node(entity{}, entity{}, &replacement));
        CHECK(!world.reparent_node(root_id, missing, &replacement));
        CHECK(!world.reparent_node(root_id, child_id, &replacement));
        CHECK(!world.reparent_node(root_id, root_id, &replacement));
        CHECK(!world.reparent_node(child_id, child_id, &replacement));

        scene_node* const unchanged_root = world.find_node(root_id);
        scene_node* const unchanged_child = world.find_node(child_id);
        CHECK(unchanged_root == &root);
        CHECK(unchanged_child == &child);
        if (unchanged_root != nullptr) {
            CHECK(unchanged_root->local_matrix() == root_local);
            CHECK(unchanged_root->local_revision() == 1);
            CHECK(unchanged_root->owner_scene() == &world);
        }
        if (unchanged_child != nullptr) {
            CHECK(unchanged_child->local_matrix() == child_local);
            CHECK(unchanged_child->local_revision() == 1);
            CHECK(unchanged_child->owner_scene() == &world);
        }
        CHECK(world.roots.size() == 1);
        CHECK(root.children.size() == 1);
        CHECK(root.children[0].node_id() == child_id);
        CHECK(root.owner_scene() == &world);
    }

    // Cycles are refused: a node cannot move onto itself or under its own descendant.
    {
        scene world;
        scene_node& root = world.add_root();
        scene_node& middle = root.add_child();
        scene_node& leaf = middle.add_child();
        CHECK(!world.reparent_node(root.node_id(), root.node_id()));
        CHECK(!world.reparent_node(root.node_id(), leaf.node_id()));
        CHECK(!world.reparent_node(root.node_id(), middle.node_id()));
        CHECK(world.roots.size() == 1);
        CHECK(world.find_node(root.node_id()) == &root);

        // A parent that is not in this scene is refused too.
        scene other;
        scene_node& foreign = other.add_root();
        CHECK(!world.reparent_node(middle.node_id(), foreign.node_id()));
        CHECK(root.children.size() == 1);
    }

    // flags are opaque storage: clone() carries them, and the scene never consults them.
    {
        scene world;
        scene_node& root = world.add_root();
        root.flags = 0xDEADBEEFu;
        scene_node copy = root.clone();
        CHECK(copy.flags == 0xDEADBEEFu);
        CHECK(!world.reparent_node(entity{}, entity{}));
    }

    // Indexed paths survive root/child relocation, suffix shifts and reparenting into a shifted sibling.
    {
        scene world;
        scene other;
        auto const first = world.add_root().node_id();
        auto const middle = world.add_root().node_id();
        auto const target = world.add_root().node_id();
        auto const branch = world.find_node(first)->add_child().node_id();
        auto const leaf = world.find_node(branch)->add_child().node_id();
        auto const sibling = world.find_node(first)->add_child().node_id();
        for (int i = 0; i < 100; ++i) {
            world.add_root();
            world.find_node(first)->add_child();
        }
        scene const& view = world;
        CHECK(view.find_node(leaf) == &world.roots[0].children[0].children[0]);
        CHECK(other.find_node(leaf) == nullptr);
        CHECK(!other.destroy_node(leaf));
        CHECK(!world.reparent_node(branch, other.add_root().node_id()));
        CHECK(world.destroy_node(middle));
        CHECK(world.find_node(target) == &world.roots[1]);
        auto const recycled = world.add_root().node_id();
        CHECK(recycled.index == middle.index && recycled.generation != middle.generation);
        CHECK(!world.find_node(middle));
        CHECK(world.reparent_node(branch, sibling));
        CHECK(world.find_node(sibling) == &world.roots[0].children[0]);
        CHECK(world.find_node(leaf) == &world.roots[0].children[0].children[0].children[0]);
        CHECK(world.reparent_node(first, target));
        CHECK(world.find_node(target) == &world.roots[0]);
        CHECK(!world.reparent_node(target, leaf));
        CHECK(world.find_node(leaf)->node_id() == leaf);
        CHECK(world.destroy_node(branch));
        CHECK(!world.find_node(leaf));
        CHECK(world.find_node(sibling) != nullptr);
        world.clear();
        CHECK(!world.find_node(recycled));
        CHECK(!world.find_node(target));
    }

    // Longer than the inline path. Read current matrices, including direct local edits.
    {
        scene world;
        auto& root = world.add_root();
        CHECK(root.set_local_matrix(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 4.0f))));
        auto* tail = &root;
        for (int i = 0; i < 96; ++i) {
            tail = &tail->add_child();
            CHECK(tail->set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
        }
        auto const id = tail->node_id();
        glm::mat4 result(0.0f);
        CHECK(world.find_node(id) == tail);
        glm::mat4 parent(0.0f);
        CHECK(world.find_world(id, result, &parent));
        CHECK(result[3].x == 192.0f);
        CHECK(parent[3].x == 190.0f);
        CHECK(root.set_local_matrix(glm::mat4(1.0f)));
        CHECK(world.find_world(id, result));
        CHECK(result[3].x == 96.0f);
        CHECK(world.reparent_node(id, entity{}));
        CHECK(world.find_world(id, result, &parent));
        CHECK(parent == glm::mat4(1.0f));
        CHECK(result[3].x == 1.0f);
        CHECK(world.destroy_node(id));
        CHECK(!world.find_world(id, result));
        CHECK(result[3].x == 1.0f);
    }

    // Indexed node pointers survive root/child vector reallocation and erase shifts.
    {
        scene world;
        std::vector<entity> roots;
        for (int i = 0; i < 80; ++i) {
            roots.push_back(world.add_root().node_id());
        }
        for (int i = 0; i < 80; ++i) {
            CHECK(world.find_node(roots[i]) == &world.roots[i]);
        }
        CHECK(world.destroy_node(roots[0]));
        roots.erase(roots.begin());
        for (std::size_t i = 0; i < roots.size(); ++i) {
            CHECK(world.find_node(roots[i]) == &world.roots[i]);
        }
        scene_node detached;
        auto& detached_child = detached.add_child();
        CHECK(detached_child.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f))));
        auto* const added_ptr = world.add_root(std::move(detached));
        CHECK(added_ptr != nullptr);
        auto& added = *added_ptr;
        for (std::size_t i = 0; i < roots.size(); ++i) {
            CHECK(world.find_node(roots[i]) == &world.roots[i]);
        }
        CHECK(world.find_node(added.node_id()) == &world.roots.back());
        CHECK(world.find_node(added.children[0].node_id()) == &added.children[0]);
        glm::mat4 added_world(0.0f);
        CHECK(world.find_world(added.children[0].node_id(), added_world));
        CHECK(added_world[3].x == 5.0f);
    }

    // Children moved by reallocation, erasing one sibling and reparenting another.
    {
        scene world;
        scene_node& root = world.add_root();
        std::vector<entity> children;
        for (int i = 0; i < 100; ++i) {
            children.push_back(root.add_child().node_id());
        }
        for (int i = 0; i < 100; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i]);
        }
        entity const destination = root.add_child().node_id();
        for (int i = 0; i < 100; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i]);
        }
        CHECK(world.find_node(destination) == &root.children[100]);
        entity const moved = children[40];
        entity const moved_child = world.find_node(moved)->add_child().node_id();
        CHECK(world.find_node(moved_child) == &root.children[40].children[0]);
        CHECK(world.reparent_node(moved, destination));
        for (int i = 0; i < 40; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i]);
        }
        for (int i = 41; i < 100; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i - 1]);
        }
        CHECK(world.find_node(destination) == &root.children[99]);
        CHECK(world.find_node(moved) == &root.children[99].children[0]);
        CHECK(world.find_node(moved_child) == &root.children[99].children[0].children[0]);
        CHECK(world.destroy_node(children[0]));
        for (int i = 1; i < 40; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i - 1]);
        }
        for (int i = 41; i < 100; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i - 2]);
        }
        CHECK(world.find_node(destination) == &root.children[98]);
        CHECK(!world.find_node(children[0]));
    }

    // Moving a child in through add_child(scene_node) refreshes existing siblings and adopts the subtree.
    {
        scene world;
        scene_node& root = world.add_root();
        std::vector<entity> children;
        for (int i = 0; i < 64; ++i) {
            children.push_back(root.add_child().node_id());
        }
        scene_node detached;
        CHECK(detached.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f))));
        auto& nested = detached.add_child();
        CHECK(nested.set_local_matrix(glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.0f, 0.0f))));
        auto* const added_ptr = root.add_child(std::move(detached));
        CHECK(added_ptr != nullptr);
        auto& added = *added_ptr;
        for (int i = 0; i < 64; ++i) {
            CHECK(world.find_node(children[i]) == &root.children[i]);
        }
        CHECK(world.find_node(added.node_id()) == &root.children[64]);
        CHECK(added.children.size() == 1);
        CHECK(world.find_node(added.children[0].node_id()) == &added.children[0]);
        glm::mat4 added_world(0.0f);
        CHECK(world.find_world(added.children[0].node_id(), added_world));
        CHECK(added_world[3].x == 5.0f);
    }

    // Batch removal: all children, a child range and a root range keep the survivors indexed.
    {
        scene world;
        entity const keep = world.add_root().node_id();
        scene_node* const parent = world.find_node(keep);
        std::vector<entity> children;
        for (int i = 0; i < 20; ++i) {
            children.push_back(parent->add_child().node_id());
        }
        entity const grandchild = world.find_node(children[5])->add_child().node_id();
        CHECK(world.destroy_children(keep, 0, 0));
        CHECK(!world.destroy_children(keep, 21, 0));
        CHECK(!world.destroy_children(keep, 0, 21));
        CHECK(world.destroy_children(keep, 4, 3));
        for (int i = 0; i < 4; ++i) {
            CHECK(world.find_node(children[i]) == &parent->children[i]);
        }
        for (int i = 7; i < 20; ++i) {
            CHECK(world.find_node(children[i]) == &parent->children[i - 3]);
        }
        CHECK(!world.find_node(children[4]));
        CHECK(!world.find_node(children[6]));
        CHECK(!world.find_node(grandchild));
        CHECK(!components().alive(grandchild));
        CHECK(world.find_node(keep) == parent);
        CHECK(world.destroy_children(keep));
        CHECK(parent->children.empty());
        CHECK(world.find_node(keep) == parent);
        CHECK(!world.destroy_children(entity{}));
        CHECK(world.destroy_children(keep));
    }
    {
        scene world;
        std::vector<entity> roots;
        for (int i = 0; i < 10; ++i) {
            roots.push_back(world.add_root().node_id());
        }
        CHECK(world.destroy_roots(0, 0));
        CHECK(!world.destroy_roots(11, 0));
        CHECK(!world.destroy_roots(0, 11));
        CHECK(world.destroy_roots(2, 3));
        CHECK(world.roots.size() == 7);
        CHECK(world.find_node(roots[0]) == &world.roots[0]);
        CHECK(world.find_node(roots[1]) == &world.roots[1]);
        CHECK(world.find_node(roots[5]) == &world.roots[2]);
        CHECK(world.find_node(roots[9]) == &world.roots[6]);
        CHECK(!world.find_node(roots[2]));
        CHECK(!world.find_node(roots[4]));
        CHECK(world.destroy_roots(0, world.roots.size()));
        CHECK(world.roots.empty());
    }

    return deren::vk_test::finish("test_scene_tree");
}
