using System;
using System.Numerics;
using deren.scripting;

namespace deren {
    /// <summary>
    /// A scene tree owned by managed code. Build the tree, activate it once to make it the
    /// rendered scene, then bind assets and create scripts.
    ///
    /// Every bool method has an <c>out script_status</c> overload: a dead tree or a bad argument
    /// reports <see cref="script_status.invalid_argument"/>, a stale or foreign node reports
    /// <see cref="script_status.invalid_node"/>, and a refused host call reports what it answered.
    /// </summary>
    public sealed class scene_tree : IDisposable {
        private ulong handle;
        private bool active;
        internal readonly tree_node_context context;

        private scene_tree(ulong handle) {
            this.handle = handle;
            context = new tree_node_context(this);
        }

        /// <summary>
        /// True while this object still holds a native tree.
        /// </summary>
        public bool is_valid => handle != 0;

        internal ulong native_handle => handle;

        /// <summary>
        /// True after this tree has been activated as the rendered scene.
        /// </summary>
        public bool is_active => handle != 0 && active;

        /// <summary>
        /// Creates an empty tree. Returns false when the native scene module is unavailable.
        /// </summary>
        public static bool try_create(out scene_tree? tree) {
            return try_create(out tree, out _);
        }

        public static unsafe bool try_create(out scene_tree? tree, out script_status status) {
            tree = null;
            ulong handle = 0;
            status = scene_api.create_tree(&handle);
            if (status != script_status.success) {
                return false;
            }
            if (handle == 0) {
                status = script_status.script_failure;
                return false;
            }
            tree = new scene_tree(handle);
            return true;
        }

        /// <summary>
        /// Makes this tree the scene rendered by the host. Activation is only valid while the
        /// project scene is starting and succeeds at most once per tree.
        /// </summary>
        public bool try_activate() {
            return try_activate(out _);
        }

        public bool try_activate(out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (active) {
                status = script_status.scene_exists;
                return false;
            }
            status = scene_api.activate(handle);
            if (status != script_status.success) {
                return false;
            }
            active = true;
            return true;
        }

        internal bool detach() {
            if (handle == 0 || !active) {
                return false;
            }
            if (scene_api.deactivate(handle) != script_status.success) {
                return false;
            }
            active = false;
            return true;
        }

        /// <summary>
        /// Destroys an inactive managed tree. An active tree belongs to the running scene and is
        /// released by the host after scripts stop.
        /// </summary>
        public bool destroy() {
            return destroy(out _);
        }

        public bool destroy(out script_status status) {
            if (handle == 0 || active) {
                status = script_status.invalid_argument;
                return false;
            }

            status = scene_api.destroy_tree(handle);
            // THE HANDLE IS THE ONLY WAY BACK: the ABI leaves the tree alive when the call fails, so
            // zeroing it here would leak a tree the host still owns and nothing could release. The one
            // failure that means the host no longer has it is scene_not_found, so the handle is dead
            // there too and only then is clearing it right.
            if (status == script_status.success || status == script_status.scene_not_found) {
                handle = 0;
            }
            return status == script_status.success;
        }

        /// <summary>
        /// Appends a node under <paramref name="parent"/>. Pass a default node_id to create a root.
        /// The returned handle is a process-wide scene node id and remains valid until the node or
        /// one of its ancestors is destroyed.
        /// </summary>
        public bool try_create_node(node_id parent, string? name, in transform_value local, out node_id node) {
            return try_create_node(parent, name, local, out node, out _);
        }

        public unsafe bool try_create_node(node_id parent, string? name, in transform_value local, out node_id node,
                                           out script_status status) {
            node = default;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            using var text = native_string.create(name);
            var copy = local;
            node_handle created;
            status = scene_api.create_tree_node(handle, parent.handle, text.view, &copy, &created);
            if (status != script_status.success) {
                return false;
            }
            if (created.value == 0) {
                status = script_status.script_failure;
                return false;
            }
            node = new node_id(created, context);
            return true;
        }

