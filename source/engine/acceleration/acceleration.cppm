// ============================================================================
// module: deren.engine.acceleration_structure
// module version: 2.1.0  (independent of the app version in CMakeLists project(VERSION))
//
// Ray-tracing acceleration structures: the bottom level structures of the
// scene's shadow casters, built from the geometry buffers the raster passes
// already draw from (no copy, no re-upload), and the host-side bookkeeping a later
// top level structure and its instance table are built on.
//
// Depends on deren.vulkan.core (device, queue, VMA).
//
// evolve: bump MAJOR on breaking interface changes, MINOR on additive features,
//         PATCH on internal fixes - independently of the rest of the project.
// ============================================================================
module;

#include <glm/glm.hpp>

export module deren.engine.acceleration_structure;
export import deren.utility.shared;

import deren.promise.rhi; // the contract's buffer handle + unique_object: the storage and scratch objects it creates
import deren.engine.pass.chain;
import deren.engine.pass.buffer_storage;
import deren.engine.render_resource;
import deren.engine.render_resource.instances;
export import deren.vstd;
// (③-D/E step 1b: the `export import deren.vulkan.core;` that used to sit here is GONE - these
//  classes take `rhi::api_core&` plus a device resolved through the escape, so this module no longer
//  imports the backend at all.)

/**
 * @file source/engine/acceleration/acceleration.cppm
 * @defgroup engine_acceleration_structure Ray-Tracing Acceleration Structures
 * @brief Bottom level acceleration structures for the renderer's geometry buffers.
 *
 * The engine's geometry already lives in device-local vertex and index buffers, and an acceleration
 * structure build reads exactly those - so a BLAS is a *view* of the renderer's geometry rather than a
 * second copy of it. That is the whole design: `geometry_source` carries two DEVICE ADDRESSES and a
 * triangle count, and nothing in this module knows what a primitive, a material or a draw call is.
 *
 * Two things are deliberately not here yet, and both are additive rather than structural changes:
 *  - COMPACTION. `VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR` plus a size query and a
 *    copy typically halves the memory, at the price of a second command and a query reset; measuring
 *    the uncompacted cost first (Sponza: 17.8 MiB for 262k triangles) is what makes that decision
 *    reviewable rather than assumed. It is also a BOTTOM level concern here: the top level is rebuilt
 *    every frame, and a compacted structure is rebuilt in place rather than re-compacted.
 *  - the shading a ray-traced hit needs. The instance table IS filled (see instance_record) and its first
 *    consumer is now the shadow's any-hit stage, which resolves a hit back to a triangle's vertices and its
 *    material through it (see source/shaders/rt_shadow.rahit).
 *
 * What a hit can and cannot be told, today, is worth stating where it is decided:
 *  - NO geometry is built OPAQUE any more, and that is a reversal: the flag DECLARES "no any-hit shader may be
 *    invoked", and while every geometry carried it - which is what this module shipped with, because an inline
 *    ray query has no any-hit stage and a MASK surface was therefore as solid as its bounding triangles - the
 *    ray-tracing shadow's any-hit stage could not have run at all. Whether a geometry is opaque is a property
 *    of its MATERIAL, which this module is not told (it is handed vertex and index addresses), so the flag is
 *    off for every geometry and the alphaMode MASK decision is taken per HIT instead
 *    (source/shaders/rt_shadow.rahit, measured against the raster shadow there). Measured on an NVIDIA RTX 4060
 *    (591.59.0.0), lifting the flag changes no image: three capture arms with the closest-hit stage silenced
 *    all produced the correct frame, differing by 0.01 whole-frame mean - the flag changes the BUILT structure
 *    and with it the traversal order, not the visibility.
 *  - a skinned or morphed mesh is built from its SOURCE vertex buffer, which holds the bind pose: the
 *    deformation happens in the vertex shader and never reaches this memory. Such a primitive casts
 *    its bind-pose shadow until a compute skinning pass exists to write deformed vertices somewhere a
 *    build can read.
 */
