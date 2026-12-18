module;

#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

module deren.engine.scene_tree;
import deren.vstd;
import deren.utility.shared;

namespace deren::engine::scene_tree {
    scene_node_list::scene_node_list() noexcept = default;
    scene_node_list::~scene_node_list() noexcept = default;
    scene_node_list::scene_node_list(scene_node_list&&) noexcept = default;
    scene_node_list& scene_node_list::operator=(scene_node_list&&) noexcept = default;

    std::size_t scene_node_list::size() const noexcept {
        return nodes.size();
    }

    bool scene_node_list::empty() const noexcept {
        return nodes.empty();
    }

    scene_node& scene_node_list::operator[](std::size_t const index) noexcept {
        return nodes[index].node;
    }

    scene_node const& scene_node_list::operator[](std::size_t const index) const noexcept {
        return nodes[index].node;
    }

    scene_node& scene_node_list::front() noexcept {
        return nodes.front().node;
    }

    scene_node const& scene_node_list::front() const noexcept {
        return nodes.front().node;
    }

    scene_node& scene_node_list::back() noexcept {
        return nodes.back().node;
    }

    scene_node const& scene_node_list::back() const noexcept {
        return nodes.back().node;
    }

    scene_node_list::iterator scene_node_list::begin() noexcept {
        return iterator{nodes.data()};
    }

    scene_node_list::iterator scene_node_list::end() noexcept {
        return iterator{nodes.data() + nodes.size()};
    }

    scene_node_list::const_iterator scene_node_list::begin() const noexcept {
        return const_iterator{nodes.data()};
    }

    scene_node_list::const_iterator scene_node_list::end() const noexcept {
        return const_iterator{nodes.data() + nodes.size()};
    }

    scene_node_list::const_iterator scene_node_list::cbegin() const noexcept {
        return begin();
    }

    scene_node_list::const_iterator scene_node_list::cend() const noexcept {
        return end();
    }

    scene_node_list::reverse_iterator scene_node_list::rbegin() noexcept {
        return reverse_iterator{end()};
    }

    scene_node_list::reverse_iterator scene_node_list::rend() noexcept {
        return reverse_iterator{begin()};
    }

    scene_node_list::const_reverse_iterator scene_node_list::rbegin() const noexcept {
        return const_reverse_iterator{end()};
    }

    scene_node_list::const_reverse_iterator scene_node_list::rend() const noexcept {
        return const_reverse_iterator{begin()};
    }

    scene_node_list::const_reverse_iterator scene_node_list::crbegin() const noexcept {
        return rbegin();
    }

    scene_node_list::const_reverse_iterator scene_node_list::crend() const noexcept {
        return rend();
    }

    scene_node& scene_node_list::emplace_back() {
        nodes.emplace_back();
        return nodes.back().node;
    }

    void scene_node_list::push_back(scene_node&& node) {
        nodes.push_back(slot{std::move(node)});
    }

    void scene_node_list::erase(std::size_t const index) {
        nodes.erase(nodes.begin() + static_cast<std::ptrdiff_t>(index));
    }

    void scene_node_list::erase(std::size_t const first, std::size_t const count) {
        nodes.erase(nodes.begin() + static_cast<std::ptrdiff_t>(first),
                    nodes.begin() + static_cast<std::ptrdiff_t>(first + count));
    }

    void scene_node_list::clear() noexcept {
        nodes.clear();
    }

    void scene_node_list::reserve(std::size_t const capacity) {
        nodes.reserve(capacity);
    }

    scene_node_list::slot const* scene_node_list::slot_data() const noexcept {
        return nodes.data();
    }

    scene_node_list::slot* scene_node_list::slot_data() noexcept {
        return nodes.data();
    }

    namespace {
        using deren::utility::ecs::entity;

        // One record per attached node. The node pointer moves with its sibling vector and is
        // refreshed wherever that vector reallocates or shifts elements; owner, parent and slot
        // describe the placement.
        struct node_location {
            scene const* owner;
            entity parent;
            scene_node* node;
            std::size_t index;
        };

