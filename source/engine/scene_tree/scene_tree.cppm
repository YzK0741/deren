// ============================================================================
// module: deren.engine.scene_tree  (peer of deren.engine.runtime - the scene tree the
//         frame facade renders)
// module version: 3.1.0  (independent of the app version in CMakeLists project(VERSION))
//
// 3.1.0: add scene_node local matrix accessors and local revision tracking.
// 3.0.0: node identity/ownership are read-only accessors, node and sibling-list moves are
//        private, node lists expose controlled iterators, and adoption overloads accept only
//        detached nodes. Existing attached-node moves go through scene::reparent_node().
//
// Scene storage + the abstract leaf interface the GPU primitives implement
// (pure CPU - glm + vstd + the generation-checked ECS handles):
//   - scene / scene_node { name, local, children, primitive_leaf } with the
//     node tree API (add_root / add_child / attach / clone / find)
//   - every attached node owns one ecs::entity (node_id); the scene owns the
//     component registry, so gameplay state is keyed by the stable node handle
//   - the abstract leaf interface scene_tree::primitive (pure virtual
//     set_world); the CPU-side walkers update_world() / visit_primitives()
//     accumulate world transforms every frame
//   - the structural iterator concepts (scene_iterator + the import template
//     iterators) that drive runtime import
// The GPU drawables (deren::engine::primitive + draw strategies) and the
// material / camera / light UBO records live in the peer module vulkan.primitive.
//
// evolve: bump MAJOR on breaking interface changes, MINOR on additive features,
//         PATCH on internal fixes.
// ============================================================================
module;

#include <glm/glm.hpp>

export module deren.engine.scene_tree;
export import deren.utility;
export import deren.vstd;

/**
 * @file scene_tree.cppm
 * @defgroup engine_scene_tree Engine Scene Tree
 * @brief pure-CPU scene storage: a transform hierarchy of scene_node objects
 *        with primitive leaves, where the leaf is the abstract
 *        scene_tree::primitive interface (set_world).
 *
 * @details
 *   - storage: scene / scene_node { name, local, children, primitive_leaf; node_id() and
 *     owner_scene() are read-only accessors }; scene owns the ECS registry keyed by
 *     scene_node::node_id(), while structural
 *     state stays inline on the node
 *   - the CPU-side walkers update_world() / visit_primitives() accumulate
 *     world transforms every frame
 *   - the abstract leaf interface scene_tree::primitive (pure virtual
 *     set_world) - GPU drawables implement it (deren.engine.primitive)
 *   - the structural iterator concepts (scene_iterator / the import template
 *     iterators) the runtime import templates drive
 * @note the GPU drawables (deren::engine::primitive + normal/instanced/static draw
 *       strategies) and the material / camera / light UBO records live in the
 *       peer module deren.engine.primitive; this module is pure CPU and does not
 *       import it (leaves are reached through the abstract interface).
 */
namespace deren::engine::scene_tree {
    /**
     * @ingroup engine_scene_tree
     * @brief first motion slot of a leaf in the runtime's previous-transform buffer, or
     *        @c no_motion_slot when the leaf is not tracked frame to frame
     */
    export constexpr std::uint32_t no_motion_slot = 0xFFFFFFFFu;
    export constexpr std::size_t no_source_index = std::numeric_limits<std::size_t>::max();

    /**
     * @brief process-wide component registry keyed by scene_node::node_id
     *
     * The registry is shared by every scene so a node handle stays meaningful across the
     * scene tree without putting scene ownership into the handle. Scenes still own their
     * node trees and destroy only the entities in their own subtrees.
     */
    export [[nodiscard]] deren::utility::ecs::registry& components() noexcept;

    /**
     * @ingroup engine_scene_tree
     * @brief abstract primitive leaf of a scene node (the interface the GPU primitives
     *        below implement: normal_draw_primitive / instanced_draw_primitive)
     * @note pure interface: implementations carry their GPU geometry and record
     *       their draw commands; scene_tree only feeds them their accumulated
     *       world transform every frame
     */
    export class primitive {
    public:
        virtual ~primitive() = default;

        /**
         * @brief store the accumulated world transform of the node that contains the leaf
         * @param world parent_world * node.local_matrix() (computed by update_world)
         */
        virtual void set_world(glm::mat4 const& world) = 0;