namespace deren::engine::acceleration_structure {
    /// The contract's names under the short alias this file's ~95 neighbours use; it used to arrive with
    /// `deren.vulkan.core`, which this module no longer imports (③-D/E step 1b).
    namespace rhi = deren::promise::rhi;
    /// The portable usage bits a geometry buffer needs for acceleration-structure builds.
    export constexpr rhi::buffer_flags build_input_usage =
        rhi::to_bits(rhi::buffer_flag::device_address) | rhi::to_bits(rhi::buffer_flag::acceleration_structure_input);

    /**
     * @ingroup engine_acceleration_structure
     * @brief one indexed triangle geometry to build a bottom level structure from
     * @note the addresses come from `vkGetBufferDeviceAddress` on the renderer's vertex and index
     *       buffers; `index_address` may be 0 for a non-indexed geometry, which the build then reads as
     *       a flat vertex list
     */
    export struct geometry_source {
        std::uintptr_t vertex_address = 0; // first vertex, already offset into the buffer
        std::uint32_t vertex_stride = 0;   // bytes per vertex (the engine's interleaved layout)
        std::uint32_t vertex_count = 0;
        std::uintptr_t index_address = 0; // first index, already offset into the buffer
        deren::promise::rhi::index_type index_type = deren::promise::rhi::index_type::uint32;
        std::uint32_t index_count = 0; // triangles = index_count / 3
        /**
         * THE OPACITY MICROMAP this geometry consults, when it has one: the handle, the PER-TRIANGLE index buffer
         * the traversal reads to find its micromap triangle, and the usage record the micromap was built with (the
         * attachment repeats it, so it is carried here rather than looked up).
         *
         * A micromap makes a micro-triangle's opacity the traversal's business instead of a shader's: a triangle
         * whose micro-triangles are opaque is committed without any-hit work, a transparent one is skipped, and an
         * UNKNOWN one invokes the any-hit shader - which is what makes an all-unknown micromap a no-op and a
         * decisive test at the same time.
         *
         * @note a null handle means no micromap, which is also the state of every geometry on a device without
         *       VK_EXT_opacity_micromap: nothing changes for it.
         */
        /// TIER-1 SINCE PLAN S1's P4: the micromap is an OBJECT (`rhi::micromap`), and it carries its usage record
        /// and the index array the traversal reads - so this field is ONE handle where it used to be a driver
        /// handle plus an index buffer address, a stride and a usage record. A null handle means no micromap,
        /// which is also the state of every geometry on a device without VK_EXT_opacity_micromap.
        deren::promise::rhi::micromap* opacity_micromap = nullptr;
    };

    /**
     * @ingroup engine_acceleration_structure
     * @brief what a build cost, for the startup log
     * @note `build_ms` is HOST time inside record_build() - creating buffers and recording the command
     *       - which is what a load-time step can be judged by. The GPU time of the build itself is the
     *       frame's, and belongs in the pass timings like any other pass.
     */
    export struct build_stats {
        std::uint32_t geometry_count = 0;
        std::uint64_t triangle_count = 0;
        std::uint64_t structure_bytes = 0;
        std::uint64_t scratch_bytes = 0; // the scratch BUFFER, i.e. the aligned per-geometry ranges in it
        double build_ms = 0.0;
    };