        node_location const* location(scene const& tree, entity id) noexcept {
            auto const* item = components().try_get<node_location>(id);
            return item != nullptr && item->owner == &tree ? item : nullptr;
        }

        node_location* location(scene& tree, entity id) noexcept {
            auto* item = components().try_get<node_location>(id);
            return item != nullptr && item->owner == &tree ? item : nullptr;
        }

        // Refresh the stored node pointers of siblings[first..] after the vector moves elements.
        void refresh_node_pointers(scene& tree, scene_node_list& siblings, std::size_t const first) noexcept {
            auto* locations = components().try_pool<node_location>();
            if (locations == nullptr) {
                return;
            }
            for (std::size_t i = first; i < siblings.size(); ++i) {
                scene_node& node = siblings[i];
                if (auto* item = locations->try_get(node.node_id())) {
                    if (item->owner == &tree) {
                        item->node = &node;
                        item->index = i;
                    }
                }
            }
        }

        // true when @p ancestor is @p node itself or sits above it in the same scene
        bool ancestor_of(scene const& tree, entity ancestor, entity node) noexcept {
            auto const* pool = components().try_pool<node_location>();
            if (pool == nullptr) {
                return false;
            }
            for (auto current = node; current.valid();) {
                if (current == ancestor) {
                    return true;
                }
                auto const* item = pool->try_get(current);
                if (item == nullptr || item->owner != &tree) {
                    return false;
                }
                current = item->parent;
            }
            return false;
        }

    } // namespace

    deren::utility::ecs::registry& components() noexcept {
        static deren::utility::ecs::registry registry;
        return registry;
    }

    void scene::destroy_node_components(scene_node& node) noexcept {
        for (scene_node& child : node.children) {
            destroy_node_components(child);
        }
        if (node.node_identity.valid()) {
            (void)components().destroy(node.node_identity);
        }
        node.node_identity = deren::utility::ecs::null_entity;
        node.scene_owner = nullptr;
    }

    // Erasing shifts only the following siblings. Their descendants retain the same parent IDs.
    bool scene::remove_from_parent(entity const id, entity const parent_handle, scene_node* const where_node,
                                   std::size_t const where_index, scene_node* const moved) {
        auto* siblings = &this->roots;
        if (parent_handle.valid()) {
            auto* parent = this->find_node(parent_handle);
            if (parent == nullptr) {
                return false;
            }
            siblings = &parent->children;
        }
        if (where_index >= siblings->size() || where_node != &(*siblings)[where_index]) {
            return false;
        }
        if ((*siblings)[where_index].node_id() != id) {
            return false;
        }
        auto& node = (*siblings)[where_index];
        if (moved != nullptr) {
            *moved = std::move(node);
        } else {
            destroy_node_components(node);
        }
        siblings->erase(where_index);
        refresh_node_pointers(*this, *siblings, where_index);
        return true;
    }

    // Destroy a contiguous sibling range and refresh the survivors in one pass.
    void scene::destroy_range(scene_node_list& siblings, std::size_t const first, std::size_t const count) {
        for (std::size_t i = first; i < first + count; ++i) {
            destroy_node_components(siblings[i]);
        }
        siblings.erase(first, count);
        refresh_node_pointers(*this, siblings, first);
    }

    void update_world(scene_node& node, glm::mat4 const& parent_world) {
        glm::mat4 const world = parent_world * node.local_matrix();
        if (node.primitive_leaf) {
            node.primitive_leaf->set_world(world);
        }
        for (scene_node& child : node.children) {
            update_world(child, world);
        }
    }

    // DFS pre-order over every root of the scene: the iterator keeps an explicit stack of
    // {node, depth} frames; ++ pops the visited node and pushes its children (reversed so the
    // first child is visited next). Only valid while the tree structure is frozen (see
    // scene_iterator in scene_tree.cppm): no make/import/clear / child-vector pushes while
    // iterators live.
    scene_iterator::scene_iterator(scene& parent) {
        for (auto it = parent.roots.rbegin(); it != parent.roots.rend(); ++it) {
            this->stack.emplace_back(&*it, 0); // roots sit at depth 0
        }
        this->exhausted = this->stack.empty();
    }