        /**
         * @brief first slot this leaf uses in the runtime's previous-transform buffer (scene set
         *        binding 13), i.e. where its world matrix from one frame ago is stored
         * @return the slot, or @c no_motion_slot for a leaf whose object motion is not tracked
         *         frame to frame (an instanced draw fills its slots at setup instead, because its
         *         per-instance transforms change far less often than the frame rate)
         * @note this is on the INTERFACE rather than on deren::engine::primitive because the runtime reads
         *       it while walking the tree, and the walker only knows the interface: RTTI is off, so
         *       there is no downcast to reach a concrete leaf.
         */
        [[nodiscard]] virtual std::uint32_t motion_slot() const noexcept {
            return no_motion_slot;
        }
    };

    export struct scene;
    export struct scene_node;

    /**
     * @ingroup engine_scene_tree
     * @brief ordered list of scene nodes used for a scene's roots and each node's children
     *
     * Read access, iteration and mutable element access are public, but inserting, erasing,
     * clearing and reallocating are private to scene and scene_node. Structural edits must go
     * through scene::add_root / destroy_node / reparent_node / destroy_children or
     * scene_node::add_child so every node_location stays in sync with the storage.
     */
    export class scene_node_list {
    public:
        template <bool Const> class basic_iterator;
        template <bool Const> class basic_reverse_iterator;
        using iterator = basic_iterator<false>;
        using const_iterator = basic_iterator<true>;
        using reverse_iterator = basic_reverse_iterator<false>;
        using const_reverse_iterator = basic_reverse_iterator<true>;

        scene_node_list() noexcept;
        ~scene_node_list() noexcept;
        scene_node_list(scene_node_list const&) = delete;
        scene_node_list& operator=(scene_node_list const&) = delete;

        [[nodiscard]] std::size_t size() const noexcept;
        [[nodiscard]] bool empty() const noexcept;
        [[nodiscard]] scene_node& operator[](std::size_t index) noexcept;
        [[nodiscard]] scene_node const& operator[](std::size_t index) const noexcept;
        [[nodiscard]] scene_node& front() noexcept;
        [[nodiscard]] scene_node const& front() const noexcept;
        [[nodiscard]] scene_node& back() noexcept;
        [[nodiscard]] scene_node const& back() const noexcept;
        [[nodiscard]] iterator begin() noexcept;
        [[nodiscard]] iterator end() noexcept;
        [[nodiscard]] const_iterator begin() const noexcept;
        [[nodiscard]] const_iterator end() const noexcept;
        [[nodiscard]] const_iterator cbegin() const noexcept;
        [[nodiscard]] const_iterator cend() const noexcept;
        [[nodiscard]] reverse_iterator rbegin() noexcept;
        [[nodiscard]] reverse_iterator rend() noexcept;
        [[nodiscard]] const_reverse_iterator rbegin() const noexcept;
        [[nodiscard]] const_reverse_iterator rend() const noexcept;
        [[nodiscard]] const_reverse_iterator crbegin() const noexcept;
        [[nodiscard]] const_reverse_iterator crend() const noexcept;

    private:
        friend struct scene;
        friend struct scene_node;

        struct slot;
        scene_node& emplace_back();
        void push_back(scene_node&& node);
        void erase(std::size_t index);
        void erase(std::size_t first, std::size_t count);
        void clear() noexcept;
        void reserve(std::size_t capacity);
        [[nodiscard]] slot const* slot_data() const noexcept;
        [[nodiscard]] slot* slot_data() noexcept;

        scene_node_list(scene_node_list&&) noexcept;
        scene_node_list& operator=(scene_node_list&&) noexcept;

        deren::utility::vessel::vector<slot> nodes = {};
    };

    /**
     * @ingroup engine_scene_tree
     * @brief one node of the scene tree: a local transform, child nodes and an
     *        optional primitive leaf. Value semantics: children are stored inline
     *        (copying a node copies its subtree).
     */
    export struct scene_node {
        // NOT `name`: find_node takes a parameter of that name, and a parameter would hide the
        // member - MSVC /W4 reports C4458, which /WX turns into an error (clang's -Wshadow is off).
        deren::utility::vessel::string node_name = {}; // debugging / future animation lookup

    private:
        glm::mat4 local_ = glm::mat4(1.0f); // local transform (T*R*S or full matrix)