    /**
     * @ingroup engine_acceleration_structure
     * @brief one entry of the instance table: what a shader needs to resolve a hit back to a surface
     * @note filled now - the build already walks the same instance list - even though the first ray
     *       that lands (a shadow ray) only asks "did anything block me": shading at a hit needs the
     *       triangle's vertex data and the material, and reconstructing that list later would mean
     *       walking the scene a second time for information this pass has in hand.
     * @note the two addresses are the BUFFER's device address (the base), not an offset into it, and
     *       they are the same value the bottom level build feeds the geometry - which is what makes a
     *       shader's `index_buffer[3 * triangle]` fetch the very triangle the ray hit. A buffer has an
     *       address only because the primitive upload sets SHADER_DEVICE_ADDRESS_BIT whenever the
     *       device supports it (see acceleration_structure::build_input_usage), so a shader reads them
     *       through a buffer reference and needs no descriptor for them.
     * @note `model` is the object -> world matrix the raster passes draw with, for the one thing a hit
     *       cannot get from the ray: the interpolated vertex NORMAL is in object space, and turning it
     *       into the shading normal is `normalize(mat3(model) * n)` - exactly what pbr.vert does. The
     *       hit's world POSITION does not need it: that is the ray's origin plus t times its direction.
     * @note `index_type` is a RHI index type: a shader reads 16-bit indices by loading a 32-bit word and
     *       taking the half its index falls in, which avoids depending on 16-bit storage access.
     * @note std430 layout as the shader declares it: two 8-byte addresses, a 16-byte-aligned mat4, then
     *       four 4-byte fields = 96 bytes, no padding. The static_assert below is what keeps a field
     *       added here from silently shifting every lane after it in the shader's copy of this struct.
     */
    export struct instance_record {
        std::uintptr_t vertex_address = 0; // the vertex buffer's device address (base)
        std::uintptr_t index_address = 0;  // the index buffer's device address (base)
        glm::mat4 model = glm::mat4(1.0f); // object -> world, for the vertex normal
        std::uint32_t vertex_stride = 0;
        std::uint32_t index_type = 0;     // RHI index type, for the shader that indexes with it
        std::uint32_t material_index = 0; // into the scene's material table (set 0 binding 5)
        std::uint32_t primitive_index = 0;
    };
    static_assert(sizeof(instance_record) == 96, "the shader's copy of instance_record must match this layout");

    /**
     * @ingroup engine_acceleration_structure
     * @brief one instance of the top level structure: which bottom level, where it sits, what it is
     */
    export struct instance_source {
        glm::mat4 transform = glm::mat4(1.0f); // the world matrix the raster passes draw this instance with
        std::uint32_t blas_index = 0;          // index into the bottom_level_structures it was added to
        instance_record record = {};           // what the shader sees through instanceCustomIndex
        // Instance mask tested by TraceRay before any hit. 0xFF preserves "visible to every ray"; the scene
        // sets bit0 for RT shadows and bit1 for RT reflections (see runtime::rt_casters).
        std::uint32_t mask = 0xFFu;
    };

    /**
     * @ingroup engine_acceleration_structure
     * @brief the scene's bottom level structures, built in one command
     * @note the builds are batched into ONE `vkCmdBuildAccelerationStructuresKHR` call, which is why the
     *       scratch space is one buffer with a per-geometry aligned range. THE REASON IS NOT THAT THE
     *       BUILDS RUN IN ORDER: Vulkan gives no ordering between the builds of a single call, and a
     *       build that reads another's output needs its synchronization. The per-geometry ranges are
     *       what remove the QUESTION instead of relying on an answer - no two builds share scratch, so no
     *       ordering is needed, and the batching is purely a CPU-side win.
     */
    export class bottom_level_structures {
        /// ONE GEOMETRY'S STRUCTURE, AND NOTHING ELSE (P1b-2): the tier-1 object creates and destroys the
        /// storage, the scratch, the size query and the alignment, so what stays here is the HANDLE plus the one bit the
        /// caller declared (whether it may be refitted). The geometry the build reads lives in the backend's
        /// a copy of the description, which is why a resize of `entries` cannot dangle a pointer any more -
        /// the container this class used to be careful about (`micromap_geometries`, a deque for exactly that
        /// reason) is gone with it.
        struct entry {
            deren::engine::pass::pass_chain storage_chain;
            render_resource::instances::resource_snapshot storage_view;
            render_resource::instances::view<rhi::acceleration_structure> structure = {};
            bool refittable = false; // built with ALLOW_UPDATE, so record_update may refit it
        };

        /// Deliberately NOT called `vk`: add() and record_build() bind a local `core& vk`, and that
        /// local would hide a member of the same name - MSVC /W4 reports C4458, an error under /WX
        /// (clang does not warn: -Wshadow is not enabled there).
        /// THE CONTRACT FACE, NOT THE BACKEND CLASS (③-D/E step 1b): non-const, because creating and
        /// releasing the structures goes through the contract's factories.
        rhi::api_core* contract = nullptr;
        rhi::shared_object<rhi::api_core> device_root;
        deren::utility::vessel::vector<entry> entries = {};
        build_stats stats = {};

