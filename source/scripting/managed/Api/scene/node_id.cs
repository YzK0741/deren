using System;
using deren.scripting;

namespace deren {
    public readonly struct node_id : IEquatable<node_id> {
        internal readonly node_handle handle;
        private readonly node_context? context;

        internal node_id(node_handle handle, node_context? context = null) {
            this.handle = handle;
            this.context = context;
        }

        /// <summary>
        /// The scene tree this node belongs to, or 0 when the handle came from somewhere that does
        /// not know it (a plain scene_api handle). The animation entries use it to address a
        /// placement's player, and treat 0 as "the scene that owns the players".
        /// </summary>
        internal ulong tree_handle => context is null ? 0UL : context.tree_handle;

        /// <summary>The native Script Scene ID, distinct from the managed tree handle.</summary>
        internal ulong script_scene_id => context is null ? 0UL : context.script_scene_id;

        /// <summary>
        /// True when this handle names a scene node. A syntactically valid handle can still be
        /// stale; use <see cref="is_alive()"/> for a liveness check.
        /// </summary>
        public bool is_valid => handle.value != 0;

        private bool try_access(out node_context? current, out script_status status) {
            current = context;
            if (handle.value == 0 || current is null) {
                status = script_status.invalid_node;
                return false;
            }
            status = current.check_access();
            return status == script_status.success;
        }

        private bool try_resolve_tree(out ulong tree, out scene_tree? managed_tree, out script_status status) {
            tree = 0;
            managed_tree = null;
            var current = context;
            if (handle.value == 0 || current is null) {
                status = script_status.invalid_node;
                return false;
            }
            status = current.try_resolve_tree(out tree, out managed_tree);
            return status == script_status.success;
        }

        // Animation commands take a default node as "the scene's first player". A non-default node
        // must resolve a real tree handle; detached, destroyed-tree and legacy script contexts must
        // not silently address the default scene.
        internal bool try_resolve_animation(out ulong tree, out script_status status) {
            tree = 0;
            if (handle.value == 0) {
                status = script_status.success;
                return true;
            }
            if (!try_resolve_tree(out tree, out var managed_tree, out status)) {
                tree = 0;
                return false;
            }
            if (tree == 0 || managed_tree is null) {
                tree = 0;
                status = script_status.invalid_argument;
                return false;
            }
            return true;
        }

        /// <summary>
        /// True when the handle is still the live node. A stale or foreign handle returns false
        /// instead of throwing.
        /// </summary>
        public bool is_alive() {
            return is_alive(out _);
        }

        public unsafe bool is_alive(out script_status status) {
            if (!try_resolve_tree(out var tree, out var managed_tree, out status)) {
                return false;
            }
            transform_value ignored;
            status = managed_tree is not null
                ? scene_api.query_tree_transform(tree, handle, &ignored)
                : scene_api.query_transform(handle, &ignored);
            return status == script_status.success;
        }

        /// <summary>
        /// Reads this node's local transform. Returns false for a stale, foreign, or otherwise
        /// unavailable node; it does not throw.
        /// </summary>
        public bool try_get_transform(out transform_value value) {
            return try_get_transform(out value, out _);
        }

        public unsafe bool try_get_transform(out transform_value value, out script_status status) {
            value = default;
            if (!try_resolve_tree(out var tree, out var managed_tree, out status)) {
                return false;
            }
            transform_value result;
            status = managed_tree is not null
                ? scene_api.query_tree_transform(tree, handle, &result)
                : scene_api.query_transform(handle, &result);
            if (status != script_status.success) {
                return false;
            }
            value = result;
            return true;
        }

        /// <summary>
        /// Writes a placement transform. Imported mesh and skeleton children are read-only.
        /// Returns false when the node is unavailable or
        /// the native side rejects the pose; it does not throw.
        /// </summary>
        public bool try_set_transform(in transform_value value) {
            return try_set_transform(value, out _);
        }

        public unsafe bool try_set_transform(in transform_value value, out script_status status) {
            if (!try_resolve_tree(out var tree, out var managed_tree, out status)) {
                return false;
            }
            var copy = value;
            status = managed_tree is not null
                ? scene_api.assign_tree_transform(tree, handle, &copy)
                : scene_api.assign_transform(handle, &copy);
            return status == script_status.success;
        }

        /// <summary>Reads the name a node was created with, or null when the node is unavailable.</summary>
        public bool try_get_name(out string? name) {
            return try_get_name(out name, out _);
        }

        public unsafe bool try_get_name(out string? name, out script_status status) {
            name = null;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            utf8_view view;
            status = scene_api.query_node_name(tree, handle, &view);
            if (status != script_status.success) {
                return false;
            }
            name = view.length == 0
                ? string.Empty
                : System.Text.Encoding.UTF8.GetString(view.data, checked((int)view.length));
            return true;
        }

        /// <summary>Renames this node. The new name is validated by the native tree.</summary>
        public bool try_set_name(string name) {
            return try_set_name(name, out _);
        }

        public bool try_set_name(string name, out script_status status) {
            if (string.IsNullOrEmpty(name)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            using var text = native_string.create(name);
            status = scene_api.assign_node_name(tree, handle, text.view);
            return status == script_status.success;
        }

        /// <summary>Shows or hides this node and its whole subtree.</summary>
        public bool try_set_visible(bool visible) {
            return try_set_visible(visible, out _);
        }

        public bool try_set_visible(bool visible, out script_status status) {
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.assign_tree_visible(tree, handle, visible);
            return status == script_status.success;
        }

        /// <summary>Reads the opaque 32-bit word the game attached to this node.</summary>
        public bool try_get_flags(out uint flags) {
            return try_get_flags(out flags, out _);
        }

        public unsafe bool try_get_flags(out uint flags, out script_status status) {
            flags = 0;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            uint result;
            status = scene_api.query_node_flags(tree, handle, &result);
            if (status != script_status.success) {
                return false;
            }
            flags = result;
            return true;
        }

        /// <summary>Writes the bits selected by <paramref name="mask"/>; the other bits stay unchanged.</summary>
        public bool try_set_flags(uint flags, uint mask = uint.MaxValue) {
            return try_set_flags(flags, mask, out _);
        }

        public bool try_set_flags(uint flags, uint mask, out script_status status) {
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.assign_node_flags(tree, handle, flags, mask);
            return status == script_status.success;
        }

        /// <summary>Gets the world bounds of the visible asset subtree, or its pivot when empty.</summary>
        public bool try_get_bounds(out vector_3 center, out float radius) {
            return try_get_bounds(out center, out radius, out _);
        }

        public bool try_get_bounds(out vector_3 center, out float radius, out script_status status) {
            center = default;
            radius = 0;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_tree.query_bounds(tree, handle, out center, out radius);
            return status == script_status.success;
        }

        /// <summary>Counts this node's children.</summary>
        public bool try_get_child_count(out uint count) {
            return try_get_child_count(out count, out _);
        }

        public unsafe bool try_get_child_count(out uint count, out script_status status) {
            count = 0;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            uint result;
            status = scene_api.query_child_count(tree, handle, &result);
            if (status != script_status.success) {
                return false;
            }
            count = result;
            return true;
        }

        /// <summary>Reads the child at <paramref name="index"/>; the child inherits this node's context.</summary>
        public bool try_get_child(uint index, out node_id child) {
            return try_get_child(index, out child, out _);
        }

        public unsafe bool try_get_child(uint index, out node_id child, out script_status status) {
            child = default;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            node_handle result;
            status = scene_api.query_child(tree, handle, index, &result);
            if (status != script_status.success) {
                return false;
            }
            if (result.value == 0) {
                status = script_status.script_failure;
                return false;
            }
            child = new node_id(result, current);
            return true;
        }

        /// <summary>Creates a child under this node; the child inherits this node's context.</summary>
        public bool try_create_child(string? name, in transform_value local, out node_id child) {
            return try_create_child(name, local, out child, out _);
        }

        public unsafe bool try_create_child(string? name, in transform_value local, out node_id child,
                                            out script_status status) {
            child = default;
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            using var text = native_string.create(name);
            var copy = local;
            node_handle created;
            status = scene_api.create_tree_node(tree, handle, text.view, &copy, &created);
            if (status != script_status.success) {
                return false;
            }
            if (created.value == 0) {
                status = script_status.script_failure;
                return false;
            }
            child = new node_id(created, current);
            current.script?.nodes?.note_dynamic_child(this, child);
            return true;
        }

        /// <summary>Destroys this node and its whole subtree.</summary>
        public bool try_destroy() {
            return try_destroy(out _);
        }

        public bool try_destroy(out script_status status) {
            if (!try_access(out var current, out status)) {
                return false;
            }
            if (current!.script?.nodes is { } nodes) {
                return nodes.try_destroy(this, out status);
            }
            var tree = current.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            status = scene_api.destroy_tree_node(tree, handle);
            return status == script_status.success;
        }

        /// <summary>
        /// Moves this node under <paramref name="parent"/>; a default parent makes it a root. The
        /// parent must belong to the same scene tree. Document-owned script nodes reject structural
        /// moves; dynamic script nodes use the scene_nodes management path.
        /// </summary>
        public bool try_reparent(node_id parent, bool keep_transform = true) {
            return try_reparent(parent, keep_transform, out _);
        }

        public bool try_reparent(node_id parent, bool keep_transform, out script_status status) {
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            if (parent.handle.value != 0) {
                var parent_context = parent.context;
                if (parent_context is null || parent_context.tree_handle != tree) {
                    status = script_status.invalid_node;
                    return false;
                }
                var parent_status = parent_context.check_access();
                if (parent_status != script_status.success) {
                    status = parent_status;
                    return false;
                }
            }
            if (current.script?.nodes is { } nodes) {
                return nodes.try_reparent(this, parent, keep_transform, out status);
            }
            status = scene_api.assign_parent(tree, handle, parent.handle, keep_transform ? (byte)1 : (byte)0);
            return status == script_status.success;
        }

        /// <summary>Switches every imported primitive under this bind root to a declared pipeline.</summary>
        public bool try_set_pipeline(string pipeline) {
            return try_set_pipeline(pipeline, out _);
        }

        public bool try_set_pipeline(string pipeline, out script_status status) {
            if (string.IsNullOrEmpty(pipeline)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            using var text = native_string.create(pipeline);
            status = scene_api.assign_pipeline(tree, handle, text.view);
            return status == script_status.success;
        }

        /// <summary>Applies per-object material factors to this node and its whole subtree.</summary>
        public bool try_set_material_override(in material_override value, bool enabled = true) {
            return try_set_material_override(value, enabled, out _);
        }

        public unsafe bool try_set_material_override(in material_override value, bool enabled,
                                                      out script_status status) {
            if (!try_access(out var current, out status)) {
                return false;
            }
            var tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            material_override_desc record;
            value.write_to(&record, enabled);
            status = scene_api.assign_material_override(tree, handle, &record);
            return status == script_status.success;
        }

        private bool try_get_query_context(out node_context? current, out ulong tree, out script_status status) {
            tree = 0;
            if (!try_access(out current, out status)) {
                return false;
            }
            tree = current!.tree_handle;
            if (tree == 0) {
                status = script_status.invalid_argument;
                return false;
            }
            return true;
        }

        /// <summary>
        /// Reads the immediate parent. A root succeeds with a default parent; stale, foreign and
        /// default nodes fail with invalid_node. The result inherits this node's context.
        /// </summary>
        public bool try_get_parent(out node_id parent) => try_get_parent(out parent, out _);

        public unsafe bool try_get_parent(out node_id parent, out script_status status) {
            parent = default;
            if (!try_get_query_context(out var current, out var tree, out status)) {
                return false;
            }
            node_handle parent_handle = default;
            status = node_transform_api.read_parent(tree, handle, &parent_handle);
            if (status != script_status.success) {
                return false;
            }
            parent = parent_handle.value == 0 ? default : new node_id(parent_handle, current);
            return true;
        }

        /// <summary>Reads the exact native local matrix; unlike TRS extraction it preserves shear.</summary>
        public bool try_get_local_matrix(out matrix_4x4 matrix) => try_get_local_matrix(out matrix, out _);

        public unsafe bool try_get_local_matrix(out matrix_4x4 matrix, out script_status status) {
            matrix = default;
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = new matrix_4x4();
            status = node_transform_api.read_local_matrix(tree, handle, (float*)&value);
            if (status != script_status.success) {
                return false;
            }
            if (!value.is_finite) {
                status = script_status.script_failure;
                return false;
            }
            matrix = value;
            return true;
        }

        /// <summary>
        /// Reads the native world matrix. Older hosts without the node_transform module fall back
        /// to node_bounds.space; invalid modules and native failures never fall back.
        /// </summary>
        public bool try_get_world_matrix(out matrix_4x4 matrix) => try_get_world_matrix(out matrix, out _);

        public unsafe bool try_get_world_matrix(out matrix_4x4 matrix, out script_status status) {
            matrix = default;
            if (!try_get_query_context(out var current, out var tree, out status)) {
                return false;
            }
            if (node_transform_api.should_use_space_world_fallback) {
                var tree_object = current!.tree;
                if (tree_object == null) {
                    status = script_status.module_unavailable;
                    return false;
                }
                var space_status = tree_object.query_node_space(this, out var world_native, out _);
                if (space_status != script_status.success) {
                    status = space_status;
                    return false;
                }
                var fallback = matrix_4x4.from(world_native);
                if (!fallback.is_finite) {
                    status = script_status.script_failure;
                    return false;
                }
                matrix = fallback;
                status = script_status.success;
                return true;
            }
            var value = new matrix_4x4();
            status = node_transform_api.read_world_matrix(tree, handle, (float*)&value);
            if (status != script_status.success) {
                return false;
            }
            if (!value.is_finite) {
                status = script_status.script_failure;
                return false;
            }
            matrix = value;
            return true;
        }

        /// <summary>
        /// Reads the world-space translation. The native path uses the modern module; older hosts
        /// may fall back to node_bounds.space's world matrix translation.
        /// </summary>
        public bool try_get_world_position(out vector_3 position) => try_get_world_position(out position, out _);

        public unsafe bool try_get_world_position(out vector_3 position, out script_status status) {
            position = default;
            if (!try_get_query_context(out var current, out var tree, out status)) {
                return false;
            }
            if (node_transform_api.should_use_space_world_position_fallback) {
                var tree_object = current!.tree;
                if (tree_object == null) {
                    status = script_status.module_unavailable;
                    return false;
                }
                var space_status = tree_object.query_node_space(this, out var world_native, out _);
                if (space_status != script_status.success) {
                    status = space_status;
                    return false;
                }
                var fallback = new vector_3(world_native.M41, world_native.M42, world_native.M43);
                if (!fallback.is_finite) {
                    status = script_status.script_failure;
                    return false;
                }
                position = fallback;
                status = script_status.success;
                return true;
            }
            var value = default(vector_3);
            status = node_transform_api.read_world_position(tree, handle, (float*)&value);
            if (status != script_status.success) {
                return false;
            }
            if (!value.is_finite) {
                status = script_status.script_failure;
                return false;
            }
            position = value;
            return true;
        }

        /// <summary>Reads the local translation column of the exact native local matrix.</summary>
        public bool try_get_local_position(out vector_3 position) => try_get_local_position(out position, out _);

        public unsafe bool try_get_local_position(out vector_3 position, out script_status status) {
            position = default;
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = default(vector_3);
            status = node_transform_api.read_local_position(tree, handle, &value);
            if (status != script_status.success) {
                return false;
            }
            if (!value.is_finite) {
                status = script_status.script_failure;
                return false;
            }
            position = value;
            return true;
        }

        /// <summary>
        /// Replaces only the local translation. The local 3x3 linear part, placement rotation,
        /// placement scale and any shear stay unchanged.
        /// </summary>
        public bool try_set_local_position(vector_3 position) => try_set_local_position(position, out _);

        public unsafe bool try_set_local_position(vector_3 position, out script_status status) {
            if (!position.is_finite) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = position;
            status = node_transform_api.write_local_position(tree, handle, &value);
            return status == script_status.success;
        }

        /// <summary>
        /// Places this node at a world position by solving against the parent world matrix in
        /// double-precision affine arithmetic. Only the local translation changes.
        /// </summary>
        public bool try_set_world_position(vector_3 position) => try_set_world_position(position, out _);

        public unsafe bool try_set_world_position(vector_3 position, out script_status status) {
            if (!position.is_finite) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = position;
            status = node_transform_api.write_world_position(tree, handle, &value);
            return status == script_status.success;
        }

        private static bool finite_quaternion(quaternion value) =>
            float.IsFinite(value.x) && float.IsFinite(value.y) &&
            float.IsFinite(value.z) && float.IsFinite(value.w);

        /// <summary>Reads the logical local rotation from the placement or a decomposable matrix.</summary>
        public bool try_get_local_rotation(out quaternion rotation) => try_get_local_rotation(out rotation, out _);

        public unsafe bool try_get_local_rotation(out quaternion rotation, out script_status status) {
            rotation = default;
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = default(quaternion);
            status = node_transform_api.read_local_rotation(tree, handle, (float*)&value);
            if (status != script_status.success) {
                return false;
            }
            if (!finite_quaternion(value)) {
                status = script_status.script_failure;
                return false;
            }
            rotation = value;
            return true;
        }

        /// <summary>Writes the local rotation, preserving position, signed scale and shear checks.</summary>
        public bool try_set_local_rotation(quaternion rotation) => try_set_local_rotation(rotation, out _);

        public unsafe bool try_set_local_rotation(quaternion rotation, out script_status status) {
            if (!finite_quaternion(rotation)) {
                status = script_status.invalid_argument;
                return false;
            }
            var unit = rotation.normalized;
            if (!finite_quaternion(unit)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = unit;
            status = node_transform_api.write_local_rotation(tree, handle, (float*)&value);
            return status == script_status.success;
        }

        /// <summary>Reads the quaternion product of local rotations from the node to the root.</summary>
        public bool try_get_world_rotation(out quaternion rotation) => try_get_world_rotation(out rotation, out _);

        public unsafe bool try_get_world_rotation(out quaternion rotation, out script_status status) {
            rotation = default;
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = default(quaternion);
            status = node_transform_api.read_world_rotation(tree, handle, (float*)&value);
            if (status != script_status.success) {
                return false;
            }
            if (!finite_quaternion(value)) {
                status = script_status.script_failure;
                return false;
            }
            rotation = value;
            return true;
        }

        /// <summary>Writes the logical world rotation without changing positions or signed scales.</summary>
        public bool try_set_world_rotation(quaternion rotation) => try_set_world_rotation(rotation, out _);

        public unsafe bool try_set_world_rotation(quaternion rotation, out script_status status) {
            if (!finite_quaternion(rotation)) {
                status = script_status.invalid_argument;
                return false;
            }
            var unit = rotation.normalized;
            if (!finite_quaternion(unit)) {
                status = script_status.invalid_argument;
                return false;
            }
            if (!try_get_query_context(out _, out var tree, out status)) {
                return false;
            }
            var value = unit;
            status = node_transform_api.write_world_rotation(tree, handle, (float*)&value);
            return status == script_status.success;
        }

        /// <summary>
        /// Inverts the current world matrix. Singular, non-finite, or numerically unusable matrices
        /// fail with invalid_argument and a default output; no unverified approximation is returned.
        /// </summary>
        public bool try_get_world_to_local_matrix(out matrix_4x4 matrix) =>
            try_get_world_to_local_matrix(out matrix, out _);

        public bool try_get_world_to_local_matrix(out matrix_4x4 matrix, out script_status status) {
            matrix = default;
            if (!try_get_world_matrix(out var world, out status)) {
                return false;
            }
            if (!world.try_inverse(out matrix)) {
                matrix = default;
                status = script_status.invalid_argument;
                return false;
            }
            return true;
        }

        public bool Equals(node_id other) {
            return handle.value == other.handle.value;
        }

        public override bool Equals(object? obj) {
            return obj is node_id other && Equals(other);
        }

        public override int GetHashCode() {
            return handle.value.GetHashCode();
        }

        public static bool operator ==(node_id left, node_id right) {
            return left.Equals(right);
        }

        public static bool operator !=(node_id left, node_id right) {
            return !left.Equals(right);
        }
    }
}