    public:
        // identity of the source node this runtime node was rebuilt from: import_scene records
        // the structural iterator's get_source_index() here (the glTF loader stores the asset
        // node index), so callers can map e.g. animation channel targets onto the live tree
        std::size_t source_index = no_source_index;
        // Zero is reserved for manually assembled scenes; each import has a distinct identity.
        std::uint64_t import_instance = 0;

    private:
        // Stable gameplay handle for this node. It is assigned when the node is attached to a
        // scene and is the key of the process-wide component registry. The node keeps its
        // structural data (transform, children, leaf) inline; components hold only extension state.
        deren::utility::ecs::entity node_identity = deren::utility::ecs::null_entity;
        // Back-pointer used to register a child that is added after this node is already attached.
        // Null for a detached subtree; scene::add_root()/add_child() adopt the whole subtree.
        scene* scene_owner = nullptr;
        // Monotonic local-transform revision. set_local_matrix() is the only public update path.
        std::uint64_t revision = 0;

    public:
        // runtime draw filter: a hidden node's primitive leaf and its whole subtree are skipped by
        // visit_primitives(), so it disappears from both the visible pass and shadow-caster collection.
        bool visible = true;
        // Opaque gameplay word: the renderer never interprets it, it only keeps it on the node so a
        // managed module can tag subtrees (e.g. "is a trigger volume") without a side table that
        // would have to be kept in sync with node creation and destruction.
        std::uint32_t flags = 0;
        // For attached nodes, mutate the hierarchy through add_child, destroy_node or reparent_node;
        // scene_node_list has no public insert/erase operations.
        scene_node_list children = {};
        std::unique_ptr<primitive> primitive_leaf = {}; // null for transform-only nodes

        [[nodiscard]] deren::utility::ecs::entity node_id() const noexcept {
            return node_identity;
        }
        [[nodiscard]] scene* owner_scene() const noexcept {
            return scene_owner;
        }
        [[nodiscard]] bool is_attached() const noexcept {
            return scene_owner != nullptr;
        }
        /**
         * @ingroup engine_scene_tree
         * @brief read-only reference to this node's local matrix
         * @note The reference is valid for this node's lifetime; do not retain it across destruction,
         *       structural moves or sibling reallocation. Reading does not change local_revision().
         */
        [[nodiscard, gnu::always_inline]] inline glm::mat4 const& local_matrix() const noexcept {
            return this->local_;
        }
        /**
         * @ingroup engine_scene_tree
         * @brief number of actual local-matrix changes on this node
         * @note This is a local-matrix version only, not a hierarchy, Placement, world-matrix or render
         *       version. Parent changes do not bump a child's revision, and revision itself does not make
         *       the node thread-safe. Consumers should compare for equality, not ordering.
         */
        [[nodiscard, gnu::always_inline]] inline std::uint64_t local_revision() const noexcept {
            return this->revision;
        }
        /**
         * @ingroup engine_scene_tree
         * @brief replace the local matrix only when it differs from the current matrix
         * @return true when the matrix changed and local_revision() increased
         * @note equality is exact component-wise matrix equality, with no tolerance
         * @note This is the only normal local-matrix write path. Clone initializes a new node at revision
         *       zero and internal ownership moves retain the revision; structural changes that preserve
         *       the matrix do not increment it. Matrix validity is the responsibility of higher-level APIs.
         */
        [[gnu::always_inline]] inline bool set_local_matrix(glm::mat4 const& value) noexcept {
            if (this->local_ == value) {
                return false;
            }
            this->local_ = value;
            ++this->revision;
            return true;
        }

        scene_node() = default;
        // unique_ptr makes the node non-copyable; define an explicit clone for subtree copies
    private:
        friend struct scene;
        friend class scene_node_list;
        friend struct scene_node_list::slot;
        scene_node(scene_node&&) noexcept = default;
        scene_node& operator=(scene_node&&) noexcept = default;
        scene_node& attach_child(scene_node&& child) noexcept;
        [[nodiscard]] bool contains_node(scene_node const* target) const noexcept;

    public:
        scene_node(scene_node const&) = delete ("scene_node is non-copyable: pass it by reference or construct a new instance");
        scene_node& operator=(scene_node const&) = delete ("scene_node is non-copyable: modify the existing instance instead");