    public:
        explicit bottom_level_structures(rhi::api_core& face, rhi::shared_object<rhi::api_core> const& access = {});
        bottom_level_structures(bottom_level_structures const&) =
            delete ("bottom_level_structures is non-copyable: construct it in place and keep its identity");
        bottom_level_structures& operator=(bottom_level_structures const&) =
            delete ("bottom_level_structures is non-copyable: configure the object in place");
        bottom_level_structures(bottom_level_structures&&) =
            delete ("bottom_level_structures is non-movable: its resources are tied to the current address");
        bottom_level_structures& operator=(bottom_level_structures&&) =
            delete ("bottom_level_structures is non-movable: its resources are tied to the current address");
        ~bottom_level_structures();

        /**
         * @ingroup engine_acceleration_structure
         * @brief create the structure and its storage for one geometry
         * @param source the geometry's addresses and triangle count
         * @param refittable build with ALLOW_UPDATE so record_update() may refit it every frame - for
         *        geometry whose BYTES change while its addresses and counts do not (a skinned mesh's
         *        vertices, written by source/shaders/geometry/compute_skin.slang). It costs traversal efficiency, which is
         *        why it is per geometry rather than a flag on the whole structure set.
         * @param dependencies
         * @return the index this geometry got, or an error message on failure
         * @note this is HOST work (a size query plus an allocation); the GPU build happens in
         *       record_build(). A source with no triangles is skipped and returns the index it WOULD
         *       have had, so the caller's indices stay aligned with its array.
         */
        std::expected<std::uint32_t, deren::utility::vessel::string>
        add(geometry_source const& source, bool refittable = false,
            std::span<std::shared_ptr<void const> const> dependencies = {});
        [[nodiscard]] render_resource::instances::resource_snapshot resources(std::uint32_t index) const noexcept {
            return index < entries.size() ? entries[index].storage_view : render_resource::instances::resource_snapshot{};
        }

        /**
         * @ingroup engine_acceleration_structure
         * @brief allocate the scratch and record every build into @p command_buffer
         * @return success, or an error message
         * @note must be recorded OUTSIDE a rendering instance (it is a transfer/compute-class command)
         * @note call once: a second call would rebuild into the same structures with no scratch space
         *       left (the buffer is sized by the first call's requirements)
         */
        std::expected<void, deren::utility::vessel::string> record_build(deren::promise::rhi::command_buffer& commands);

        /**
         * @ingroup engine_acceleration_structure
         * @brief REFIT the listed structures in place, because the bytes behind their geometry changed
         * @param commands
         * @param indices the geometry indices to refit (only the ones added with refittable = true)
         * @return success, or an error message
         * @note a refit is legal exactly when the geometry's ADDRESSES AND COUNTS are unchanged and only
         *       the memory they point at has been rewritten - which is the zero-copy shape a compute
         *       skinning pass produces (see source/shaders/geometry/compute_skin.slang). It reuses the scratch the build
         *       allocated, so it is cheap: no size query, no allocation, no rebuild of the structure.
         * @note the caller must have made the writes visible to the acceleration structure build stage
         *       first (a command-level barrier), or the refit reads whatever was there before
         */
        std::expected<void, deren::utility::vessel::string> record_update(deren::promise::rhi::command_buffer& commands,
                                                                          std::span<std::uint32_t const> indices) const;

        /** @brief how many structures were added */
        [[nodiscard]] std::uint32_t size() const noexcept {
            return static_cast<std::uint32_t>(this->entries.size());
        }

        /** @brief the structure at @p index, or nullptr when it was skipped (a geometry with no triangles) */
        [[nodiscard]] deren::promise::rhi::acceleration_structure* structure(std::uint32_t index) const noexcept {
            return index < this->entries.size() ? this->entries[index].structure.get() : nullptr;
        }

        /** @brief what the last build cost (see build_stats) */
        [[nodiscard]] build_stats const& last_stats() const noexcept {
            return this->stats;
        }
    };