    scene_node& scene_iterator::operator*() const noexcept {
        return *this->stack.back().first;
    }

    scene_node* scene_iterator::operator->() const noexcept {
        return this->stack.back().first;
    }

    scene_iterator& scene_iterator::operator++() {
        scene_node* const current = this->stack.back().first;
        std::size_t const child_depth = this->stack.back().second + 1;
        this->stack.pop_back();
        for (auto it = current->children.rbegin(); it != current->children.rend(); ++it) {
            this->stack.emplace_back(&*it, child_depth);
        }
        if (this->stack.empty()) {
            this->exhausted = true;
        }
        return *this;
    }

    scene_node scene_node::clone() const {
        scene_node copy;
        copy.node_name = this->node_name;
        copy.local_ = this->local_;
        // copy.revision stays 0: a clone starts a new local-transform baseline.
        copy.source_index = this->source_index;
        copy.import_instance = this->import_instance;
        copy.visible = this->visible;
        copy.flags = this->flags;
        // A clone is a detached subtree: it gets fresh identities when a scene adopts it.
        copy.node_identity = deren::utility::ecs::null_entity;
        copy.scene_owner = nullptr;
        copy.children.reserve(this->children.size());
        for (scene_node const& child : this->children) {
            copy.children.push_back(child.clone());
        }
        // primitive leaves are intentionally NOT cloned: the runtime creates and registers them
        // once; a copy keeps the null leaf
        return copy;
    }

    scene_node& scene_node::add_child() {
        auto const* const before = this->children.slot_data();
        this->children.emplace_back();
        scene_node& child = this->children.back();
        if (this->scene_owner != nullptr) {
            if (this->children.slot_data() != before) {
                refresh_node_pointers(*this->scene_owner, this->children, 0);
            }
            this->scene_owner->register_subtree(child, this->node_identity, this->children.size() - 1);
        }
        return child;
    }

    scene_node& scene_node::attach_child(scene_node&& child) noexcept {
        auto const* const before = this->children.slot_data();
        this->children.push_back(std::move(child));
        scene_node& added = this->children.back();
        if (this->scene_owner != nullptr) {
            if (this->children.slot_data() != before) {
                refresh_node_pointers(*this->scene_owner, this->children, 0);
            }
            this->scene_owner->register_subtree(added, this->node_identity, this->children.size() - 1);
        }
        return added;
    }

    scene_node* scene_node::add_child(scene_node&& child) noexcept {
        if (child.scene_owner != nullptr || child.node_identity.valid() || this->contains_node(&child) ||
            child.contains_node(this)) {
            return nullptr;
        }
        return &this->attach_child(std::move(child));
    }

    bool scene_node::contains_node(scene_node const* const target) const noexcept {
        if (target == nullptr) {
            return false;
        }
        deren::utility::vessel::vector<scene_node const*> stack;
        stack.push_back(this);
        while (!stack.empty()) {
            scene_node const* const current = stack.back();
            stack.pop_back();
            if (current == target) {
                return true;
            }
            for (scene_node const& child : current->children) {
                stack.push_back(&child);
            }
        }
        return false;
    }

    primitive* scene_node::attach(std::unique_ptr<primitive> leaf) {
        if (leaf == nullptr) {
            return nullptr;
        }
        primitive* const result = leaf.get();
        this->primitive_leaf = std::move(leaf);
        return result;
    }