        /** @brief deep-copy this subtree (children and all) */
        [[nodiscard]] scene_node clone() const;

        /**
         * @ingroup engine_scene_tree
         * @brief append a new child node (empty: name "", identity local) and return it, so the
         *        caller fills it in place: add_child().node_name = ...; add_child().set_local_matrix(...);
         * @return the appended child (reference valid until the next structural mutation of
         *         this node's children vector - pushing more children may reallocate)
         */
        scene_node& add_child();

        /**
         * @ingroup engine_scene_tree
         * @brief move a detached @p child (and its whole subtree) into this node's children
         * @return the appended child, or nullptr when @p child is already attached to a scene
         */
        [[nodiscard]] scene_node* add_child(scene_node&& child) noexcept;

        /**
         * @ingroup engine_scene_tree
         * @brief attach an already-built primitive as this node's primitive leaf (replaces any
         *        existing leaf). Building happens through runtime::create_primitive(), which
         *        returns the primitive WITHOUT attaching it; this call places it under this
         *        node, so programmatic scenes can group primitives under transform nodes
         *        instead of only appending root leaves.
         * @param leaf the primitive to attach (this node now references it)
         * @return the attached primitive (stable: it lives on the heap, unlike this node)
         * @note the node becomes a leaf node; any children it already had stay siblings below it
         * @note structural change: call runtime::scene_changed() afterwards so the culling BVH
         *       rebuilds (attach does not know about the runtime)
         */
        primitive* attach(std::unique_ptr<primitive> leaf);

        /**
         * @ingroup engine_scene_tree
         * @brief depth-first search this subtree for the first node with the given name
         *        (pre-order, matching scene_iterator's order); returns nullptr when absent.
         *        Empty names never match (they are the unnamed-node default).
         */
        [[nodiscard]] scene_node* find_node(std::string_view name) noexcept;
        [[nodiscard]] scene_node const* find_node(std::string_view name) const noexcept;
    };

    struct scene_node_list::slot {
        scene_node node;

        slot() noexcept = default;
        explicit slot(scene_node&& value) noexcept
            : node(std::move(value)) {
        }
        slot(slot&&) noexcept = default;
        slot& operator=(slot&&) noexcept = default;
        slot(slot const&) = delete;
        slot& operator=(slot const&) = delete;
    };

    template <bool Const> class scene_node_list::basic_iterator {
        friend class scene_node_list;
        template <bool> friend class basic_iterator;
        using slot_pointer = std::conditional_t<Const, slot const*, slot*>;
        slot_pointer current = nullptr;

        explicit basic_iterator(slot_pointer const value) noexcept
            : current(value) {
        }

    public:
        using value_type = scene_node;
        using difference_type = std::ptrdiff_t;
        using pointer = std::conditional_t<Const, scene_node const*, scene_node*>;
        using reference = std::conditional_t<Const, scene_node const&, scene_node&>;
        using iterator_category = std::random_access_iterator_tag;

        basic_iterator() noexcept = default;

        template <bool Other>
            requires(Const && !Other)
        basic_iterator(basic_iterator<Other> const& other) noexcept
            : current(other.current) {
        }

        [[nodiscard]] reference operator*() const noexcept {
            return current->node;
        }
        [[nodiscard]] pointer operator->() const noexcept {
            return &current->node;
        }
        [[nodiscard]] reference operator[](difference_type const offset) const noexcept {
            return (current + offset)->node;
        }

        basic_iterator& operator++() noexcept {
            ++current;
            return *this;
        }
        basic_iterator operator++(int) noexcept {
            auto copy = *this;
            ++*this;
            return copy;
        }
        basic_iterator& operator--() noexcept {
            --current;
            return *this;
        }
        basic_iterator operator--(int) noexcept {
            auto copy = *this;
            --*this;
            return copy;
        }
        basic_iterator& operator+=(difference_type const offset) noexcept {
            current += offset;
            return *this;
        }
        basic_iterator& operator-=(difference_type const offset) noexcept {
            current -= offset;
            return *this;
        }

        friend basic_iterator operator+(basic_iterator value, difference_type const offset) noexcept {
            return value += offset;
        }
        friend basic_iterator operator+(difference_type const offset, basic_iterator value) noexcept {
            return value += offset;
        }
        friend basic_iterator operator-(basic_iterator value, difference_type const offset) noexcept {
            return value -= offset;
        }
        friend difference_type operator-(basic_iterator const& left, basic_iterator const& right) noexcept {
            return left.current - right.current;
        }
        friend bool operator==(basic_iterator const& left, basic_iterator const& right) noexcept {
            return left.current == right.current;
        }
        friend bool operator!=(basic_iterator const& left, basic_iterator const& right) noexcept {
            return !(left == right);
        }
        friend bool operator<(basic_iterator const& left, basic_iterator const& right) noexcept {
            return left.current < right.current;
        }
        friend bool operator<=(basic_iterator const& left, basic_iterator const& right) noexcept {
            return !(right < left);
        }
        friend bool operator>(basic_iterator const& left, basic_iterator const& right) noexcept {
            return right < left;
        }
        friend bool operator>=(basic_iterator const& left, basic_iterator const& right) noexcept {
            return !(left < right);
        }
    };