        /// <summary>
        /// Destroys a node and its whole subtree. Returns false for a stale or foreign handle.
        /// </summary>
        public bool destroy_node(node_id node) {
            return destroy_node(node, out _);
        }

        public bool destroy_node(node_id node, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            status = scene_api.destroy_tree_node(handle, node.handle);
            return status == script_status.success;
        }

        /// <summary>
        /// Destroys every child of <paramref name="parent"/> and each child's subtree; the parent
        /// itself stays in the tree. Returns false for a stale or foreign parent.
        /// </summary>
        public bool destroy_children(node_id parent) {
            return destroy_children(parent, out _);
        }

        public bool destroy_children(node_id parent, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!parent.is_valid) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.destroy_tree_children(handle, parent.handle);
            return status == script_status.success;
        }

        /// <summary>
        /// Destroys the children of <paramref name="parent"/> in the index range
        /// [<paramref name="first"/>, <paramref name="first"/> + <paramref name="count"/>); the
        /// surviving children keep their order. Returns false when the parent is stale or the range
        /// is out of bounds.
        /// </summary>
        public bool destroy_children(node_id parent, uint first, uint count) {
            return destroy_children(parent, first, count, out _);
        }

        public bool destroy_children(node_id parent, uint first, uint count, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!parent.is_valid) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.destroy_tree_children_range(handle, parent.handle, first, count);
            return status == script_status.success;
        }

        /// <summary>
        /// Destroys the roots in the index range [<paramref name="first"/>, <paramref name="first"/>
        /// + <paramref name="count"/>); the surviving roots keep their order. Returns false when the
        /// range is out of bounds.
        /// </summary>
        public bool destroy_roots(uint first, uint count) {
            return destroy_roots(first, count, out _);
        }

        public bool destroy_roots(uint first, uint count, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.destroy_tree_roots(handle, first, count);
            return status == script_status.success;
        }

        /// <summary>
        /// Instantiates a loaded asset as a subtree under <paramref name="parent"/> and returns
        /// its instance root. Pass a default node_id to attach it as a root. The offset is the
        /// instance root's local transform. The copied node hierarchy stays valid after the asset
        /// handle is released.
        /// </summary>
        public bool try_bind_asset(node_id parent, asset_handle asset, in transform_value offset, out node_id root) {
            return try_bind_asset(parent, asset, offset, out root, out _);
        }

        public unsafe bool try_bind_asset(node_id parent, asset_handle asset, in transform_value offset, out node_id root,
                                          out script_status status) {
            root = default;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!asset.is_valid) {
                status = script_status.asset_invalid;
                return false;
            }
            var copy = offset;
            node_handle created;
            status = scene_api.bind_tree_asset(handle, parent.handle, asset.value, &copy, &created);
            if (status != script_status.success) {
                return false;
            }
            if (created.value == 0) {
                status = script_status.script_failure;
                return false;
            }
            root = new node_id(created, context);
            return true;
        }

        /// <summary>
        /// Switches every imported primitive under a <see cref="try_bind_asset"/> root to one of the
        /// pipelines that asset declares. Returns false for an unknown name, a node that is not a
        /// bind root, or a tree that is not the active scene. Hidden subtrees switch too, so they
        /// render with the new pipeline once shown again.
        /// </summary>
        public bool try_set_pipeline(node_id node, string pipeline) {
            return try_set_pipeline(node, pipeline, out _);
        }

        public bool try_set_pipeline(node_id node, string pipeline, out script_status status) {
            if (handle == 0 || string.IsNullOrEmpty(pipeline)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            using var text = native_string.create(pipeline);
            status = scene_api.assign_pipeline(handle, node.handle, text.view);
            return status == script_status.success;
        }

        /// <summary>Gets the world bounds of the visible asset subtree, or its pivot when empty.</summary>
        public bool try_get_bounds(node_id node, out vector_3 center, out float radius) {
            return try_get_bounds(node, out center, out radius, out _);
        }

        public bool try_get_bounds(node_id node, out vector_3 center, out float radius, out script_status status) {
            center = default;
            radius = 0;
            if (!is_valid) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            status = query_bounds(handle, node.handle, out center, out radius);
            return status == script_status.success;
        }

        internal static unsafe script_status query_bounds(ulong tree, node_handle node, out vector_3 center,
                                                         out float radius) {
            center = default;
            radius = 0;
            if (!host_call_guard.host_calls_allowed) {
                host_call_guard.note_refusal();
                return script_status.module_unavailable;
            }
            var status = resolve_node_bounds_api((uint)sizeof(nint), out var table);
            if (status != script_status.success || table == null) {
                return status != script_status.success ? status : script_status.module_unavailable;
            }
            var query = table->query;
            vector_3 target = default;
            float range = 0;
            if (query == null) {
                return script_status.module_unavailable;
            }
            status = query(tree, node, &target, &range);
            if (status != script_status.success) {
                return status;
            }
            center = target;
            radius = range;
            return script_status.success;
        }

        /// <summary>Tests a world-space ray against visible asset bounds. A miss returns a default node.</summary>
        public unsafe bool try_pick_node(vector_3 origin, vector_3 direction, out node_id node) {
            node = default;
            if (!is_valid || !host_call_guard.host_calls_allowed) {
                return false;
            }
            var status = resolve_node_bounds_api(2u * (uint)sizeof(nint), out var table);
            node_handle hit = default;
            if (status != script_status.success || table == null || table->pick == null ||
                table->pick(handle, &origin, &direction, &hit) != script_status.success) {
                return false;
            }
            node = new node_id(hit, context);
            return true;
        }

        // Optional third entry. Older hosts still support the shorter bounds and picking prefixes.
        internal unsafe script_status query_node_space(node_id node, out Matrix4x4 world, out Matrix4x4 parent) {
            world = parent = default;
            if (!is_valid) { return script_status.invalid_argument; }
            if (!node.is_valid) { return script_status.invalid_node; }
            if (!host_call_guard.host_calls_allowed) { return script_status.script_failure; }
            var status = resolve_node_bounds_api((uint)sizeof(node_bounds_api), out var table);
            if (status != script_status.success) { return status; }
            if (table == null || table->space == null) { return script_status.module_unavailable; }
            Matrix4x4 w, p;
            var space_status = table->space(handle, node.handle, (float*)&w, (float*)&p);
            if (space_status == script_status.success) {
                world = w;
                parent = p;
            }
            return space_status;
        }

        private static unsafe script_status resolve_node_bounds_api(uint required_size, out node_bounds_api* table) {
            table = null;
            var api = managed_bootstrap.core;
            var status = native_module_resolver.resolve(&api, native_module.node_bounds, (uint)sizeof(nint),
                                                        out var raw, out var size);
            if (status != script_status.success) {
                return status;
            }
            // A host table is an array of pointers. An entry count is the only valid shape; a partial
            // entry is a broken table, not an older prefix.
            if ((size % (uint)sizeof(nint)) != 0) {
                return script_status.module_invalid;
            }
            // A valid prefix may simply predate the entry this call needs. That is the one size case
            // the query wrappers still answer with module_unavailable so callers keep their fallback.
            if (size < required_size) {
                return script_status.module_unavailable;
            }
            table = (node_bounds_api*)raw;
            return script_status.success;
        }

#pragma warning disable CS0649 // The native host populates the table.
        private unsafe struct node_bounds_api {
            public delegate* unmanaged<ulong, node_handle, vector_3*, float*, script_status> query;
            public delegate* unmanaged<ulong, vector_3*, vector_3*, node_handle*, script_status> pick;
            public delegate* unmanaged<ulong, node_handle, float*, float*, script_status> space;
        }
#pragma warning restore CS0649

        /// <summary>
        /// Reads a node's local transform from this tree. Returns false for a stale or foreign node.
        /// </summary>
        public bool try_get_transform(node_id node, out transform_value value) {
            return try_get_transform(node, out value, out _);
        }

        public unsafe bool try_get_transform(node_id node, out transform_value value, out script_status status) {
            value = default;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            transform_value result;
            status = scene_api.query_tree_transform(handle, node.handle, &result);
            if (status != script_status.success) {
                return false;
            }
            value = result;
            return true;
        }

        /// <summary>
        /// Writes a node's local transform in this tree. Returns false for a stale node or an
        /// invalid pose.
        /// </summary>
        public bool try_set_transform(node_id node, in transform_value value) {
            return try_set_transform(node, value, out _);
        }

        public unsafe bool try_set_transform(node_id node, in transform_value value, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            var copy = value;
            status = scene_api.assign_tree_transform(handle, node.handle, &copy);
            return status == script_status.success;
        }

        /// <summary>
        /// Shows or hides a node and its whole subtree. Returns false for a stale or foreign node.
        /// </summary>
        public bool try_set_visible(node_id node, bool visible) {
            return try_set_visible(node, visible, out _);
        }

        public bool try_set_visible(node_id node, bool visible, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            status = scene_api.assign_tree_visible(handle, node.handle, visible);
            return status == script_status.success;
        }

        /// <summary>
        /// Applies per-object material factors to a node and its whole subtree, replacing whatever the
        /// imported materials carried. Pass <paramref name="enabled"/>=false to hand the subtree back
        /// to its imported materials. Returns false for a stale or foreign node, or a factor the host
        /// rejects (a non-finite value, an environment lane above 3).
        /// </summary>
        public bool try_set_material_override(node_id node, in material_override value, bool enabled = true) {
            return try_set_material_override(node, value, enabled, out _);
        }

        public unsafe bool try_set_material_override(node_id node, in material_override value, bool enabled,
                                                     out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            material_override_desc record;
            value.write_to(&record, enabled);
            status = scene_api.assign_material_override(handle, node.handle, &record);
            return status == script_status.success;
        }

        /// <summary>
        /// Reads how many children a node has. Pass a default <paramref name="node"/> to count the
        /// tree's ROOTS instead, which together with <see cref="try_get_child"/> walks the whole graph
        /// from one starting handle. Returns false for a stale or foreign node.
        /// </summary>
        public bool try_get_child_count(node_id node, out uint count) {
            return try_get_child_count(node, out count, out _);
        }

        public bool try_get_child_count(node_id node, out uint count, out script_status status) {
            count = 0;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            // A default handle IS the tree's root list (see scene_api::node_child_count), so there is no
            // node to validate here.
            unsafe {
                uint result;
                status = scene_api.query_child_count(handle, node.handle, &result);                if (status != script_status.success) {
                    return false;
                }
                count = result;
            }
            return true;
        }

        /// <summary>
        /// Reads the child at <paramref name="index"/>; a default <paramref name="node"/> reads the
        /// tree's root at that index. Returns false when the index is past the end.
        /// </summary>
        public bool try_get_child(node_id node, uint index, out node_id child) {
            return try_get_child(node, index, out child, out _);
        }

        public bool try_get_child(node_id node, uint index, out node_id child, out script_status status) {
            child = default;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            unsafe {
                node_handle result;
                status = scene_api.query_child(handle, node.handle, index, &result);
                if (status != script_status.success) {
                    return false;
                }
                if (result.value == 0) {
                    status = script_status.script_failure;
                    return false;
                }
                child = new node_id(result, context);
            }
            return true;
        }

        /// <summary>
        /// Counts the tree's roots.
        /// </summary>
        public bool try_get_root_count(out uint count) {
            return try_get_child_count(default, out count);
        }

        public bool try_get_root_count(out uint count, out script_status status) {
            return try_get_child_count(default, out count, out status);
        }

        /// <summary>
        /// Reads the root at <paramref name="index"/>.
        /// </summary>
        public bool try_get_root(uint index, out node_id root) {
            return try_get_child(default, index, out root);
        }

        public bool try_get_root(uint index, out node_id root, out script_status status) {
            return try_get_child(default, index, out root, out status);
        }

        /// <summary>
        /// Reads the name a node was created with. The bytes belong to the node, so they are copied out
        /// before this returns. Returns false for a stale or foreign node.
        /// </summary>
        public bool try_get_name(node_id node, out string? name) {
            return try_get_name(node, out name, out _);
        }

        public unsafe bool try_get_name(node_id node, out string? name, out script_status status) {
            name = null;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            utf8_view view;
            status = scene_api.query_node_name(handle, node.handle, &view);
            if (status != script_status.success) {
                return false;
            }
            name = view.length == 0 ? string.Empty : System.Text.Encoding.UTF8.GetString(view.data, checked((int)view.length));
            return true;
        }

        /// <summary>
        /// Renames a node in place. The new name is capped at 256 UTF-8 bytes; an empty name, a longer
        /// one, or one that carries a NUL byte is invalid_argument, and a stale or foreign node is
        /// invalid_node. Names are not unique: a rename may leave two nodes sharing one name, and a
        /// later lookup returns the first of them in depth-first order. A name read with
        /// <see cref="try_get_name"/> before the rename is a copy, so it stays valid; the view the
        /// host hands out internally does not.
        /// </summary>
        public bool try_set_name(node_id node, string name) {
            return try_set_name(node, name, out _);
        }

        public bool try_set_name(node_id node, string name, out script_status status) {
            if (handle == 0 || string.IsNullOrEmpty(name)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            using var text = native_string.create(name);
            status = scene_api.assign_node_name(handle, node.handle, text.view);
            return status == script_status.success;
        }

        /// <summary>
        /// Reads the opaque 32-bit word the game attached to a node (four are left alone by every host
        /// entry). They are free storage, not a host feature: nothing in the renderer reads them.
        /// </summary>
        public bool try_get_flags(node_id node, out uint flags) {
            return try_get_flags(node, out flags, out _);
        }

        public bool try_get_flags(node_id node, out uint flags, out script_status status) {
            flags = 0;
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            unsafe {
                uint result;
                status = scene_api.query_node_flags(handle, node.handle, &result);
                if (status != script_status.success) {
                    return false;
                }
                flags = result;
            }
            return true;
        }

        /// <summary>
        /// Writes the bits of <paramref name="flags"/> selected by <paramref name="mask"/>, leaving the
        /// others as they were. Pass a full mask to replace the whole word.
        /// </summary>
        public bool try_set_flags(node_id node, uint flags, uint mask = uint.MaxValue) {
            return try_set_flags(node, flags, mask, out _);
        }

        public bool try_set_flags(node_id node, uint flags, uint mask, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            status = scene_api.assign_node_flags(handle, node.handle, flags, mask);
            return status == script_status.success;
        }

        /// <summary>
        /// Moves a node under a new parent; a default <paramref name="parent"/> makes it a root. With
        /// <paramref name="keep_transform"/> (the default) the node stays where it is in the world and
        /// its local transform is recomputed, so a scene graph can be regrouped without anything
        /// moving. The move is refused for a stale or foreign handle, for a parent inside the node's own
        /// subtree, and for a target with a collapsed transform.
        /// </summary>
        public bool try_reparent(node_id node, node_id parent, bool keep_transform = true) {
            return try_reparent(node, parent, keep_transform, out _);
        }

        public bool try_reparent(node_id node, node_id parent, bool keep_transform, out script_status status) {
            if (handle == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!node.is_valid) {
                status = script_status.invalid_node;
                return false;
            }
            status = scene_api.assign_parent(handle, node.handle, parent.handle, keep_transform ? (byte)1 : (byte)0);
            return status == script_status.success;
        }

        public void Dispose() {
            destroy();
        }
    }
}