    // iterative DFS (explicit stack, mirrors import_scene's traversal style): visit the node,
    // then its children in order; first name match wins (pre-order).
    scene_node* scene_node::find_node(std::string_view const name) noexcept {
        if (name.empty()) {
            return nullptr; // empty names are the unnamed default; never match
        }
        deren::utility::vessel::vector<scene_node*> stack;
        stack.push_back(this);
        while (!stack.empty()) {
            scene_node* const current = stack.back();
            stack.pop_back();
            if (current->node_name == name) {
                return current;
            }
            // push children reversed so the first child is visited next (DFS pre-order)
            for (auto it = current->children.rbegin(); it != current->children.rend(); ++it) {
                stack.push_back(&*it);
            }
        }
        return nullptr;
    }

    scene_node const* scene_node::find_node(std::string_view const name) const noexcept {
        if (name.empty()) {
            return nullptr;
        }
        deren::utility::vessel::vector<scene_node const*> stack;
        stack.push_back(this);
        while (!stack.empty()) {
            scene_node const* const current = stack.back();
            stack.pop_back();
            if (current->node_name == name) {
                return current;
            }
            for (auto it = current->children.rbegin(); it != current->children.rend(); ++it) {
                stack.push_back(&*it);
            }
        }
        return nullptr;
    }