    /**
     * @ingroup engine_acceleration_structure
     * @brief the scene's top level structure, rebuilt from the instance list once per frame
     *
     * @details the instances are host-visible arrays the caller fills through add(), and the structure
     *          itself is built into a command buffer. One set of resources PER FRAME SLOT, because with
     *          more than one frame in flight a single buffer would be rewritten by the frame being
     *          recorded while the previous one is still reading it - the same per-slot rule the
     *          engine's camera and material buffers follow.
     *
     * The build is MODE_BUILD every frame rather than MODE_UPDATE: an update can only change
     * transforms, requires the same instance count and ALLOW_UPDATE on the original build, and the
     * instance list here is culled per frame - so the cheaper update path is exactly the one that would
     * need the most bookkeeping to stay legal. It is PREFER_FAST_BUILD rather than PREFER_FAST_TRACE
     * for the same reason: this structure is built 60+ times a second and traversed a few times per
     * pixel, while the bottom levels are built once and traversed constantly.
     */
    export class top_level_structure {
        struct slot {
            deren::engine::pass::pass_chain storage_chain;
            deren::engine::pass::resource_storage_pass* storage_provider = nullptr;
            render_resource::instances::resource_snapshot storage_view;
            /// THE STRUCTURE ITSELF: the tier-1 object creates and destroys the instance records it reads (the caller writes
            /// them through `write_instances`), the storage, the scratch and the instance capacity - so this
            /// slot keeps ONE handle where it used to keep five objects and a size.
            render_resource::instances::view<deren::promise::rhi::acceleration_structure> structure = {};
            /// THE INSTANCE TABLE THE SHADER READS (through `instanceCustomIndex`): this is the ENGINE's
            /// data, not the driver's instance array, which is why it stays here - it is the per-instance
            /// record the hit shader resolves a hit back to a surface with.
            render_resource::instances::view<deren::promise::rhi::buffer> records = {};
            /// what `add()` has collected for the frame being recorded, handed to the structure at
            /// `record_build` (the backend copies it into its memory: the contract's record POD, the same
            /// shape a caller writes anywhere else).
            deren::utility::vessel::vector<deren::promise::rhi::acceleration_structure_instance> pending = {};
            std::uint32_t capacity = 0; // instances the records buffer can hold
            std::uint32_t count = 0;    // instances added this frame
            bool build_ready = false;
        };

        /// Deliberately NOT called `vk`: add() and record_build() bind a local `core& vk`, and that
        /// local would hide a member of the same name - MSVC /W4 reports C4458, an error under /WX
        /// (clang does not warn: -Wshadow is not enabled there).
        /// THE CONTRACT FACE, NOT THE BACKEND CLASS (③-D/E step 1b): non-const, because creating and
        /// releasing the structures goes through the contract's factories.
        rhi::api_core* contract = nullptr;
        /// the device's instance limit, from `device_capabilities` (the check that used to need a properties
        /// query of this module's)
        rhi::shared_object<rhi::api_core> device_root;
        std::uint64_t max_instances = 0;
        deren::utility::vessel::vector<slot> slots = {};
        std::uint32_t current_slot = 0;
        build_stats stats = {};

    public:
        /**
         * @brief create the top level structure for @p face, with one slot per frame in flight
         * @param face the contract face the structures are created and released through
         * @param frame_slot_count how many per-frame slots to allocate (the runtime's frame count)
         * @param access
         */
        explicit top_level_structure(rhi::api_core& face, std::uint32_t frame_slot_count,
                                     rhi::shared_object<rhi::api_core> const& access = {});
        top_level_structure(top_level_structure const&) =
            delete ("top_level_structure is non-copyable: construct it in place and keep its identity");
        top_level_structure&
        operator=(top_level_structure const&) = delete ("top_level_structure is non-copyable: configure the object in place");
        top_level_structure(top_level_structure&&) =
            delete ("top_level_structure is non-movable: its resources are tied to the current address");
        top_level_structure& operator=(top_level_structure&&) =
            delete ("top_level_structure is non-movable: its resources are tied to the current address");
        ~top_level_structure();
        [[nodiscard]] render_resource::instances::resource_snapshot resources(std::uint32_t slot) const noexcept {
            return slot < slots.size() ? slots[slot].storage_view : render_resource::instances::resource_snapshot{};
        }