    template <bool Const> class scene_node_list::basic_reverse_iterator {
        template <bool> friend class basic_reverse_iterator;
        using iterator_type = basic_iterator<Const>;
        iterator_type current{};

    public:
        using value_type = scene_node;
        using difference_type = std::ptrdiff_t;
        using pointer = std::conditional_t<Const, scene_node const*, scene_node*>;
        using reference = std::conditional_t<Const, scene_node const&, scene_node&>;
        using iterator_category = std::random_access_iterator_tag;

        basic_reverse_iterator() noexcept = default;
        explicit basic_reverse_iterator(iterator_type const value) noexcept
            : current(value) {
        }
        template <bool Other>
            requires(Const && !Other)
        basic_reverse_iterator(basic_reverse_iterator<Other> const& other) noexcept
            : current(other.current) {
        }

        [[nodiscard]] iterator_type base() const noexcept {
            return current;
        }
        [[nodiscard]] reference operator*() const noexcept {
            auto copy = current;
            --copy;
            return *copy;
        }
        [[nodiscard]] pointer operator->() const noexcept {
            auto copy = current;
            --copy;
            return &*copy;
        }
        [[nodiscard]] reference operator[](difference_type const offset) const noexcept {
            return *(*this + offset);
        }

        basic_reverse_iterator& operator++() noexcept {
            --current;
            return *this;
        }
        basic_reverse_iterator operator++(int) noexcept {
            auto copy = *this;
            ++*this;
            return copy;
        }
        basic_reverse_iterator& operator--() noexcept {
            ++current;
            return *this;
        }
        basic_reverse_iterator operator--(int) noexcept {
            auto copy = *this;
            --*this;
            return copy;
        }
        basic_reverse_iterator& operator+=(difference_type const offset) noexcept {
            current -= offset;
            return *this;
        }
        basic_reverse_iterator& operator-=(difference_type const offset) noexcept {
            current += offset;
            return *this;
        }

        friend basic_reverse_iterator operator+(basic_reverse_iterator value, difference_type const offset) noexcept {
            return value += offset;
        }
        friend basic_reverse_iterator operator+(difference_type const offset, basic_reverse_iterator value) noexcept {
            return value += offset;
        }
        friend basic_reverse_iterator operator-(basic_reverse_iterator value, difference_type const offset) noexcept {
            return value -= offset;
        }
        friend difference_type operator-(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return right.current - left.current;
        }
        friend bool operator==(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return left.current == right.current;
        }
        friend bool operator!=(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return !(left == right);
        }
        friend bool operator<(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return right.current < left.current;
        }
        friend bool operator<=(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return !(right < left);
        }
        friend bool operator>(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return right < left;
        }
        friend bool operator>=(basic_reverse_iterator const& left, basic_reverse_iterator const& right) noexcept {
            return !(left < right);
        }
    };

    /**
     * @ingroup engine_scene_tree
     * @brief a named scene: a list of root nodes (mirrors deren::gltf::scene's shape)
     */
    export struct scene {
        // NOT `name`: find_node takes a parameter of that name, and a parameter would hide the
        // member - MSVC /W4 reports C4458, which /WX turns into an error (clang's -Wshadow is off).
        deren::utility::vessel::string scene_name = {};
        // Structural edits must go through scene methods to keep ECS locations in sync;
        // scene_node_list has no public insert/erase operations.
        scene_node_list roots = {};
        std::uint64_t next_import_instance = 1;