    void scene::register_subtree(scene_node& node, entity parent, std::size_t const index) {
        if (node.scene_owner == this) {
            // A reparent changes only the moved node's location. Children refer to it by stable ID.
            components().get<node_location>(node.node_identity) = {this, parent, &node, index};
            return;
        }
        if (node.node_identity.valid()) {
            (void)components().destroy(node.node_identity);
        }
        node.scene_owner = this;
        node.node_identity = components().create();
        components().try_emplace<node_location>(node.node_identity, node_location{this, parent, &node, index});
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            register_subtree(node.children[i], node.node_identity, i);
        }
    }

    scene_node& scene::add_root() {
        auto const* const before = this->roots.slot_data();
        this->roots.emplace_back();
        scene_node& root = this->roots.back();
        if (this->roots.slot_data() != before) {
            refresh_node_pointers(*this, this->roots, 0);
        }
        this->register_subtree(root, {}, this->roots.size() - 1);
        return root;
    }

    scene_node& scene::attach_root(scene_node&& root) noexcept {
        auto const* const before = this->roots.slot_data();
        this->roots.push_back(std::move(root));
        scene_node& added = this->roots.back();
        if (this->roots.slot_data() != before) {
            refresh_node_pointers(*this, this->roots, 0);
        }
        this->register_subtree(added, {}, this->roots.size() - 1);
        return added;
    }

    scene_node* scene::add_root(scene_node&& root) noexcept {
        if (root.scene_owner != nullptr || root.node_identity.valid()) {
            return nullptr;
        }
        return &this->attach_root(std::move(root));
    }

    scene_node* scene::find_node(std::string_view const name) noexcept {
        for (scene_node& root : this->roots) {
            if (scene_node* const found = root.find_node(name)) {
                return found;
            }
        }
        return nullptr;
    }

    scene_node const* scene::find_node(std::string_view const name) const noexcept {
        for (scene_node const& root : this->roots) {
            if (scene_node const* const found = root.find_node(name)) {
                return found;
            }
        }
        return nullptr;
    }

    scene_node* scene::find_node(entity const id) noexcept {
        auto* item = location(*this, id);
        if (item == nullptr || item->node == nullptr || item->node->node_id() != id) {
            return nullptr;
        }
        return item->node;
    }

    scene_node const* scene::find_node(entity const id) const noexcept {
        auto const* item = location(*this, id);
        if (item == nullptr || item->node == nullptr || item->node->node_id() != id) {
            return nullptr;
        }
        return item->node;
    }

    bool scene::find_world(entity const id, glm::mat4& output, glm::mat4* parent_world) const noexcept {
        auto const* pool = components().try_pool<node_location>();
        if (pool == nullptr || !id.valid()) {
            return false;
        }
        glm::mat4 world{1.0f};
        glm::mat4 parent{1.0f};
        bool first = true;
        for (auto current = id; current.valid();) {
            auto const* item = pool->try_get(current);
            if (item == nullptr || item->owner != this || item->node == nullptr || item->node->node_id() != current) {
                return false;
            }
            glm::mat4 const& local = item->node->local_matrix();
            world = local * world;
            if (first) {
                first = false;
            } else if (parent_world != nullptr) {
                parent = local * parent;
            }
            current = item->parent;
        }
        output = world;
        if (parent_world != nullptr) {
            *parent_world = parent;
        }
        return true;
    }

    bool scene::find_parent(entity const id, entity& parent) const noexcept {
        parent = {};
        auto const* item = location(*this, id);
        if (item == nullptr || item->node == nullptr || item->node->node_id() != id) {
            return false;
        }
        parent = item->parent;
        return true;
    }

    scene::~scene() {
        this->clear();
    }

    bool scene::destroy_node(entity const id) {
        auto const* where = location(*this, id);
        return where != nullptr && remove_from_parent(id, where->parent, where->node, where->index, nullptr);
    }

    bool scene::destroy_children(entity const parent) {
        auto* parent_node = find_node(parent);
        if (parent_node == nullptr) {
            return false;
        }
        for (scene_node& child : parent_node->children) {
            destroy_node_components(child);
        }
        parent_node->children.clear();
        return true;
    }

    bool scene::destroy_children(entity const parent, std::size_t const first, std::size_t const count) {
        auto* parent_node = find_node(parent);
        if (parent_node == nullptr) {
            return false;
        }
        auto const size = parent_node->children.size();
        if (first > size || count > size - first) {
            return false;
        }
        if (count != 0) {
            destroy_range(parent_node->children, first, count);
        }
        return true;
    }

    bool scene::destroy_roots(std::size_t const first, std::size_t const count) {
        auto const size = this->roots.size();
        if (first > size || count > size - first) {
            return false;
        }
        if (count != 0) {
            destroy_range(this->roots, first, count);
        }
        return true;
    }

    bool scene::reparent_node(entity const id, entity const new_parent, glm::mat4 const* const new_local) {
        auto* where = location(*this, id);
        if (where == nullptr) {
            return false;
        }
        if (where->parent == new_parent) {
            // Repeating the same parent must not reorder siblings.
            auto* node = find_node(id);
            if (node != nullptr && new_local != nullptr) {
                (void)node->set_local_matrix(*new_local);
            }
            return node != nullptr;
        }
        // Reject a missing parent and self/descendant moves before changing either the hierarchy or
        // the local matrix.
        if (new_parent.valid() && (find_node(new_parent) == nullptr || ancestor_of(*this, id, new_parent))) {
            return false;
        }
        // The replacement matrix may alias a sibling that is about to move.
        glm::mat4 replacement;
        if (new_local != nullptr) {
            replacement = *new_local;
        }
        scene_node moved;
        if (!remove_from_parent(id, where->parent, where->node, where->index, &moved)) {
            return false;
        }
        if (new_local != nullptr) {
            (void)moved.set_local_matrix(replacement);
        }
        if (new_parent.valid()) {
            // The destination may have shifted during detach. Its path is now up to date.
            find_node(new_parent)->attach_child(std::move(moved));
        } else {
            attach_root(std::move(moved));
        }
        return true;
    }

    void scene::clear() {
        for (scene_node& root : this->roots) {
            destroy_node_components(root);
        }
        this->roots.clear();
    }

    bool find_world(scene const& parent, std::uint64_t const import_instance, std::size_t const source_index,
                    glm::mat4& output) {
        auto const visit = [&](auto&& self, scene_node const& node, glm::mat4 const& parent_world) -> bool {
            glm::mat4 const world = parent_world * node.local_matrix();
            if (node.import_instance == import_instance && node.source_index == source_index) {
                output = world;
                return true;
            }
            for (scene_node const& child : node.children) {
                if (self(self, child, world)) {
                    return true;
                }
            }
            return false;
        };
        for (scene_node const& root : parent.roots) {
            if (visit(visit, root, glm::mat4(1.0f))) {
                return true;
            }
        }
        return false;
    }
} // namespace deren::engine::scene_tree