        /**
         * @ingroup engine_acceleration_structure
         * @brief start a frame's instance list in @p frame_slot (discarding whatever the previous frame left in it)
         * @param frame_slot the slot the frame being recorded belongs to
         * @return success, or an error message when the slot's buffers cannot be sized
         * @note the slot is free to write because the runtime waits for it before recording (see
         *       runtime::pace_and_acquire), the same reason every other per-slot buffer is.
         */
        std::expected<void, deren::utility::vessel::string> begin(std::uint32_t frame_slot);

        /**
         * @ingroup engine_acceleration_structure
         * @brief append one instance to the current slot's list
         * @note @p source.blas_index must be an index of the bottom_level_structures the reference is
         *       taken from; a null handle there (a geometry that was skipped) skips the instance, so the
         *       caller's arrays stay aligned
         */
        std::expected<void, deren::utility::vessel::string> add(bottom_level_structures const& levels,
                                                                instance_source const& source);

        /**
         * @ingroup engine_acceleration_structure
         * @brief record the build of the current slot's list into @p command_buffer
         * @return success, or an error message
         */
        std::expected<void, deren::utility::vessel::string> record_build(deren::promise::rhi::command_buffer& commands);

        /** @brief the structure the slot's frame must bind, or nullptr when the slot is empty */
        [[nodiscard]] deren::promise::rhi::acceleration_structure* structure(std::uint32_t frame_slot) const noexcept {
            return frame_slot < this->slots.size() && this->slots[frame_slot].build_ready
                       ? this->slots[frame_slot].structure.get()
                       : nullptr;
        }

        /**
         * @brief the size the slot's structure was created with
         * @return that size, or 0 when the slot does not exist
         * @note PUBLISHED FOR THE DESCRIPTOR HEAP: a heap acceleration-structure descriptor is an ADDRESS RANGE
         *       (VkResourceDescriptorDataEXT has no AS member - see docs/descriptor_heap_migration.md), and
         *       VkDeviceAddressRangeEXT must carry a REAL size - a lesson this renderer already paid for on the
         *       material table (VUID-VkDeviceAddressRangeKHR-address-11365). The size query at creation is the only
         *       place that number exists, so it is kept rather than re-derived by a caller that cannot know it.
         */
        [[nodiscard]] std::uint64_t structure_size(std::uint32_t frame_slot) const noexcept {
            // THE NUMBER IS THE OBJECT'S NOW (tier-1 since abi 26): `size_bytes()` is what the backend cached
            // when it created the structure, so this module keeps no copy of it that could drift.
            return frame_slot < this->slots.size() && this->slots[frame_slot].structure
                       ? static_cast<std::uint64_t>(this->slots[frame_slot].structure->size_bytes())
                       : 0;
        }

        /**
         * @brief the size of the slot's instance table (binding 17): its capacity times the record's size
         * @return that size, or 0 when the slot does not exist
         * @note PUBLISHED for the same reason structure_size is: the descriptor-set path writes this buffer with
         *       VK_WHOLE_SIZE (legal there), while a HEAP range must carry a real size
         *       (VUID-VkDeviceAddressRangeKHR-address-11365), and the capacity is this module's to know.
         */
        [[nodiscard]] std::uint64_t instance_table_size(std::uint32_t frame_slot) const noexcept {
            return frame_slot < this->slots.size()
                       ? static_cast<std::uint64_t>(this->slots[frame_slot].capacity) * sizeof(instance_record)
                       : 0;
        }

        /** @brief the slot's instance table as a contract buffer, or nullptr before a build.
         *  @note Its device address is queried through the device_address ability. */
        [[nodiscard]] deren::promise::rhi::buffer const* instance_table_buffer(std::uint32_t frame_slot) const noexcept;

        /** @brief how many instances the slot's last build recorded */
        [[nodiscard]] std::uint32_t instance_count(std::uint32_t frame_slot) const noexcept {
            return frame_slot < this->slots.size() ? this->slots[frame_slot].count : 0;
        }

        /** @brief what the last recorded build cost (geometry_count is the instance count) */
        [[nodiscard]] build_stats const& last_stats() const noexcept {
            return this->stats;
        }
    };
} // namespace deren::engine::acceleration_structure