        scene() = default;
        ~scene();
        scene(scene const&) = delete;
        scene& operator=(scene const&) = delete;
        // A moved scene would leave every scene_node::owner_scene pointing at the old address.
        scene(scene&&) = delete;
        scene& operator=(scene&&) = delete;

        /**
         * @ingroup engine_scene_tree
         * @brief append a new root node (empty: name "", identity local) and return it
         * @return the appended root (reference valid until the next structural mutation of
         *         roots - pushing more roots may reallocate)
         */
        scene_node& add_root();

        /**
         * @ingroup engine_scene_tree
         * @brief move a detached @p root (and its whole subtree) in as a new root
         * @return the appended root, or nullptr when @p root is already attached to a scene
         */
        [[nodiscard]] scene_node* add_root(scene_node&& root) noexcept;

        /**
         * @ingroup engine_scene_tree
         * @brief depth-first search every root for the first node named @p name (pre-order);
         *        returns nullptr when absent. Empty names never match.
         */
        [[nodiscard]] scene_node* find_node(std::string_view name) noexcept;
        [[nodiscard]] scene_node const* find_node(std::string_view name) const noexcept;

        /**
         * @brief resolve a stable node_id along its parent chain in O(depth)
         * @return nullptr when the handle is null, stale, or belongs to another scene
         */
        [[nodiscard]] scene_node* find_node(deren::utility::ecs::entity id) noexcept;
        [[nodiscard]] scene_node const* find_node(deren::utility::ecs::entity id) const noexcept;

        /** @brief Compose local matrices from the root to id. Leaves output unchanged on failure. */
        [[nodiscard]] bool find_world(deren::utility::ecs::entity id, glm::mat4& output,
                                      glm::mat4* parent_world = nullptr) const noexcept;

        /** @brief Resolve the immediate parent entity. A root succeeds with an invalid parent entity. */
        [[nodiscard]] bool find_parent(deren::utility::ecs::entity id, deren::utility::ecs::entity& parent) const noexcept;

        /**
         * @brief remove the node with @p id and its whole subtree, destroying every node entity
         *        (and therefore every component) in that subtree
         * @return false when @p id is null, stale, or not in this scene
         * @note erasing a node invalidates references/iterators into the affected parent's
         *       children vector, exactly like add_child()
         */
        bool destroy_node(deren::utility::ecs::entity id);

        /**
         * @brief destroy every child of @p parent and its subtree; @p parent itself stays in the tree
         * @return false when @p parent is null, stale, or not in this scene
         * @note removing all children needs no sibling reindexing; the parent's children vector is
         *       cleared after every subtree's components are destroyed
         */
        bool destroy_children(deren::utility::ecs::entity parent);

        /**
         * @brief destroy the children of @p parent in the index range [first, first + count)
         * @return false when @p parent is invalid or the range is out of bounds
         * @note survivors keep their order; erasing the range invalidates references and iterators
         *       into the affected parent's children vector, exactly like destroy_node()
         */
        bool destroy_children(deren::utility::ecs::entity parent, std::size_t first, std::size_t count);

        /**
         * @brief destroy the roots in the index range [first, first + count); the rest keep their order
         * @return false when the range is out of bounds
         */
        bool destroy_roots(std::size_t first, std::size_t count);

        /**
         * @ingroup engine_scene_tree
         * @brief move @p id (and its whole subtree) under @p new_parent, or among the roots when
         *        @p new_parent is null
         * @param new_local optional local transform written to the node *before* the move (so the
         *        caller can preserve the world pose it computed through the old chain); nullptr
         *        keeps the current local transform
         * @return false when @p id is null/stale, when @p new_parent is null-but-invalid, or when
         *         @p new_parent is @p id itself or lives inside its subtree (that move would carry
         *         the new parent away with the node)
         * @note the node keeps its node_id and every component; world transforms are recomputed
         *       from the tree by update_world(), so nothing has to be rebaked
         */
        bool reparent_node(deren::utility::ecs::entity id, deren::utility::ecs::entity new_parent,
                           glm::mat4 const* new_local = nullptr);

        /** @brief destroy every node entity and remove all roots; keeps the scene usable */
        void clear();

    private:
        friend struct scene_node;

        /** @brief assign owner_scene, node_id and location recursively to a node moved into this scene */
        void register_subtree(scene_node& node, deren::utility::ecs::entity parent, std::size_t index);
        static void destroy_node_components(scene_node& node) noexcept;
        scene_node& attach_root(scene_node&& root) noexcept;
        bool remove_from_parent(deren::utility::ecs::entity id, deren::utility::ecs::entity parent, scene_node* where_node,
                                std::size_t where_index, scene_node* moved);
        void destroy_range(scene_node_list& siblings, std::size_t first, std::size_t count);
    };

    /**
     * @ingroup engine_scene_tree
     * @brief depth-first walk that accumulates world transforms and pushes them
     *        into every primitive leaf: world(child) = world(parent) * child.local_matrix()
     * @param node subtree root to walk (call once per scene root with mat4(1))
     * @param parent_world accumulated world of this node's parent
     */
    export void update_world(scene_node& node, glm::mat4 const& parent_world);

    /** @brief find an imported node's accumulated world transform; leave output unchanged when absent. */
    export [[nodiscard]] bool find_world(scene const& parent, std::uint64_t import_instance, std::size_t source_index,
                                         glm::mat4& output);

    /**
     * @ingroup engine_scene_tree
     * @brief walk the subtree and call @p visit on every primitive leaf
     * @tparam F invocable(scene_node const&, glm::mat4 const& world)
     */
    export template <class F> void visit_primitives(scene_node const& node, glm::mat4 const& parent_world, F&& visit) {
        if (!node.visible) {
            return; // hidden nodes hide their whole subtree, including shadow-caster collection
        }
        glm::mat4 const world = parent_world * node.local_matrix();
        if (node.primitive_leaf) {
            visit(node, world);
        }
        for (scene_node const& child : node.children) {
            visit_primitives(child, world, visit);
        }
    }

    /**
     * @ingroup engine_scene_tree
     * @brief single-pass forward iterator over a scene's node tree: DFS pre-order across every
     *        root, INCLUDING transform-only (mesh-less) nodes, yielding each scene_node.
     *
     * Lets callers walk the live runtime tree with a range-for instead of hand-written
     * recursive lambdas:
     * @code {.cpp}
     * for (scene_node& node : scene) {          // scene.begin()/scene.end()
     *     // node.node_name / node.local_matrix() / node.source_index / node.primitive_leaf
     * }
     * @endcode
     *
     * @note structural-frozen tree only: the iterator keeps a stack of node addresses, so the
     *       tree must not be restructured (no make/import/clear, no push_back into a
     *       node's children) while an iterator is valid. Calling node.set_local_matrix(...) or editing the
     *       leaf contents in place is fine - that is what the demo's per-frame animation writes do.
     * @note not a std iterator category (no reference typedefs): deliberately minimal - only
     *       ++ / != / * / -> , enough for range-for and manual loops
     */
    export class scene_iterator {
    public:
        scene_iterator() = default; // end()
        explicit scene_iterator(scene& parent);

        [[nodiscard]] scene_node& operator*() const noexcept;
        [[nodiscard]] scene_node* operator->() const noexcept;
        scene_iterator& operator++();

        /** @brief depth of the current node (0 = a scene root); lets callers tell roots apart */
        [[nodiscard]] std::size_t depth() const noexcept {
            return this->stack.empty() ? 0 : this->stack.back().second;
        }

        friend bool operator==(scene_iterator const& a, scene_iterator const& b) noexcept {
            if (a.exhausted || b.exhausted) {
                return a.exhausted == b.exhausted;
            }
            return a.stack == b.stack;
        }
        friend bool operator!=(scene_iterator const& a, scene_iterator const& b) noexcept {
            return !(a == b);
        }

    private:
        void descend(); // move to the next node in DFS pre-order, or set exhausted

        deren::utility::vessel::vector<std::pair<scene_node*, std::size_t>> stack = {}; // {node, depth}; back() = current
        bool exhausted = true;                                                          // default = end(); begin() clears it
    };

    /** @brief begin()/end() of a scene's node tree (DFS pre-order, every root) */
    export inline scene_iterator begin(scene& parent) noexcept {
        return scene_iterator{parent};
    }
    /** @brief end() sentinel of a scene's node-tree range */
    export inline scene_iterator end(scene&) noexcept {
        return scene_iterator{};
    }
} // namespace deren::engine::scene_tree
