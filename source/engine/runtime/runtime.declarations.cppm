// ============================================================================
// module: deren.engine.runtime:declarations  - the INTERFACE PARTITION of deren.engine.runtime
//
// Same shape as vulkan.core: the declarations live in a partition, the primary re-exports them, and
// the implementation partitions import THIS one (a partition does not see the primary interface, and
// imports are not transitive). `import deren.engine.runtime;` is unchanged for the app modules.
// ============================================================================
// ============================================================================
// module: deren.engine.runtime
// module version: 1.4.0  (independent of the app version in CMakeLists project(VERSION))
//
// 1.4.0: read-only render-feature status queries (requested and available) used by the managed
//        render_settings domain API.
//
// The renderer core: per-frame-slot frame facade (pace/record/submit phases,
// scene resources, parallel secondary-CB recording). It re-exports its peer
// modules deren.engine.scene_tree (scene storage + GPU primitives) and
// deren.engine.render_environment (per-worker draw state) - the frame draws through
// both, so they are versioned as ONE unit because they share the scene / draw
// interface and evolve together.
// Depends on deren.vulkan.core (GPU), deren.engine.math (IBL), deren.engine.shadow_fit (the
// cascade fit it gathers for and caches), the promise contract (the recording surface the read-back
// copy goes through) and utility, with the frame struct
// fills coming from vulkan.constant_init.
//
// evolve: bump MAJOR on breaking interface changes, MINOR on additive features,
//         PATCH on internal fixes - independently of the rest of the project.
// ============================================================================
module;
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

// THE GUI PLUGIN'S BOUNDARY (plan X2): the runtime creates a deren::gui::overlay, which lives in a
// deren_gui_<api>.dll the loader resolves by name. In the GLOBAL MODULE FRAGMENT because the header
// forward-declares GLFWwindow itself (the plugin's file records the clang refusal that punishes the
// other placement).

export module deren.engine.runtime:declarations;
export import deren.utility.shared;
export import deren.engine.resource_cluster;

export import deren.promise.gui;

import deren.engine.profiling;
import deren.engine.pass;             // the pass framework: the host the record step talks to, and the stage record step
import deren.engine.pass.taa;         // the second, and the first GRAPHICS one
import deren.engine.pass.scene;       // the third: the scene itself, whose work is DATA rather than a declaration
import deren.engine.pass.transparent; // the fourth: the blended geometry, over the shaded frame
// the Gaussian splat cloud's layer: the immutable asset, the sorted per-frame snapshot and the camera it
// projects through
import deren.engine.gaussian_splatting.raster;
import deren.engine.gaussian_splatting.gpu_frame;
import deren.engine.pass.character_forward;   // ... and the toon character stage, which re-shades the OPAQUE leaves over it
import deren.engine.pass.toon_screen_rim;     // ... and its second rim, a fullscreen additive contour from the depth
import deren.engine.pass.game_toon_depth_rim; // ... and the GAME chain's depth rim, A separate dedicated fullscreen contour
import deren.engine.pass.upscale;             // the resolve: the render chain's LDR image -> the presented swapchain
import deren.engine.pass.ray_traced_shadow; // the ninth, and the only pass that traces outside the chain: the ray-traced shadow
// ... and the ray-traced reflection, the second tracer and the one whose output the lighting composites
import deren.engine.pass.ray_traced_reflection;
import deren.engine.pass.reflection_denoise;    // ... and the AMD reflection denoiser's four compute stages
import deren.engine.pass.mask_bake;             // ... and the one-shot MASK bake, which is a JOB rather than a frame pass
import deren.engine.pass.compute_skin;          // ... and the compute-skinning job, which is a job for the same reason
import deren.engine.pass.subtilis_cut;          // ... and the GPU cut job, whose compute pass writes an item's run
import deren.engine.pass.geometry_buffer_debug; // the fifteenth: the G-buffer debug view
import deren.engine.pass.shadow;                // the sixteenth: the directional shadow map, one depth-only cascade per layer
import deren.engine.pass.cluster;
import deren.engine.pass.visibility_raster;  // the raster pass's frame: what the lane records through
import deren.engine.pass.visibility_resolve; // the resolve pass: the id's consumer in the graph
// HZB phase A2: the max pyramid's producer (created and destroyed by the runtime, see its member note)
import deren.engine.pass.hzb_build;
import deren.engine.pass.hzb_cull; // HZB phase B1: the pyramid's GPU consumer (created and destroyed by the runtime, same note)
import deren.engine.visibility.hzb; // the CPU reference + the phase-B scene gate/snapshot vocabulary
import deren.engine.subtilis;
import deren.engine.subtilis.dag_import;
import deren.engine.subtilis.upload;
import deren.engine.subtilis.cut;
import deren.engine.subtilis.dag_lod;
import deren.engine.visibility; // the visibility buffer's packed id and draw-item record
import deren.engine.texture_residency;
import deren.engine.pass.scene_constants;
import deren.engine.pass.scene_deformation;
import deren.engine.pass.scene_tables;
import deren.engine.pass.output_targets;
import deren.engine.pass.software_visibility;
import deren.engine.pass.software_merge;
import deren.engine.pass.chain;             // the chain container: where a run of passes and its ORDER live
import deren.engine.render_resource.shared; // the five samplers a pass's declaration chooses between
import deren.engine.frame_constants;        // one frame's shared constants, filled by the frame loop and read by passes
import deren.engine.shadow_fit;             // the cascade fit itself (pure CPU; the runtime gathers and caches)
// S2 BATCH 2: THIS RUNTIME NO LONGER IMPORTS deren.vulkan.readback. The screenshot's copy is recorded
// through the contract's recording surface and the bytes come out of the BACKEND's read-back slot, so
// the staging class that used to be constructed here (and the two record-time fields it fed) are gone.
// The module itself stays in the tree; it simply has no consumer left in the engine.
import deren.engine.acceleration_structure; // build_input_usage: the usage bits a structure build reads a buffer through
import deren.engine.ray_tracing; // THE STRUCTURE PHASE: the structures, the caster map and the copies (members of this class)
import deren.promise.rhi;        // the creation contract (create_info): the type the constructor below takes
import deren.engine.pipelines;   // pipeline_handle: the toon family builder answers it (abi 8)
export import deren.vstd;
// THE BACKEND MODULE IS GONE FROM THIS FILE, AND THAT IS THE WHOLE POINT OF THE DYNAMIC RUNTIME
// (③-D/E step 2): the legacy `:declarations` re-exported `deren.vulkan.core` because the class stored a
// `std::shared_ptr<core>` and read ~28 of the backend's facts. This file stores the CONTRACT's
// `rhi::api_core` instead, so the import is not needed - and with it gone the import meter loses one of
// its two remaining engine-side sites. What the legacy file got THROUGH that import and still needs here
// is imported directly: the slot grid and the render-chain formats (`deren.engine.render_layout`, a
// module BOTH halves compile).
import deren.engine.render_layout; // the slot grid, its offset helper and the render chain's formats
export import deren.engine.filters;
export import deren.engine.scene_tree;         // scene storage + the abstract leaf interface (pure CPU)
export import deren.engine.primitive;          // the GPU primitives + material/UBO records (peer module)
export import deren.engine.render_environment; // per-worker draw state (peer module)
import deren.utility;
// (deren.vulkan.graphical_user_interface IS NOT IMPORTED HERE ANY MORE: that module lives in
//  deren_gui_vulkan.dll since plan X2, and this file declares the BOUNDARY type + whose loader brings it up.)
// export import deren.vulkan.graphical_user_interface; // optional debug overlay (gui_content): exported so callers can manage
// panels/widgets via debug_gui()

// THE CONTRACT, UNDER THE SHORT NAME EVERY SITE BELOW USES. The module `deren.promise.rhi` declares
// `deren::promise::rhi`, and every member this file converted to a contract handle (the buffers wrapped in
// `unique_object`) names it - so the alias is here rather than repeated per member.
namespace rhi = deren::promise::rhi;

/**
 * @file runtime.cppm
 * @defgroup runtime Runtime Facade
 * @brief THE ENGINE'S RUNTIME: the renderer built ON the RHI contract, with the backend behind it loaded
 *        as a DLL BY NAME - it is not a Vulkan library's runtime, and nothing in this layer's identity
 *        depends on which graphics API the backend speaks.
 *
 * WHY THE GROUP IS NAMED `runtime` AND NOT AFTER AN API: the backend is a `deren_vulkan.dll` whose ONE
 * export (`deren_make_api_core`) the APPLICATION resolves at run time through
 * `deren.engine.backend_loader`; this layer stores the resulting `rhi::shared_object<rhi::api_core>` and
 * speaks only the contract's virtuals. A second backend for another API would change the DLL and nothing
 * here, which is exactly what the boundary work buys - so the group name says what the layer IS.
 *
 * THE NAME IS A DOCUMENTATION GROUP, NOT A MODULE NAME: the module stays `deren.engine.runtime` (the
 * module-name rule is settled and a module rename is out of scope). And the VULKAN FACTS this layer
 * does name stay Vulkan's - the windowing entry points such as `vkCreateWin32SurfaceKHR`, the
 * `rhi::image_format`/heap semantics behind the contract's spellings. Those say WHAT A NATIVE FACT OR ENTRY POINT IS; what
 * changed here is only what says what the LAYER is.
 * @note
 *      - use operator-> to access the application's filtered view of the device root; since S2's shared
 *        filter batch that view forwards ONE call (wait_idle) - the ten accessors it used to carry had no
 *        consumer (see filters.cppm's measured note)
 *      - the device root's lifetime is tied to the runtime, and the root arrives ACQUIRED: this layer
 *        loads nothing (see deren.engine.backend_loader)
 */
namespace deren::engine {
    /**
     * @brief THE G-BUFFER PASS'S COLOUR-ATTACHMENT COUNT: the three stored surface targets plus the
     *        motion-vector target and the scene-colour target (③-D/E step 2).
     *
     * THE BACKEND USED TO EXPORT THIS NAME, and this is the ENGINE's spelling of the same value: the
     * backend's constant was `gbuffer_target_count + 2` beside its alias of the shared count, and the
     * count itself now lives in `deren.engine.render_layout` - so this is the SAME expression over the
     * SAME shared constant rather than a copied number, which is what keeps the two halves in step for
     * free. The `+2` is velocity and scene colour, the two attachments the pass writes beside the three
     * surface targets (and the reason the frame's G-buffer declaration is four attachments wide plus the
     * depth).
     */
    inline constexpr std::uint32_t gbuffer_pass_attachment_count = deren::engine::render_layout::gbuffer_target_count + 2u;

    /**
     * @brief THE ONE DERIVATION OF EVERY BACKEND FACT THIS RUNTIME READS (③-D/E step 2), so that no
     *        call site reaches a backend member and no fact is derived twice.
     *
     * WHY A NAMESPACE OF FREE FUNCTIONS RATHER THAN A SET OF INLINE MEMBER ACCESSORS: each of these asks a
     * CONTRACT ability (`device_capabilities` or the shared main context) and converts its portable answer
     * into the value this renderer needs. A member accessor would be exactly as good and would also be one
     * place - but several of these are needed by code that runs BEFORE (or without) a `runtime` object
     * (the probes' file-local helpers), and the declarations file is the one partition every other
     * partition already imports. NO NATIVE HANDLE IS ASKED FOR HERE ANY MORE (abi 39-43): the escape is
     * gone, and the engine records through the contract.
     *
     * WHY THE DEFINITIONS LIVE ELSEWHERE (`:constructor`, and `graphics_queue_family_of` in
     * `runtime.cpp`): the same measured reason the `contract_*` helpers above state - a definition in
     * THIS partition would let a call site inline the concrete backend's `query_extension` and emit a
     * backend symbol into the engine half, which is what the boundary meter counts.
     *
     * ONE MIRRORED CONSTANT REMAINS, and it is named so a reader cannot mistake it for a shared one: the
     * backend's `gpu_timing_mark_capacity` (32) lives in `deren.vulkan.core`, which this half may not
     * import, while the ENGINE sizes its per-frame mark table by it - so a mismatch would be a silent
     * overrun rather than an error, and it carries the number AND its origin here.
     *
     * `scene_texture_capacity` IS NO LONGER A MIRRORED NUMBER: it is the grid's texture run
     * (`deren.engine.render_layout`, which BOTH halves compile), so this half aliases the same derivation
     * the backend does instead of repeating a literal. That is what let the run grow from 512 to 1024
     * slots without a second place to keep in step.
     */
    namespace runtime_detail {
        /// the timestamp pool's per-frame mark capacity, mirroring `deren::engine::gpu_timing_mark_capacity`
        /// (core.declarations.cppm:210) - the ENGINE's per-frame mark table is sized by it
        inline constexpr std::uint32_t gpu_timing_mark_capacity = 32;
        /// the bindless texture array's capacity, DERIVED from the shared slot grid
        /// (`deren.engine.render_layout::scene_texture_capacity`: the run between `heap_slots::textures`
        /// and `heap_slots::materials`) - the engine's texture-view table refuses past it, and the
        /// backend's `core::scene_texture_capacity` aliases the same derivation
        inline constexpr std::uint32_t scene_texture_capacity = deren::engine::render_layout::scene_texture_capacity;

        /**
         * @brief THE GRAPHICS QUEUE'S FAMILY, derived at runtime because the contract has no accessor for
         *        it and adding one would renumber the ABI for a fact the escape already implies.
         *
         * THE DERIVATION IS EXACT BY CONSTRUCTION, and this is the argument: the backend takes the FIRST
         * family with `VK_QUEUE_GRAPHICS_BIT` (`init_utils.cppm:1148`) and obtains its queue with queue
         * index 0 (`:1125`) - so `vkGetDeviceQueue(device, family, 0)` answers the escape's queue
         * handle for that family and for no other. Walking the families and comparing the returned handle
         * against `escape().native_queue()` therefore finds the one the backend used, without naming a
         * family index anywhere. READ-ONLY: the call has no side effects on a created device.
         *
         * IT IS COMPUTED ONCE at construction and cached in the member that calls this - the walk is a
         * `vkGetPhysicalDeviceQueueFamilyProperties` enumeration plus one `vkGetDeviceQueue` per family,
         * and it belongs to startup, not to a probe. FAILURE PANICS rather than answering 0: a device
         * whose graphics queue cannot be found through its handle is a broken invariant, and a silent
         * 0 would create the probes' command pools on the wrong family.
         */
        [[nodiscard]] std::uint32_t graphics_queue_family_of(rhi::api_core& face) noexcept;

        /// THE CONSUMPTION-SIDE HANDSHAKE, as a NAMED function (batch ⑥, abi 19): compare the object's
        /// `api_version()` against the number THIS image compiled, and PANIC naming both numbers when they
        /// disagree. `runtime`'s constructor calls it as its first act (through `require_core`), and it is
        /// exported so the engine-side injection test can drive BOTH outcomes: the agreeing one in-process,
        /// and the refusal in a child process (a panic cannot be observed from inside the process it kills).
        /// @param core the root to check; never null (the caller checks that first, also fatally)
        export void verify_contract_version(rhi::api_core const& core) noexcept;
        /// THE STAGE BLOCK'S LIMIT (one integer, not a whole `VkPhysicalDeviceProperties`): the engine used to
        /// fetch the device's property struct - per call site - to read only this field out of it.
        [[nodiscard]] std::uint32_t max_push_constants_of(rhi::api_core& face) noexcept;
        [[nodiscard]] deren::promise::rhi::shader_binding_table_properties
        ray_tracing_properties_of(rhi::api_core& face) noexcept;
        [[nodiscard]] bool ray_query_available_of(rhi::api_core& face) noexcept;
        [[nodiscard]] bool mesh_shader_available_of(rhi::api_core& face) noexcept;
    } // namespace runtime_detail

    /**
     * @ingroup runtime
     * @brief orbit camera state, updated by the mouse callbacks registered in the runtime constructor
     *        (the arrow keys pan it too - see runtime::poll_events and orbit_camera_pan_delta)
     */
    export struct orbit_camera {
        double last_x = 0.0;
        double last_y = 0.0;
        bool dragging = false;
        float yaw = 0.0f;
        // level view: the skybox horizon (the direction parallel to the ground plane) then sits
        // exactly at the screen center, where the primitive is framed against it
        float pitch = 0.0f;
        float distance = 2.2f;
        float vertical_fov_degrees = 45.0f;
        // point the camera looks at and orbits around (default origin; main may sink it
        // together with the scene so the camera follows the primitive)
        glm::vec3 target = glm::vec3(0.0f);
        // the clock reading of the last arrow-key pan (glfwGetTime seconds; 0 = never sampled). The pan
        // is speed x elapsed time, so it needs a previous reading; keeping it HERE rather than in a local
        // is what makes the step independent of the frame rate.
        double last_pan_time = 0.0;
    };

    /**
     * @ingroup runtime
     * @brief outcome of one frame step or of a whole frame (the frame phases); the caller reacts to it
     * @note shared by the split frame steps: each step returns proceed when it succeeded and the
     *       caller may continue to the next step (for the frame path that means a frame was
     *       recorded, submitted and presented). Failures are granular per stage so a caller can
     *       tell WHERE the frame broke (acquire / command-buffer recording / submit / present).
     */
    export enum class frame_status {
        proceed, // step succeeded / a frame was presented; caller continues
        skipped, // not renderable this iteration (window minimized / swapchain recreated); caller yields and retries
        closed,  // the window was closed (ESC or the native close button); caller exits the loop
        // stage-specific failures: a fatal Vulkan error at that point; caller exits the loop
        acquire_failed,         // vkAcquireNextImageKHR failed (other than out-of-date)
        begin_recording_failed, // vkBeginCommandBuffer failed
        recording_failed,       // a pass of the frame's lane graph failed to record (see record_graph)
        end_recording_failed,   // vkEndCommandBuffer failed
        submit_failed,          // vkQueueSubmit failed
        present_failed,         // vkQueuePresentKHR failed (other than out-of-date / suboptimal)
    };

    /**
     * @ingroup runtime
     * @brief true for any stage-specific failure (not proceed / skipped / closed)
     */
    export [[nodiscard]] constexpr bool is_failure(frame_status const status) noexcept {
        return status != frame_status::proceed && status != frame_status::skipped && status != frame_status::closed;
    }

    /**
     * @ingroup runtime
     * @brief named tiers for tasks submitted to the runtime's shared task pool (run_tasks).
     *
     * Each enumerator names one frame-time parallel stage of the runtime; it maps onto the
     * underlying pool's integer priority (higher numeric values run earlier) and is ALSO that
     * stage's wait group, so distinct stages never block on each other's tasks. Values follow
     * frame causality: the stage that PRODUCES data (animation sampling) carries the higher
     * value so it runs first, the stage that CONSUMES it (command recording / rendering) the
     * lower one - "prepare the data, then render". Add an enumerator per future stage instead
     * of passing magic ints at call sites (slot new stages in by execution order; renumbering
     * is free, these values are compile-time only).
     */
    export enum class task_priority : std::int32_t {
        animation = 1, // runs first: per-source animation sampling fan-out (animation::controller::update)
        recording = 0, // runs after the data is ready: pass/secondary command-buffer recording (record_main_drawcalls)
        // future frame-time stages (culling, skin upload, ...) slot in between by execution order
    };

    /**
     * @ingroup runtime
     * @brief the engine's runtime facade: the renderer built ON the contract, from a device root the
     *        APPLICATION acquired (`deren.engine.backend_loader::load_api_core`) and handed over
     * @note
     *      - use operator-> to access the application's filtered view of the device root (see its note
     *        on why that view is one call wide now)
     *      - construction takes that root plus the contract's `create_info`, and REFUSES an empty one or
     *        an object whose `api_version()` disagrees with `rhi::abi_version` (both are panics: see
     *        runtime.constructor.cppm). There is no default constructor any more - a runtime without a
     *        device root cannot be represented, which is the point of the split.
     *      - the orbit-camera callbacks are registered on the caller's window when one was handed over
     *        (`create_info::native_window`), and on the backend's window otherwise
     */
    /// A Vulkan format the engine still records (a slot table, a probe's choice) in the contract's
    /// spelling. `unknown` for anything the contract does not name - create_image refuses those.
    // 独立定义在 constructor 分区，避免调用点优化成具体 core 的 query_extension 符号。
    [[nodiscard]] bool contract_descriptor_ready(rhi::api_core& face) noexcept;
    [[nodiscard]] bool contract_write_descriptor_image(rhi::api_core& face, std::uint32_t slot, rhi::image const& resource,
                                                       rhi::image_view_desc const& view, rhi::descriptor_type type) noexcept;
    [[nodiscard]] bool contract_write_descriptor_buffer(rhi::api_core& face, std::uint32_t slot, rhi::buffer const& resource,
                                                        std::uint64_t size, rhi::descriptor_type type) noexcept;
    [[nodiscard]] bool contract_write_descriptor_structure(rhi::api_core& face, std::uint32_t slot,
                                                           rhi::acceleration_structure const& resource) noexcept;
    void contract_record_descriptor_bind(rhi::api_core& face, rhi::command_recorder& commands) noexcept;

    // (THE `contract_image_extent` HELPER IS GONE - plan X5 B3.2. It existed because the pass layer used
    //  `rhi::image_extent` while the engine spelled its sizes differently, so it was "the ONE place the two
    //  spellings meet". There is one spelling now, and a conversion from a type to itself is only noise.)

    export class runtime {
        /**
         * THE DEVICE ROOT, and the reason it is a `shared_ptr`: the core is the one object every other device
         * resource depends on, so its lifetime is the frame's OUTERMOST fact. A caller may hand in a finished one
         * (see the constructor that takes a `rhi::shared_object<rhi::api_core>`), which is what lets two callers - a second
         * viewport, an editor, a test host - share one device without an artificial "who releases first" order.
         *
         * DECLARED FIRST so it is released LAST: every member below (the pipelines a pass has not taken over,
         * the descriptor families, the readback staging buffer, the filter view) is destroyed while this
         * shared handle still keeps the device valid. The destructor used to spell that ordering out by hand; the
         * shared count states it instead, and the device may now outlive this runtime when the caller
         * kept its own copy - which is the point of sharing it.
         */
        rhi::shared_object<rhi::api_core> core_lifetime;
        /// the alias every method and member keeps using: it IS `*core_lifetime`, and adds no separate count
        rhi::api_core& core_face;

        /**
         * THE CREATION STRUCTURE THIS RUNTIME WAS BUILT FROM, kept because TWO of its fields are the
         * engine's rendering decisions rather than the backend's facts (③-D/E step 2).
         *
         * The contract's `create_info` is the ONE creation descriptor - there is no backend-side twin -
         * so the structure the C entry was handed is also the structure the engine has to read its
         * window and render scale from. Both are facts the LEGACY runtime read off the backend's
         * `core` (`core::window`, `core::render_scale`); here they come from the descriptor the caller
         * filled, which is the same value by construction (the backend copies from it) and needs no
         * query.
         */
        rhi::create_info create_options = {};
        /**
         * THE PRESENTATION IMAGE'S FORMAT, in the backend's spelling, read ONCE at construction
         * (③-D/E step 2).
         *
         * WHY IT IS CACHED rather than asked where it is used: it is a SESSION-STABLE fact, and the two
         * sites that need it - `make_pipeline` for the named geometry pipelines and `make_pass_context`
         * for the passes that render into the presentation image - run BEFORE any frame exists, so the
         * contract's image-based format query cannot answer them. The main context the backend creates
         * `color_format` (abi 39; the `vulkan_escape::native_swapchain_image_format()` accessor that used to
         * answer it was deleted in abi 40) is what this member is read from. It is also what the backend's
         * the `render_extent` path was created with.
         */
        rhi::image_format swap_chain_image_format = rhi::image_format::unknown;
        /// whether this DEVICE has ray queries - the runtime's cache of
        /// `runtime_detail::ray_query_available_of()`, asked once at construction. The legacy runtime read
        /// `core::ray_query_available`; a device fact does not change while the device lives, so this is
        /// the same value and one query instead of five.
        bool ray_query_available = false;
        /// whether this DEVICE can run mesh pipelines - the same cache for
        /// `runtime_detail::mesh_shader_available_of()` (legacy: `core::mesh_shader_available`)
        bool mesh_shader_available = false;
        /**
         * THE GRAPHICS QUEUE'S FAMILY, CACHED (see `runtime_detail::graphics_queue_family_of()`): the
         * probes build one-shot command pools outside the frame ring, and the pool's
         * `queueFamilyIndex` must be the family the backend's queue belongs to. Computed ONCE at
         * construction - a failure there panics, so this member is never a wrong 0.
         */
        std::uint32_t graphics_queue_family_index = 0;
        /**
         * `PFN_vkCmdDrawMeshTasksEXT mesh_dispatch` AND ITS INDIRECT FORM STOOD HERE, and the paragraph that
         * justified them is worth keeping as the record of a claim that did not survive measurement.
         *
         * THEY WERE RESOLVED HERE because the contract's `mesh_shader` ability was said to carry only
         * `dispatch_mesh(command_buffer&, ...)`, which records into a contract list, "and these two call sites
         * record into a RAW `VkCommandBuffer`". BOTH HALVES OF THAT ARE NOW FALSE, and neither was checked at the
         * time: the mesh path is recorded through the SAME contract `command_buffer` every other draw uses
         * (`io.list->draw_mesh_tasks(...)` - the probes do exactly that, and the pass framework hands the
         * verb the frame's referenced buffer), and the BACKEND had resolved the same two entry points at
         * its startup to serve the contract verbs `draw_mesh_tasks()` and `draw_mesh_tasks_indirect()`.
         * So the engine's pair was a second resolution of one entry point, referenced by the raw handle the
         * call referenced back - which is the shape this whole effort exists to remove. See
         * `runtime::draw_mesh_tasks` for what replaced them.
         */

    public:
        /// THE CONTRACT FACE of the backend this runtime drives (§18's rule: the factories and the
        /// frame calls go through THIS, never through the concrete class - a call through the
        /// interface emits no backend symbol, which is what makes the flip a load-line change
        /// instead of a rewrite).
        ///
        /// PUBLIC, like the scaffolding's accessor (③-D/E step 2): the dynamic tree's scaffold test
        /// (`source/tests/test_runtime_dyn.cpp`) asks the runtime it constructed for the face and the escape, and
        /// exercises the two through the CONTRACT - which is the only thing a test of "this runtime
        /// reached the device without naming the backend" can do. Nothing else calls them from outside
        /// the class, and no call site inside loses an access level because of this.
        [[nodiscard]] rhi::api_core& rhi_face() const noexcept;

        using output_overlay_recorder = rhi::mergeable_command_buffer_ref (*)(void*, rhi::command_buffer_begin_info const&);
        void set_output_overlay(void* context, output_overlay_recorder record) noexcept {
            this->output_overlay_context = context;
            this->output_overlay_record = record;
        }
        /// @brief the display-encoded LDR image the frame's post chain wrote, for an overlay that wants to
        ///        show the 3D scene inside its own document (an editor viewport, not a second window).
        ///
        /// THE COMPOSITE WRITES THAT IMAGE ONLY WHEN A RESOLVE FINISHES THE FRAME - see `post_fxaa_active()`
        /// and `post_upscale_active()`. On every other frame the displayed pixels live in the swapchain image
        /// and `image` answers empty, which is the honest answer rather than a stale frame: the overlay then
        /// has nothing to sample and draws nothing for the request.
        /// The handle keeps the image alive, so a caller may hold it for the frame it was made in.
        struct scene_color_target {
            rhi::shared_object<rhi::image> image;
            rhi::image_extent extent{};
            rhi::image_format format = rhi::image_format::unknown;
        };
        [[nodiscard]] scene_color_target current_scene_color() const noexcept;
        void require_scene_color(bool enabled) noexcept {
            this->scene_color_required = enabled;
        }
        /// THE DEVICE ROOT behind `rhi_face()`, for A separate caller that prepares device state OUTSIDE the frame
        /// graph (the Gaussian probe): the returned handle keeps this runtime's device valid underneath it.
        [[nodiscard]] rhi::shared_object<rhi::api_core> device_root() const noexcept {
            return this->core_lifetime;
        }
        [[nodiscard]] std::shared_ptr<resource_cluster> create_resource_cluster(std::string_view name = {}) const {
            return resource_cluster::create(this->core_lifetime, name);
        }
        /// Call after successful pace_and_acquire and before submit. Single frame-thread writer.
        [[nodiscard]] rhi::error add_resource_cluster_for_frame(std::shared_ptr<resource_cluster const> cluster) {
            if (!this->cluster_window_open) {
                return rhi::error::not_ready;
            }
            if (!cluster || cluster->device() != this->core_lifetime.get()) {
                return rhi::error::invalid_argument;
            }
            auto& slot_clusters = this->frame_resource_clusters[this->cluster_attachment_slot];
            if (std::ranges::find(slot_clusters, cluster) == slot_clusters.end()) {
                slot_clusters.push_back(std::move(cluster));
            }
            return rhi::error::ok;
        }

        [[nodiscard]] std::expected<std::shared_ptr<gaussian_splatting::raster_asset const>,
                                    gaussian_splatting::foundation_error>
        create_gaussian_asset(deren::gaussian::asset input, gaussian_splatting::foundation_limits const& limits = {}) const {
            return gaussian_splatting::make_raster_asset(this->rhi_face(), std::move(input), limits, this->core_lifetime);
        }
        /// the escape the transitional raw sites reach through (`native_image` and friends, abi 7).
        /// whether this runtime has a device root at all. A refused factory PANICS in the constructor
        /// rather than answering false here, so this is for diagnostics - the scaffold test asserts the
        /// object it just built is real - not for error handling.
        [[nodiscard]] bool valid() const noexcept {
            return static_cast<bool>(this->core_lifetime);
        }

    private:
        /// THE TOON FAMILY'S SHARED RECIPE (abi 8): one HDR colour target, the depth ROLE, the depth
        /// TEST with per-draw write, the caller's blend mode and compare - formerly three near-equal
        /// core members (character-forward / overlay / outline), now one contract-face builder here.
        [[nodiscard]] std::expected<pipelines::pipeline_handle, deren::utility::vessel::string>
        build_toon_family_pipeline(std::span<std::uint8_t const> first_stage_code, std::span<std::uint8_t const> fragment_code,
                                   rhi::blend_mode mode, rhi::depth_compare compare, char const* what) const;

        /**
         * @ingroup runtime
         * @brief the CPU frame phases that are measured per frame (see cpu_timing_summary)
         *
         * Above a few hundred fps the frame stops being GPU-bound: measured on the RTX 4060 at
         * 960x720, cutting the GPU frame from 0.52 to 0.41 ms raised fps by 74% while cutting it
         * further to 0.38 ms changed nothing, and halving the shadow map (which halves the shadow
         * pass rasterization) changed neither - so what is left is CPU-side recording,
         * synchronization and presentation. These phases say which: `pace` is the wait for the frame
         * slot, i.e. where GPU/present backpressure surfaces.
         */
        // `cluster` and `shadow` are SUB-measurements of `scene` (which spans the whole
        // record_main_drawcalls() call). The shadow pass records one secondary + one rendering
        // instance + one barrier PER CASCADE on the primary thread, which makes it the first suspect
        // for the scene phase's ~1.3 ms, so it is reported separately - and, being inside `scene`, it
        // is NOT added to the total again.

        // set while the window is iconified; the restore transition recreates the swapchain
        bool was_minimized = false;

        // ---- shared scene resources (the heap's per-frame-slot slots; see core::heap_slots) ----
        //
        // Legacy buffers below are contract `unique_object`s, while migrated buffers reference a chain snapshot.
        // For the legacy buffers, release order is the one fact
        // THIS SECTION RELIES ON: a manager's destructor calls `buffer::release()`, which runs INSIDE the
        // backend and may decrement the allocator's reference count - so the core the allocator belongs to
        // has to outlive every one of them. It does, and the guarantee is the DECLARATION ORDER that was
        // already here: `core_lifetime` is declared first (see its note), members destruct in reverse, and
        // every manager below is therefore released while the device root still keeps the device valid. Nothing in
        // the destructor body frees a buffer, so there is no second, hand-written order to keep in step.
        //
        // camera UBO: per-slot buffers the snapshot names; the snapshot keeps the device and generation they
        // came from valid.
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> camera_buffers = {};
        render_resource::instances::resource_snapshot camera_resource_view;
        // texture registry: flat entries of the set 0 binding 1 array (raw handles); the
        // images / views they name live in the vectors below as CONTRACT handles (abi 7's image face) - their
        // release() runs inside the backend when the runtime goes away. texture_slot_cache
        // deduplicates uploads by CONTENT (xxh3 of the decoded bytes + format + dimensions): several
        // materials sharing one glTF image (same decoded pixels, different byte copies) all point at
        // the same array slot instead of uploading a copy per material - the loader hands each
        // material its byte copy, so a pointer key would never match.
        //
        // `texture_array_views` (a parallel deren::utility::vessel::vector<VkImageView>) STOOD HERE AND IS GONE: nothing ever
        // read an element of it - every use was `.size()`, which is `scene_texture_views.size()` - and its two pushes were the
        // only `native_image_view` reads in the file. A contract handle that is only ever counted is a native cache nobody
        // needed; the contract views beside it are what every consumer takes.
        deren::utility::vessel::vector<rhi::shared_object<rhi::image_view>> scene_texture_views = {};
        deren::utility::vessel::vector<rhi::shared_object<rhi::image>> scene_textures = {};
        struct streamed_texture {
            rhi::shared_object<rhi::lazy_image> image;
            std::uint64_t bytes = 0;
            bool pinned = false, published = false;
            rhi::shared_object<rhi::image> fallback, high;
            rhi::lazy_data source;
            rhi::image_desc description{};
            std::future<rhi::shared_object<rhi::image>> upload;
            std::uint64_t last_used = 0;
            std::uint64_t resident_bytes = 0, upload_bytes = 0, fallback_bytes = 0;
            std::uint32_t resident_mip = 0, fallback_mip = 0, upload_mip = 0;
            bool failed = false;
        };
        deren::utility::vessel::vector<streamed_texture> streamed_textures;
        texture_residency::material_textures material_texture_edges;
        texture_residency::control texture_streaming;
        std::uint64_t texture_residency_updates = 0;
        rhi::unique_object<rhi::pipeline> visibility_feedback_pipeline;
        rhi::shared_object<rhi::buffer> visibility_feedback_buffer;
        rhi::unique_object<rhi::buffer> visibility_feedback_readback;
        bool progressive_textures = false, progressive_mips = false;
        std::uint64_t progressive_budget = 512ull * 1024 * 1024, progressive_upload_budget = 128ull * 1024 * 1024;
        std::size_t progressive_max_jobs = 2;
        std::array<rhi::shared_object<rhi::buffer>, 2> texture_feedback_slots;
        std::array<rhi::shared_object<rhi::buffer>, 2> mip_feedback_slots;
        std::array<rhi::shared_object<rhi::buffer>, 2> texture_feedback_readback_slots, mip_feedback_readback_slots;
        rhi::shared_object<rhi::buffer> feedback_zero_source;
        std::array<bool, 2> texture_feedback_pending{};
        std::array<deren::utility::vessel::vector<rhi::shared_object<rhi::image>>, 2> texture_bank_images;
        std::array<deren::utility::vessel::vector<std::uint64_t>, 2> texture_bank_bytes;
        texture_residency::feedback progressive_feedback{};
        std::unique_ptr<texture_residency::mip_feedback> progressive_mip_feedback =
            std::make_unique<texture_residency::mip_feedback>();
        std::ofstream progressive_trace;
        [[nodiscard]] rhi::error update_progressive_textures(bool all);
        [[nodiscard]] rhi::error publish_texture_bank();
        [[nodiscard]] rhi::error prepare_texture_feedback();
        [[nodiscard]] rhi::error record_texture_feedback(rhi::command_buffer&);
        [[nodiscard]] rhi::error update_texture_residency(bool all);

        rhi::shared_object<rhi::image> probe_image;
        rhi::shared_object<rhi::image_view> probe_view;
        std::uint32_t white_texture_index = 0;
        deren::utility::vessel::array<std::optional<bool>, 3> compressed_sampled_available = {};
        std::uint64_t compressed_texture_count = 0, compressed_source_bytes = 0, compressed_payload_bytes = 0;
        deren::utility::vessel::map<
            std::tuple<deren::utility::xxh3_digest, rhi::image_format, std::uint32_t, std::uint32_t, std::uint32_t>,
            std::uint32_t>
            texture_slot_cache = {}; // digest (data_block<16>), format, width, height, mip_levels
        // scene-wide IBL (bindings 2-4): prefiltered env / irradiance / BRDF LUT, uploaded once
        deren::utility::vessel::vector<rhi::shared_object<rhi::image_view>> ibl_views = {};
        deren::utility::vessel::vector<rhi::shared_object<rhi::image>> ibl_images = {};
        /**
         * THE CUSTOM ENVIRONMENT SLOTS' IMAGES (1..15): one env + irradiance pair each, stored here for the
         * same reason slot 0's are - the heap stores a DESCRIPTOR, and an image the host lets go of leaves that
         * descriptor pointing at freed memory. `set_ibl(slot, ...)` replaces one slot's pair atomically.
         */
        struct custom_ibl_slot {
            deren::utility::vessel::vector<rhi::shared_object<rhi::image>> images = {};
            deren::utility::vessel::vector<rhi::shared_object<rhi::image_view>> views = {};
        };
        deren::utility::vessel::array<custom_ibl_slot, deren::engine::render_layout::heap_environment_capacity - 1u>
            custom_ibl_slots = {};
        // THE ARTICLE'S POST LUT (`ZmdLutPost.shader`'s `_LutTex`) IS its IMAGE, stored here for the same
        // reason the IBL's three are: the heap stores a DESCRIPTOR, and an image the host lets go of leaves that
        // descriptor pointing at nothing. Uploaded once by `set_post_lut`, which the application calls with a baked
        // neutral cube.
        rhi::shared_object<rhi::image> post_lut_image = {};
        rhi::shared_object<rhi::image_view> post_lut_view = {};
        // THE GOO REFERENCE'S PRE-INTEGRATED FGD LUT (`PreIntegratedFGD_GGXDisneyDiffuse.png`) IS THE SAME KIND OF
        // RESOURCE FOR THE SAME REASON: the heap stores a DESCRIPTOR, so an image the host lets go of leaves that
        // descriptor pointing at nothing. Uploaded ONCE by `set_goo_fgd_lut`, by the application, from the
        // reference's 64x64 PNG - and it is the STEP-5 spec's architecture ruling that it is a shared global
        // image rather than a per-material lane (§3.4).
        //
        // ITS FORMAT IS `rhi::image_format::rgba8_unorm` AND THAT IS A CORRECTNESS REQUIREMENT RATHER THAN A DEFAULT:
        // the reference's image data-block is `colorspace = 'Non-Color'`, i.e. Blender does NOT linearize it, so
        // the node graph reads the texel's BYTES as the value. An `_SRGB` upload would decode every channel once
        // and move all three outputs of the group (spec §3.1 item 1).
        rhi::shared_object<rhi::image> goo_fgd_image = {};
        rhi::shared_object<rhi::image_view> goo_fgd_view = {};
        rhi::shared_object<rhi::sampler> env_sampler = {};
        // ---- THE RENDERER'S SAMPLER SET (③-D/E item C, abi 16) ----------------------------------
        // These six used to be the DEVICE ROOT's (`core::create_samplers`), and the engine read them by
        // dereferencing the backend's handles - the last thing that kept `vk_sampler::operator*` on the
        // boundary's whitelist. They are the RENDERER's samplers: a sampler has no per-frame state and belongs
        // to no single pass, but which filter a stored surface is read with IS a renderer-level choice
        // (NEAREST for the G-buffer's surface and the composite's depth tap, a comparison for the cascaded
        // shadow map), so the engine creates them through the contract's `create_sampler()` and
        // hands RHI sampler pointers to passes through `shared_samplers()`.
        //
        // THE BACKEND KEEPS its SIX CREATE INFOS for the sampler HEAP: a heap sampler is created by the
        // driver FROM a create info (VK_EXT_descriptor_heap), so the heap's six were never these objects.
        rhi::shared_object<rhi::sampler> texture_sampler = {};
        rhi::shared_object<rhi::sampler> gbuffer_sampler = {};
        rhi::shared_object<rhi::sampler> taa_sampler = {};
        rhi::shared_object<rhi::sampler> post_sampler = {};
        rhi::shared_object<rhi::sampler> post_nearest_sampler = {};
        rhi::shared_object<rhi::sampler> shadow_sampler = {};
        // GPU material table (set 0 binding 5): one material_record per entry (texture indices +
        // factors + flags); primitives only push their material_index. Host-visible, written at
        // registration, read-only for the GPU.
        render_resource::instances::view<rhi::buffer> material_buffer = {};
        void* material_mapped = nullptr;
        // THE TOON LANES BESIDE THE RECORD: ONE `uvec4` PER MATERIAL (x = `_SDFLightmap`, y =
        // `_MetallicGlossMap`, z and w reserved), and A separate buffer because the material record cannot
        // carry a fifth lane - it is inline in the per-draw push block (see
        // deren::engine::render_layout::heap_slots::toon_lanes). Host-visible and written once at import, exactly like the
        // table above and for the same reason.
        render_resource::instances::view<rhi::buffer> toon_lane_buffer = {};
        void* toon_lane_mapped = nullptr;
        // THE TOON LIGHT RIG: one block for the whole run (see deren::engine::render_layout::heap_slots::toon_rig), written by
        // `set_toon_rig` - which the application calls from its config, before the first frame. Host-visible and
        // never rewritten by the frame path, exactly like the lane table above.
        render_resource::instances::view<rhi::buffer> toon_rig_buffer = {};
        void* toon_rig_mapped = nullptr;
        // THE MATERIAL COLOURS (see `deren::engine::render_layout::heap_slots::toon_colours`): one `vec4` per lane per
        // material, filled from the sidecar at registration and never rewritten afterwards - the same once-written contract the
        // two tables above follow.
        render_resource::instances::view<rhi::buffer> toon_colour_buffer = {};
        void* toon_colour_mapped = nullptr;
        std::uint32_t material_count = 0;
        // content-addressed material dedup + overflow fallback (see register_material):
        // material_slot_cache keys the full material_record bytes (texture indices + factors +
        // flags) as a byte-exact data_block<sizeof(material_record)>, so N primitives sharing
        // one glTF material register ONE record instead of N identical appends (an unordered
        // key: data_block's FNV-1a hasher + byte-equality); when the table really fills up,
        // later registrations degrade to the reserved default material at index 0 (registered
        // in init_scene_resources) with a one-time log instead of a hard panic.
        //
        // THE KEY CARRIES THE LANE BLOCK PAST THE RECORD, and it has to: those lanes live OUTSIDE the record
        // (see deren::engine::render_layout::heap_slots::toon_lanes for why), so a key built from the record alone cannot tell
        // two materials apart when they differ ONLY in their SDF or metallic/gloss map - the second would take the dedup early
        // return, never write its lanes, and that material would silently lose the feature. See register_material.
        //
        // ... AND IT CARRIES THE COLOUR LANES FOR EXACTLY THE SAME REASON, one table further along: those six
        // `vec4`s live outside the record too (see deren::engine::render_layout::heap_slots::toon_colours), and the write that
        // fills them sits AFTER this map's early return. A key without them made the write unreachable for the second of two
        // record-identical materials, so that material read the FIRST registrant's six lanes - which is not a missing feature
        // but a WRONG VALUE, and it now governs `_Specular` (lane 4), `_ParallaxScale` (lane 5) and `_OutlineWidth` (lane 3's
        // `.w`). MEASURED WITH AN ASSET PROBE rather than argued: a mesh-less copy of `M_actor_chen_hair_01` stating `_Specular
        // = 0.0` was registered one node earlier than the hair itself, the hair took this early return, and the render came out
        // BYTE-FOR-BYTE identical to an asset whose hair states 0.0 - see `remaining_port_spec.md`'s "材质去重键补上 colour
        // lanes" section.
        //
        // THE THIRD TERM IS SPELLED IN TERMS OF THE ENUM, so adding a colour lane grows the key by itself (a
        // hand-written 4 or 5 here is the drift this note exists to prevent), and it is in LANE ORDER, the same
        // order register_material writes the table in and the shader addresses it in.
        deren::utility::vessel::unordered_map<
            deren::utility::data_block<sizeof(deren::engine::material_record) +
                                       deren::engine::toon_lane_blocks * sizeof(glm::uvec4) +
                                       static_cast<std::size_t>(deren::engine::toon_colour_lane::count) * sizeof(glm::vec4)>,
            material_id,
            deren::utility::data_block<
                sizeof(deren::engine::material_record) + deren::engine::toon_lane_blocks * sizeof(glm::uvec4) +
                static_cast<std::size_t>(deren::engine::toon_colour_lane::count) * sizeof(glm::vec4)>::hasher>
            material_slot_cache = {};
        bool material_overflow_logged = false;
        // same degradation policy for the texture array: when scene_texture_capacity distinct
        // images are in use, later slots fall back to the white element (0) with a one-time log
        bool texture_overflow_logged = false;
        // per-instance transforms for instanced primitives (scene block slot 6): one mat4 per
        // instance, host-visible. The buffer is ONE shared region split into per-instanced-
        // primitive slices: make_instanced_primitive() appends its transforms at instance_cursor
        // (mat4 units), hands the slice start to the new primitive via push.instance_base, and
        // advances the cursor, so several instanced primitives coexist without overwriting each
        // other. instance_cursor resets to 0 whenever instanced primitives are cleared (they are
        // the only writers).
        render_resource::instances::view<rhi::buffer> instance_buffer = {};
        /// Buffers a PASS asked for through `pass_context::create_upload_buffer` (the ray-traced shadow's shader
        /// binding table is the first): the runtime keeps them for the generation, because the pass gets a handle
        /// and a device address, not an allocation it could free.
        deren::utility::vessel::vector<rhi::shared_object<rhi::buffer>> pass_upload_buffers = {};
        void* instance_mapped = nullptr;
        std::uint32_t instance_cursor = 0;
        // previous-frame world matrices (scene block slot 13): ONE buffer per frame slot, host
        // visible, scene_motion_capacity mat4s each - the same per-slot rule as the skin and morph
        // buffers, so the frame being rendered never shares the buffer the next frame rewrites.
        // Every leaf takes a slice of it (an instanced draw writes one slot per instance and fills them
        // at setup); motion_previous keeps the CPU-side "world matrix as of one frame ago" that
        // advance_motion_transforms() writes out and then refreshes.
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> motion_buffers = {};
        deren::utility::vessel::array<render_resource::instances::resource_snapshot, 4> deformation_resource_views;
        deren::utility::vessel::vector<void*> motion_mapped = {};
        deren::utility::vessel::vector<glm::mat4> motion_previous = {};
        std::uint32_t motion_cursor = 0;
        // per-joint skin matrices (scene block slot 9): ONE buffer per frame slot, like the
        // camera UBO — each slot's scene set always points at its buffer, so a frame being
        // rendered never shares the buffer the next frame rewrites. scene_skin_capacity mat4s
        // each, host-visible; indices 0-3 are the identity block (unskinned fallback),
        // per-skin joint blocks follow. Filled per frame by set_skin_matrices(); primitives
        // reference their block via material_push_constants::skin_base
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> skin_buffers = {};
        deren::utility::vessel::vector<void*> skin_mapped = {};
        // CPU upload sources per slot. Prefix uploads keep the existing tail, like the GPU block.
        deren::utility::vessel::vector<deren::utility::vessel::vector<glm::mat4>> skin_current = {};
        // the SAME joint blocks at the time the PREVIOUS frame drew them (heap: skin_matrices_previous):
        // one buffer per frame slot like the current ones, plus the CPU-side copy of "the matrices one
        // frame ago" that advance_motion_deformations() publishes into the CURRENT slot's buffer and then
        // refreshes - the exact arrangement motion_buffers/motion_previous uses for world matrices, and for
        // the same reason: a deforming vertex's motion vector is the difference between the two. indices
        // 0-3 are the identity block in both buffers, so an unskinned read is unchanged either way
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> skin_buffers_previous = {};
        deren::utility::vessel::vector<void*> skin_previous_mapped = {};
        deren::utility::vessel::vector<glm::mat4> skin_previous = {};
        bool skin_history_started = false;
        std::shared_future<rhi::error> pending_present;
        bool async_present_reported = false;
        bool async_present_enabled = false;
        // morph data (scene block slot 10): ONE buffer per frame slot, like the skin matrices.
        // scene_morph_capacity floats each, host-visible. The caller writes per-primitive blocks
        // (morph deltas + weights + the PREVIOUS frame's weights, see morph_scratch()'s note) through
        // morph_scratch() and points primitives at them via material_push_constants::morph_* fields
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> morph_buffers = {};
        deren::utility::vessel::vector<void*> morph_mapped = {};
        // per-slot scene resources: ONE buffer per frame slot, like the camera UBO - each slot's shader reads
        // its, so a frame being rendered never shares the buffer the next frame rewrites. The shaders reach
        // them through the descriptor heap's per-slot grid slots (see core::heap_slots).
        // the frame slot paced by the last successful pace_and_acquire();
        // per-frame host writes (set_skin_matrices / morph_scratch) target this slot's buffers
        std::uint32_t active_slot = 0;
        bool ibl_ready = false;
        bool shared_heap_ready = true;
        deren::utility::vessel::vector<deren::promise::rhi::shared_object<deren::promise::rhi::image>>
            failed_shared_publication;

        // ---- GPU pass timing (see gpu_mark / gpu_timing_summary) ----
        // Which pass boundaries a frame marks. The sequence is FIXED: a pass that does not record
        // this frame (shadow off, bloom intensity 0, FXAA off) still writes its mark immediately
        // after the previous one, so the measured interval is 0 and the label-to-interval mapping
        // never shifts. Mark i is written at the END of the pass named by gpu_timing_labels[i],
        // which is why the label table is one entry shorter than the mark list.
        enum class gpu_mark_id : std::uint32_t {
            frame_begin = 0,       // first command of the frame (TOP_OF_PIPE)
            rt_build_end,          // after the acceleration-structure builds (the bottom levels on the frame
                                   // that creates them, the top level every frame after it)
            shadow_end,            // after the shadow pass + its sampling barrier
            hzb_cull_end,          // after the HZB CULL lane (M3 phase B1): the per-item conservative cull dispatch,
                                   // recorded BEFORE the raster lane and AFTER the shadow pass. Inserted (not
                                   // appended) because the report walks the marks positionally: the interval
                                   // shadow_end -> here is the cull alone.
            subtilis_cut_begin,    // after visibility preparation, before recording the cut dispatch
            subtilis_cut_end,      // after cut outputs and page feedback are published, before mesh draws
            visibility_raster_end, // after the VISIBILITY RASTER lane (the mesh-task id dispatch). Written by BOTH
                                   // opaque paths so the labels stay path-independent: a visibility frame writes it
                                   // after the raster lane (so shadow_end -> here is the raster alone and here ->
                                   // scene_end is the resolve), while the geometry path writes it immediately before
                                   // the geometry lane (so its interval is ~0 and the pass keeps its old slot).
                                   // MEASURED NEED: the "scene" bucket could not compare the two lanes - see
                                   // docs/reviews/2026-10-18-visibility-buffer-ab.md
            hzb_build_end,
            hzb_recovery_end,
            visibility_recovery_end,
            software_raster_end, // after the optional per-tile software visibility producer
            scene_end,           // after the geometry instance: forward main (opaque + transparent), or
                                 // the background + G-buffer pass in the deferred path
            rt_shadow_end,       // after the ray-traced sun shadow pass (~0 when it does not run). Its
                                 // mark because it sits BETWEEN the G-buffer pass and the lighting stage:
                                 // without it the traversals were reported as lighting time, which made the
                                 // lighting interval look four times more expensive with rays on
            software_merge_end,  // after the optional depth-only merge of software visibility
            lighting_end,        // after deferred lighting, before Gaussian preparation and transparent work
            gaussian_prepare_end,
            gaussian_sort_end,
            gaussian_finalize_end,
            gaussian_raster_end,
            transparent_end,
            toon_surface_end,
            toon_outline_end,
            toon_eye_end,
            character_end, // character overlay masks, after surfaces, hulls and iris-through-hair
            toon_rim_end,
            taa_end,       // TAA resolve + history copy only
            main_end,      // after the last scene-side work of the frame (the debug view, when it runs)
                           // those passes are the only compute work in the post chain: without it their
                           // cost was reported as bloom time, which is where a traced GI's price was
                           // invisible in the one report a user reads
                           // the mark for the same reason gi_end has one: it is compute work in the
                           // same stretch of the frame, and folding it into "gi" would hide which of
                           // the two the GI budget is going to
            bloom_end,     // after the bloom prefilter/downsample chain
            composite_end, // after the composite (exposure + ACES + display encode)
            fxaa_end,      // after the FXAA pass (and the overlay, when FXAA draws it)
            frame_end,     // last command of the frame (the screenshot copy + present barrier)
            count,         // not a mark: the number of marks a frame writes
        };
        static constexpr std::uint32_t gpu_mark_count = static_cast<std::uint32_t>(gpu_mark_id::count);
        static_assert(gpu_mark_count <= runtime_detail::gpu_timing_mark_capacity,
                      "the core's timestamp pool must have room for one frame's marks");
        // labels of the intervals between consecutive marks (interval i = mark i -> mark i + 1).
        // new_line starts a new line in the overlay's report, which has to fit one narrow panel
        // row; the log line ignores it and prints everything on one line.
        // "scene" is the geometry instance of whichever path is active, "lighting" is the deferred
        // path's shading work (the lighting stage plus the transparent pass that composites over it;
        // 0 ms in the old forward path, where the shading happened inside the scene instance - as does the
        // forward transparent pass, whose cost therefore shows up in "scene" as well), and "debug" is
        // the G-buffer debug view when it runs.
        struct gpu_timing_label {
            std::string_view name;
            bool new_line; // begin a new line in the overlay report
        };
        static constexpr deren::utility::vessel::array<gpu_timing_label, gpu_mark_count - 1> gpu_timing_labels = {
            {
                {"rt", false},
                {"shadow", false},
                {"hzb cull", false},
                {"visibility setup", false},
                {"subtilis cut", false},
                {"visibility raster", false},
                {"hzb build", false},
                {"hzb recovery", false},
                {"visibility recovery", false},
                {"software visibility", false},
                {"scene", false},
                {"rt shadow", false},
                {"software merge", false},
                {"lighting", false},
                {"gaussian prepare", false},
                {"gaussian sort", false},
                {"gaussian finalize", false},
                {"gaussian raster", false},
                {"transparent", false},
                {"toon surface", false},
                {"toon outline", false},
                {"toon eye", false},
                {"toon overlay", false},
                {"toon rim", false},
                {"taa", false},
                {"debug", true},
                {"bloom", false},
                {"composite", false},
                {"fxaa", false},
                {"tail", false},
            },
        };
        // whether to collect pass timings at all ([render] gpu_timings); the device must be able
        // to timestamp as well, which gpu_timings_available() reports
        bool gpu_timings_enabled = true;
        // rolling window of measured intervals: the samples are averaged over ONE WALL SECOND, logged
        // once, and the window starts over (the GUI label reads the window mean, so it stays live
        // instead of dropping to 0 on the reset). TIME-based, not a frame count: 60 frames was one
        // second at 60 fps but four lines per second on an uncapped frame loop.
        static constexpr double GPU_TIMING_WINDOW_SECONDS = 1.0;
        deren::utility::vessel::array<double, gpu_mark_count - 1> gpu_timing_sum = {}; // current window's summed ms
        std::uint32_t gpu_timing_window_frames = 0;                                    // frames sampled in the current window
        std::chrono::steady_clock::time_point gpu_timing_window_start{};               // first sample of the current window
        // the WHOLE session, for the one average the runtime logs when it shuts down
        deren::utility::vessel::array<double, gpu_mark_count - 1> gpu_timing_total = {};
        std::uint64_t gpu_timing_total_frames = 0;
        // The overlay's copy of the last COMPLETED timing window (gpu_timing_summary): a label whose
        // text changes width every frame re-wraps against the panel edge and makes the whole overlay
        // twitch, so this is refreshed once per window and every number is a fixed-width field.
        deren::utility::vessel::string gpu_timing_report_label = {};
        std::uint32_t gpu_timing_marks_measured = 0; // intervals the last measured frame had
        /// Write ONE mark of this frame's timing range, named for the stage it opens.
        ///
        /// THE ENGINE NO LONGER DRIVES THE MARK'S MACHINERY (abi 14). It used to read the backend's
        /// mark counter to check the positional rule and to hand the recording a PIPELINE STAGE; both
        /// moved to the backend behind `command_buffer::mark_gpu_timing(index, name)` - the stage is a
        /// measurement detail of the code that creates the query pool, and the ordering rule is the backend's to
        /// enforce (it answers `invalid_argument`). What is left here is the engine's half: which
        /// boundary this mark is, and the static label that boundary opens (`gpu_timing_labels`).
        void gpu_mark(gpu_mark_id mark) noexcept;
        /// how many marks this frame has ACCEPTED so far (the backend's positional check makes this the plan)
        std::uint32_t gpu_marks_written = 0;
        /// emit placeholder marks from the next expected one THROUGH @p last (inclusive). The frame's marks are
        /// positional, so a pass that does not run still needs its mark (0 ms interval); this fills whatever the
        /// real emitters (Gaussian GPU timing, the stage callbacks) left, without guessing an index.
        void gpu_mark_through(gpu_mark_id last) noexcept;

        // ---- CPU frame phase timing (same 60-frame window as the GPU marks) ----
        // A scope timer rather than manual marks: every phase function has early returns
        // (skipped/minimized/closed) that must still be measured, and an RAII object cannot miss one.
        deren::engine::profiling::cpu_phases cpu_timings;
        static void cpu_stage_timing(void* context, std::string_view name, double milliseconds) noexcept;
        void collect_gpu_timings();

        /// THE FRAME RING'S FACE (abi 13): the view `rhi_face().frames->walk_frames()` answers - the
        /// same object on every call, the backend's cursor behind it. This is how the engine stops
        /// keeping a second copy of the slot index: every read that named `vk.current_frame` or
        /// `core::MAX_FRAMES_IN_FLIGHT` goes through `position()` / `slot_count()` here.
        [[nodiscard]] rhi::frame_walker& frame_ring() const noexcept;

        // ---- THE FRAME'S RESOLUTION, SELF-MAINTAINED (abi 14) ------------------------------------
        // `core::render_extent()` was the ONE definition of "the frame's resolution" while the
        // engine named the backend's core for it. Now that the contract answers the presentation
        // extent (`swapchain::extent()`, unchanged by any scale), the engine keeps the number
        // itself: the OUTPUT comes from the contract, the SCALE is the caller's creation
        // option, and the multiply is the same rounded-to-nearest-and-clamped formula the backend
        // used - so a frame at the default scale is the frame this renderer always produced.
        //
        // Refreshed in exactly the two places a swapchain generation can change: the constructor
        // and `on_swapchain_recreated()` (which every successful rebuild calls). A DEFERRED
        // recreate (`not_ready`, a zero-sized window) deliberately does not refresh: nothing was
        // rebuilt, so the generation the frame loop has is still the current one.
        /// the render scale this engine renders at: copied ONCE from the creation option the context
        /// was built with (the context clamps it to 0.1 .. 1.0, and it is startup-only, so the two
        /// cannot drift); `post_upscale_active()` is the other reader
        float render_scale = 1.0f;
        /// `frame_swapchain()->extent()` at the current generation: what presentation shows
        rhi::image_extent output_extent = {};
        /// output_extent x render_scale, rounded to nearest and clamped to >= 1x1 (a zero extent is
        /// not a small frame, it is an invalid one)
        rhi::image_extent render_extent_value = {.width = 1u, .height = 1u};
        /// @brief the extent the RENDER chain runs at - the ONE definition of the frame's resolution
        [[nodiscard]] rhi::image_extent render_extent() const noexcept {
            return this->render_extent_value;
        }
        /// @brief the extent presentation shows (the swapchain's, from the contract)
        [[nodiscard]] rhi::image_extent presentation_extent() const noexcept {
            return this->output_extent;
        }
        /// @brief re-read the contract's swapchain extent and recompute the render extent
        void refresh_frame_extents() noexcept;
        /// @brief whether this device can timestamp pass boundaries (`profiler()` is the face that
        ///        answers, and `unsupported` is its one answer for "no timing on this device"):
        ///        the engine used to read `core::gpu_timing_available()` directly
        [[nodiscard]] bool gpu_timings_available() const noexcept;

        // ---- G-buffer / deferred path ----
        // M1: the opaque pass writes the G-buffer (three surface targets + the HDR target it adds
        // emissive into) instead of shading; M2 adds the deferred lighting stage that reads it back.
        // The G-buffer pipeline shades nothing: albedo/metallic, normal/roughness and material
        // id/AO/flags go into core::gbuffer_* (1x targets + the pass's 1x depth), so the opaque
        // pass runs at 1x.
        /// the visibility raster pipeline (v0.3b): built by `make_visibility_pipeline`, bound by the raster lane
        /// when it lands - an empty optional is "the app did not load the visibility shaders"
        std::optional<pipelines::pipeline_handle> visibility_pipeline = std::nullopt;
        std::optional<pipelines::pipeline_handle> gbuffer_pipeline = std::nullopt;
        /// ... and the MESH form of the same pass (docs/mesh_shaders.md step 2), when the device can run one and the
        /// app handed the mesh stage's SPIR-V over: the scene session prefers it the way the shadow pass prefers
        /// its, and a device without it keeps `gbuffer_pipeline` above.
        std::optional<pipelines::pipeline_handle> gbuffer_pipeline_mesh = std::nullopt;
        /// ... and its MESHLET form (docs/mesh_shaders.md step 3): one workgroup per meshlet, its window read out of the
        /// table, each meshlet culled against the camera before it emits anything. Preferred over both others when built.
        std::optional<pipelines::pipeline_handle> gbuffer_pipeline_meshlet = std::nullopt;
        /**
         * @brief THE MESH FORM OF EACH NAMED PIPELINE, under the same name (docs/mesh_shaders.md step 2)
         *
         * A second map rather than a second field on `vk_pipeline`, because the two are alternatives rather than a
         * pair: a leaf asks for a NAME, and the session binds the mesh form when the device built one - so anything
         * that reads the registry has to be able to ask "is there a mesh form of this name" as one question.
         * Filled by `make_pipeline` when the app hands the mesh stage's SPIR-V over, so a device without mesh
         * shaders simply has an empty map and every lookup falls through to the vertex pipeline.
         */
        // `deren::utility::vessel::map`, not `deren::utility::vessel::unordered_map`: cl 19.44 ICEs (C1001, msc1.cpp:1589) when
        // the primary loads this partition through `export import` and an exported class inside an interface partition carries
        // a `deren::utility::vessel::unordered_map` data member (lead_lab/rr_map_lab/FINDINGS.md: 7/7
        // `deren::utility::vessel::map` variants compile clean, 11/11 `unordered_map` ones ICE).
        // `std::less<>` matches the `deren::utility::vessel::map<..., vk_pipeline, std::less<>> pipelines` member below.
        deren::utility::vessel::map<std::string_view, pipelines::pipeline_handle, std::less<>> mesh_pipelines = {};
        /**
         * @brief THE MESHLET FORM OF EACH NAMED PIPELINE, under the same name (docs/mesh_shaders.md step 3)
         *
         * A THIRD map rather than a flag, for the reason the mesh one is a second map: the three forms differ in how
         * their geometry ARRIVES, and a session's flag has to follow the bind that chose one. The meshlet form draws
         * one workgroup per meshlet - its window read out of the heap table, culled against the camera - which is
         * what a forward/unlit/transparent leaf wants exactly as much as a G-buffer one does. Filled by
         * `make_pipeline` when the app hands that entry's SPIR-V over; empty on a device without mesh shaders, or
         * when the app passed no meshlet file, and every lookup then falls through to the mesh form, then the vertex
         * one - so the three are tried in the order of how much they save, and the last is always a complete answer.
         */
        // the same cl 19.44 C1001 reason as `mesh_pipelines` above (see lead_lab/rr_map_lab/FINDINGS.md)
        deren::utility::vessel::map<std::string_view, pipelines::pipeline_handle, std::less<>> meshlet_pipelines = {};
        // whether the opaque pass writes the G-buffer this frame (see set_gbuffer_debug). Only
        // takes effect once the needed pipelines exist, so the flags can be set before setup ends.
        bool gbuffer_debug = false;
        // which channel the debug view shows (see gbuffer_debug.frag / set_gbuffer_channel)
        // The G-buffer images are heap slots now: publish_frame_resources writes each image's grid slot once
        // per frame, and there is no family, pool or set left to keep here.

        struct gbuffer_debug_push_constants {
            float channel = 1.0f; // 0 albedo, 1 normal, 2 roughness, 3 metallic, 4 ao, 5 id, 6 depth, 7 flags, 8 motion
            float proj_22 = 0.0f; // projection[2][2] / [3][2]: the depth-linearization terms
            float proj_32 = 0.0f;
            // Amplification for the motion channel only. The stored vector is a UV-space delta, so a
            // pixel of motion at 1080 wide is 0.00093 and the raw value would be black everywhere;
            // the runtime sets this to width/4 so four pixels saturate the channel, which scales
            // itself across resolutions instead of being a magic number per window size.
            float motion_gain = 1.0f;
        };
        // ---- THE PASSES: CREATED AND DESTROYED BY THE CHAIN, STORED HERE AS VIEWS ----------------------
        //
        // THE RELEASE RULE, and it is the reason this class declares no pass member at all: a renderer that declares one
        // member per pass decides when every pass is built and destroyed. That question - who destroys what - is
        // answered in exactly one place in this branch: the device root is the `rhi::shared_object<rhi::api_core>`, and every
        // other object in that graph is a VIEW (`pass_filter`, `core::user_filter`, a chain's pass list). The passes were the
        // last exception, and the chain the APPLICATION builds is what removes it: that chain CONTAINS them (`emplace`), it
        // decides the order they are built and destroyed in, and this class points at none of them - its
        // twelve stage arrays store `frame_pass*` found BY DECLARATION NAME, which is the whole tie.
        //
        // WHAT EACH PASS CREATES is its GPU objects - its pipeline, its barrier batches, its per-generation
        // state - so what is left in this class is the RENDERER's:
        // the knobs, the frame counters, the push block's VALUES, the two jobs, and the frame state a pass cannot
        // know.
        /**
         * The chain the frame CREATES and RECORDS, handed over by `set_pass_chain` and created by whoever built it
         * (in this application, `deren.app.renderer`). Every stage array and both GI halves are filled from it
         * BY DECLARATION NAME, which is what lets the passes live outside this class. It is REQUIRED before the
         * frame work: `create_passes` refuses to run without one and says so, and every other question this class
         * asks a chain asks it through A separate null check rather than falling back to a chain - there is no
         * longer such a thing.
         */
        /// named `frame_chain` rather than `chain`: `bind_frame_chain`/`set_pass_chain` take a
        /// `pass::pass_chain& chain`, and a member of that name would be hidden by the parameter - MSVC /W4 reports C4458,
        /// which /WX makes an error
        pass::pass_chain* frame_chain = nullptr;
        // Resource-only compatibility chain for injected/headless hosts without the migrated producer passes.
        // This chain never records or builds a pipeline.
        pass::pass_chain shared_resource_fallback;
        pass::shadow_pass* fallback_shadow_provider = nullptr;
        pass::cluster_pass* fallback_cluster_provider = nullptr;
        pass::scene_constants_pass* fallback_constants_provider = nullptr;
        pass::scene_deformation_pass* fallback_deformation_provider = nullptr;
        pass::scene_tables_pass* fallback_tables_provider = nullptr;
        pass::output_targets_pass* output_targets_provider = nullptr;
        deren::utility::vessel::array<render_resource::instances::resource_snapshot, pass::scene_tables_pass::resource_count>
            scene_table_resource_views;
        pass::output_targets_pass* fallback_output_provider = nullptr;

        // THE PASSES ARE NOT CONSTRUCTED HERE ANY MORE, and the stage arrays below are what is left of this class's
        // knowledge of them: the APPLICATION builds its chain (deren.app.renderer) and hands it over through
        // `set_pass_chain`, which fills these arrays and the two GI halves BY DECLARATION NAME - the stage sequence,
        // its order and the marks are the frame loop's and stay. The two JOBS are not
        // passes and are still created here, from the same context the passes are.
        /// the bloom chain's stage, in level order (the record step walks the array; a stage IS the order, which is why
        /// it is an array of pointers and never a container whose iteration order is an accident)
        // called bloom_pass, not bloom_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 4> bloom_pass = {};
        /// the composite's stage: one pass, the frame's display work (and the frame's LAST writer whenever
        /// FXAA is off, which is why its frame carries the overlay)
        deren::utility::vessel::array<pass::frame_pass*, 1> post_composite_stage = {};
        /// the shadow pass's stage: it runs BEFORE the scene pass (the maps have to exist before the surfaces that
        /// sample them are shaded), and the frame loop records it only on a frame the maps are not reused.
        // called shadow_pass, not shadow_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> shadow_pass = {};
        deren::utility::vessel::array<pass::frame_pass*, 1> gbuffer_debug_stage = {};
        // called fxaa_pass, not fxaa_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> fxaa_pass = {};
        /**
         * THE UPSCALE PASS (deren.engine.pass.upscale): the resolve that scales the render chain back up to the
         * output, and the frame's LAST writer on the frames it runs. It is the only pass in the frame whose
         * extent is the SWAPCHAIN's rather than the render extent's (its declaration says so - see
         * `upscale_io`), and it is mutually exclusive with the FXAA pass by `post_fxaa_active()`: both read the
         * composite's LDR image and both want to write the presented one.
         */
        // called upscale_pass, not upscale_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> upscale_pass = {};

        // called rt_shadow_pass, not rt_shadow_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> rt_shadow_pass = {};
        // The reflection lane's pass: same shape as the shadow's, a separate stage because it writes its
        // target and the lighting stage samples that target's contents.
        deren::utility::vessel::array<pass::frame_pass*, 1> rt_reflection_pass = {};
        /// the reflection denoiser's four compute stages, in recording order: reproject, prefilter, resolve, copy
        deren::utility::vessel::array<pass::reflection_denoise_pass*, 4> reflection_denoise_pass = {};
        /// false until the denoiser has produced one resolved frame IN THAT FRAME SLOT; history images are
        /// per-frame-slot targets, so a single flag would let the other slot read an image it never wrote.
        deren::utility::vessel::array<bool, rhi::max_frames_in_flight> reflection_denoise_history_valid = {};
        /// the deferred lighting stage's stage: it sits between the ray-traced shadow (whose output its
        /// descriptor samples) and the transparent pass (which composites over the image it shades), which is
        /// where the frame loop records it and the only fact about it the renderer still spells out.
        // called deferred_pass, not deferred_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> deferred_pass = {};
        // The furnace verification mode ([render] furnace, not wired to the config yet): the sun is turned
        // off and the environment becomes a constant level, so the correct frame is computable by hand.
        bool furnace = false;
        // Whether this target generation's furnace cube has had its level written yet. It is cleared ONCE
        // per generation (see begin_recording): the level never changes, so re-clearing it every frame would
        // be a barrier pair bought for nothing, and the flag is reset with the images it describes.
        bool furnace_cube_ready = false;

        // THE DEFERRED LIGHTING STAGE'S SSAO PARAMETERS, ITS FLAT-RENDER FLAG AND ITS PUSH BLOCK ARE THE PASS'S
        // NOW (see vulkan.pass.deferred::set_ssao / set_unlit / push_constants): the shape belongs to the pass that
        // pushes it, the values belong to the pass that reads them, and `set_ssao` / `set_unlit` forward. What is
        // left here is the frame's half - the inverse view-projection below, refreshed with the camera UBO.
        // the inverse of this frame's view-projection, refreshed with the camera UBO in
        // pace_and_acquire() (the deferred lighting stage reconstructs world positions from depth)
        glm::mat4 current_inv_view_proj = glm::mat4(1.0f);
        // This frame's projection WITHOUT the TAA jitter: the shadow fit extracts near/far from
        // the projection's z-row (a product with the view matrix does not carry those terms) and
        // rebuilds the sub-frustum corners from it.
        glm::mat4 current_proj_unjittered = glm::mat4(1.0f);
        /// @brief the two per-image pieces of bookkeeping the debug view's frame carries (the depth's hand-back and
        ///        the motion-vector flag's clearing): the pass's header says why they are not the pass's
        /// @brief the frame's answer when the debug view did NOT record: clear the HDR target, so the frame the post
        ///        chain samples is defined (a black frame) instead of half-written
        void clear_hdr_for_missing_gbuffer_set() const;
        /// @brief resolve the deferred lighting pass's frame: the two shared blocks, the frame's scene target,
        ///        the pass's 88-byte push block and the extent its declaration's rule produces
        /// @return false when this frame cannot run it (no target generation, no pipeline)
        /// @brief the two per-image input transitions the lighting stage's push block names (the three
        ///        stored targets and the G-buffer depth): their "was it written this frame" flags belong to the
        ///        pass that WROTE those images, so the pass cannot store them and the frame carries the callback
        /// @brief the frame's answer when the lighting pass did NOT record: clear the scene colour target, so
        ///        the frame the post chain samples is defined instead of half-written
        /// @note this is the renderer's and not the pass's because its cause - no lighting pipeline this frame -
        ///       is a startup failure of a pipeline this class created; the pass never sees it

        // ---- temporal anti-aliasing (M3, deferred path only) ----
        // TAA is the engine's anti-aliasing: the projection is jittered per frame (a Halton
        // sequence), the G-buffer writes motion vectors, and a resolve pass blends the current frame
        // with a reprojected, neighborhood-clamped history. The deferred scene writes
        // core::scene_color and the resolve writes the HDR target, so the whole post chain keeps
        // reading exactly what it read before TAA existed. A copy of the resolved frame becomes the
        // next frame's history (no ping-pong, hence no per-frame descriptor rewrites).
        // The TAA resolve is a PASS (deren.engine.pass.taa): it creates its pipeline and stores its per-image history flags, so
        // all that is left here is the pass member and the stage the record step is handed.
        // Per swapchain image: whether that image has a GI history yet. First frame after startup or
        // after a resize there is none, and the resolve then uses the current trace alone.
        // The shaders the app has loaded, by file name, for the passes that build their pipelines. The APP
        // is the loader (it knows the shader directory); the runtime is only the place a pass asks. A copy
        // rather than a view, because the caller's buffer is a local in a startup scope.
        deren::utility::vessel::vector<std::pair<deren::utility::vessel::string, deren::utility::vessel::vector<std::uint8_t>>>
            registered_shaders = {};
        // pass when the generation changed or when the chain was switched on (see on_swapchain_recreated and
        // The alphaMode MASK bake's push block is NOT here any more: its shape is the JOB's
        // (pass::mask_bake_push_constants in deren.engine.pass.mask_bake), because only that job composes it.
        // THE SCENE PASS (deren.engine.pass.scene): it creates the surface instance, the segment strategy and the draw
        // loop; the renderer hands it the leaves through a typed frame (see make_scene_frame) and keeps the
        // pipeline registry, the secondary buffers and the scheduler.
        // called scene_pass, not scene_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> scene_pass = {};
        /// the visibility buffer's raster pass (bound by declaration name; null when the chain has none)
        deren::utility::vessel::array<pass::frame_pass*, 1> visibility_pass = {};
        pass::visibility_raster_pass* visibility_raster = nullptr;
        /// the visibility buffer's RESOLVE pass (visibility-buffer v0.4c): the compute stage that consumes the id and
        /// the FRAME'S G-BUFFER DEPTH the raster pass wrote (v0.5) and reconstructs the five G-buffer targets. Bound
        /// by declaration name like the raster pass; null when the chain has none.
        deren::utility::vessel::array<pass::frame_pass*, 1> visibility_resolve_stage = {};
        pass::visibility_resolve_pass* visibility_resolve = nullptr;
        std::unique_ptr<pass::software_visibility_pass> software_visibility;
        std::unique_ptr<pass::software_merge_pass> software_merge;
        bool software_raster_pipeline_failed = false;
        /// THE TRANSPARENT PASS (deren.engine.pass.transparent): the same scene, its LOAD instance, after lighting
        // called transparent_pass, not transparent_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> transparent_pass = {};
        /**
         * THE GAUSSIAN SPLAT CLOUD (deren.engine.pass.gaussian_splatting), recorded in the ONE place the design
         * fixes: after the lighting stage, so there is a lit HDR image and an opaque depth to take, and before
         * the blended geometry, whose composites must see the splats under them.
         *
         * IT DRAWS NOTHING alone: the pass records only what the app handed it (see set_gaussian_asset) and
         * its record() returns immediately on an empty frame, so a session that configured no cloud records
         * exactly what it recorded before this stage existed - which is what keeps every frozen capture
         * scenario byte-identical.
         */
        deren::utility::vessel::array<pass::frame_pass*, 1> gaussian_pass = {};
        /// the instances this session draws: one flat span, sorted and projected together by the splat stage.
        /// Empty means the stage above is a no-op. Each entry names its asset, so clouds of different assets
        /// can share the one global sort and the one composited pass.
        deren::utility::vessel::vector<gaussian_splatting::raster_instance> gaussian_instances = {};
        /**
         * THE SNAPSHOTS, ONE PER FRAME SLOT - the design's release rule rather than a cache.
         *
         * A snapshot's buffers (the sorted references, 4.5 MB at the acceptance cloud) have to stay valid until the
         * SLOT's frame has completed, so one slot's snapshot may only be replaced once its frame is done - which
         * is exactly what the ring guarantees and what keeping ONE latest snapshot did not: measured after a WINDOW
         * RESIZE, where more frames are in flight while the swapchain is rebuilt, the still-in-flight frame read a
         * buffer the next prepare had already released, and the frame came out as blocky splats over an
         * uninitialised background. Indexed by the ring's POSITION, never by the swapchain image index (the design
         * says so, and the two differ the moment the image count changes).
         */
        deren::utility::vessel::array<std::shared_ptr<gaussian_splatting::raster_frame>, rhi::max_frames_in_flight>
            gaussian_frames = {};
        deren::utility::vessel::array<std::shared_ptr<gaussian_splatting::gpu_frame>, rhi::max_frames_in_flight>
            gaussian_gpu_frames = {};
        deren::utility::vessel::array<std::uint64_t, rhi::max_frames_in_flight> gaussian_gpu_frame_ids = {},
                                                                                gaussian_reported_slot_bytes = {};
        std::uint64_t gaussian_gpu_serial = 0;
        bool gaussian_gpu_unavailable = false, gaussian_path_reported = false;
        deren::utility::vessel::array<double, rhi::max_frames_in_flight> gaussian_cpu_prepare_ms = {},
                                                                         gaussian_frame_wall_ms = {};
        std::chrono::steady_clock::time_point gaussian_last_present = {};
        std::ofstream gaussian_benchmark;
        std::uint64_t gaussian_benchmark_rows = 0;
        std::uint64_t gaussian_trace_frames = 0;
        rhi::unique_object<rhi::buffer> gaussian_hdr_readback;
        rhi::image_extent gaussian_hdr_extent = {};
        /// THE DEPTH-PROBE CAPTURE (visibility-buffer root-cause measurement): the shared G-buffer depth copied
        /// out on the screenshot frame when DEREN_DEPTH_PROBE_CAPTURE names a file (written by runtime.readback.cppm).
        rhi::unique_object<rhi::buffer> depth_probe_readback;
        rhi::image_extent depth_probe_extent = {};
        deren::utility::vessel::array<rhi::unique_object<rhi::buffer>, 2> software_probe_readbacks;
        rhi::image_extent software_probe_extent = {};
        // Screenshot-only snapshots: delayed readback must not observe a reused frame lane.
        struct software_route_probe_item {
            std::uint32_t item = 0, base = 0;
            deren::utility::vessel::vector<meshlet> records;
            deren::utility::vessel::vector<std::array<float, 3>> positions;
            deren::utility::vessel::vector<std::uint32_t> indices;
            std::array<float, 16> model{};
            bool double_sided = true;
        };
        deren::utility::vessel::vector<software_route_probe_item> software_route_probe_items;
        deren::utility::vessel::array<rhi::unique_object<rhi::buffer>, 3> software_route_probe_readbacks;
        std::array<float, 16> software_route_probe_view{}, software_route_probe_proj{};
        bool software_route_probe_ready = false;
        std::uint32_t software_route_probe_slot = 0, software_route_probe_budget = 0;
        /// SCREENSHOT-FRAME ORACLE GATE: did the independent CPU reference rasterize the SAME software capture this
        /// frame? The CPU-producer capture path (runtime.cpp's `DEREN_SOFTWARE_IMAGES_CAPTURE` snapshot) sets it, and
        /// runtime.readback.cppm refuses to publish the GPU images when it is false - "the oracle failed" must never
        /// leave a GPU-only dump that looks like acceptance evidence. True by default so a lane that never attempts an
        /// oracle (the GPU-route path, whose partition validation gates its dumps) is unaffected.
        bool software_capture_oracle_ok = true;

        // ================================================================================================
        // THE HZB BUILD LANE (M3 phase A2, docs/superpowers/specs/2026-10-20-hzb-occlusion-design.md §4.1, §4.2,
        // §5.2, §10.2). Phase A BUILDS the max pyramid and its header from this frame's G-buffer depth and proves
        // them by readback; NOTHING culls against them yet (the cull pass and the survivor table are phase B), so
        // the lane cannot change a pixel - and it is default-OFF behind DEREN_HZB_BUILD, so with the gate unset
        // nothing below allocates, records or publishes anything and the frame is byte-identical to today's.
        //
        // THE BUFFERS ARE CREATED AND DESTROYED BY THE RUNTIME, AND THAT IS THE SPEC'S §5.2 FALLBACK RATHER THAN AN OVERSIGHT
        // (Lead decision #4; see runtime::ensure_hzb_resources for the full argument). In one line: the resource
        // manager's BUFFER `output_size` families DO rebuild on a growing render extent (instances.cppm:189-201),
        // but a GPU-only, extent-dependent table cannot enter `pass::scene_tables_pass` without breaking that
        // pass's admission contract (every table host-visible `storage_coherent` + `zero_on_create`, and keyed by
        // a new `render_resource::resource_id`) - which would cost a host-visible, zeroed 44-88 MB pyramid. The
        // runtime therefore creates, sizes and publishes the two buffers itself and hands their addresses to the
        // heap in `publish_hzb_bindings()`; phase B revisits this arrangement when the fixed-size tables need
        // scene_tables' machinery and the resource schema can grow.
        // ================================================================================================
        /// THE GATE, read ONCE at construction: DEREN_HZB_BUILD set (to any value) turns the build lane on.
        /// Default OFF - the acceptance requires an OFF frame that allocates and records nothing new.
        bool hzb_build_enabled = false;
        /// a startup failure (no registered shader, a refused pipeline) is reported once and then not retried
        bool hzb_build_failed = false;
        /**
         * THE BUILD PASS ITSELF, and the reason it is the RUNTIME's rather than the application chain's: the
         * chain is the app's (see set_pass_chain), the app has no way to name an M3 phase-A internal lane, and
         * the pass is recorded as a graph lane this renderer appends itself (runtime.post_graph.cpp lane 22).
         * It is created lazily by ensure_hzb_resources, because the app registers the pass's shader after this
         * runtime is constructed (main.cpp: deren::app::setup_pipeline -> runtime.create_passes).
         */
        std::unique_ptr<pass::hzb_build_pass> hzb_build;
        /// the two GPU-only HZB tables (one descriptor each, internal per-frame lanes - see the heap slot comments)
        resource_handle<rhi::buffer> hzb_levels_buffer;
        resource_handle<rhi::buffer> hzb_header_buffer;
        /// the extent the CURRENT buffers were created for; a mismatch is the resize invalidation (§5.2, §9.3)
        rhi::image_extent hzb_extent = {};
        /// whether the buffers exist AND their heap descriptors were written this generation
        bool hzb_resources_ready = false;
        /// the build pass was recorded in the frame being recorded (the probe copies only such a frame)
        bool hzb_recorded_this_frame = false;
        /// THE PHASE-B READ GATE, declared now so the invalidation rule lives in one place: a resize sets both lanes
        /// false and the next two frames only build (§9.3). Phase A only ever writes it; no reader exists yet.
        deren::utility::vessel::array<bool, rhi::max_frames_in_flight> hzb_valid = {};
        /// THE PROBE (DEREN_HZB_PROBE_CAPTURE, §10.2): the screenshot frame's pyramid lane and header lane are
        /// copied into these readback buffers and dumped by runtime::write_hzb_probe_capture; the metadata is the
        /// SAME frame's camera snapshot, so the script can prove the header's matrices are that camera's (§4.1 C21).
        rhi::unique_object<rhi::buffer> hzb_probe_pyramid_readback;
        rhi::unique_object<rhi::buffer> hzb_probe_header_readback;
        rhi::image_extent hzb_probe_extent = {};
        std::uint32_t hzb_probe_words = 0;
        std::uint32_t hzb_probe_levels = 0;
        std::uint32_t hzb_probe_frame_slot = 0;
        deren::utility::vessel::array<float, 16> hzb_probe_view = {};
        deren::utility::vessel::array<float, 16> hzb_probe_proj = {};
        deren::utility::vessel::array<float, 3> hzb_probe_camera_pos = {};
        // ================================================================================================
        // THE HZB CULL LANE (M3 phase B1, docs/superpowers/specs/2026-10-20-hzb-occlusion-design.md §4.3, §6,
        // §9.1/§9.2, §10.3). It is the BUILD lane's consumer on the GPU: per-item workgroups test the host-selected
        // candidates against the HISTORY pyramid and write flags / the compacted survivor list / per-item counts /
        // the stats block. NOTHING CONSUMES ITS OUTPUT THIS PHASE - phase B2 swaps the visibility raster onto the
        // survivor table and writes the per-item command words - so with both gates set the frame's PIXELS are
        // still byte-identical to the un-gated build, and the acceptance is the in-engine verification against the
        // committed CPU reference.
        //
        // THE SECOND GATE IS DEREN_HZB_CULL, AND IT REQUIRES DEREN_HZB_BUILD: the cull lane reads tables the build
        // lane produces, so "cull without build" has no history to read. Unset means this runtime allocates no
        // phase-B buffer, creates no cull pipeline and appends no cull lane - the phase-A2 run stays exactly itself.
        // ================================================================================================
        /// both gates, read ONCE at construction: DEREN_HZB_BUILD and DEREN_HZB_CULL set (to any value)
        bool hzb_cull_enabled = false;
        /// a startup failure (no registered shader, a refused pipeline, a refused allocation) is reported once
        bool hzb_cull_failed = false;
        /// THE CULL PASS (created and destroyed by the runtime for the same reason the build pass is - it is an internal M3
        /// lane)
        std::unique_ptr<pass::hzb_cull_pass> hzb_cull;
        bool hzb_recovery_enabled = false;
        bool hzb_recovery_failed = false;
        bool hzb_recovery_active_frame = false;
        std::unique_ptr<pass::hzb_cull_pass> hzb_recovery;
        std::unique_ptr<pass::visibility_raster_pass> visibility_recovery;
        deren::engine::visibility::hzb::hzb_motion_limits hzb_recovery_limits{};
        struct visibility_recovery_draw {
            deren::engine::visibility::push_block block{};
            rhi::cull_mode cull = rhi::cull_mode::back;
            std::uint32_t item_index = 0;
        };
        deren::utility::vessel::vector<visibility_recovery_draw> visibility_recovery_draws{};
        std::uint64_t hzb_recovery_session_retested = 0;
        std::uint64_t hzb_recovery_session_recovered = 0;

        /// THE PHASE-B TABLES (spec §5.1): `hzb_items` is HOST-written per item (host-visible/coherent, like the
        /// item table), `hzb_results` is GPU-written but host-visible because the probe and the shutdown stats line
        /// read it back, and `hzb_survivors` is GPU-only (nothing but a GPU consumer reads it in this design).
        resource_handle<rhi::buffer> hzb_items_buffer;
        resource_handle<rhi::buffer> hzb_results_buffer;
        resource_handle<rhi::buffer> hzb_survivors_buffer;
        /// the two host mappings the per-frame writes/reads go through (null when the lane is off or failed)
        void* hzb_items_mapped = nullptr;
        void* hzb_results_mapped = nullptr;
        /// whether BOTH the fixed-size phase-B tables exist and their heap descriptors were written
        bool hzb_cull_resources_ready = false;
        /// THE FRAME'S FROZEN VERDICT: the static gate was open, so the cull lane is appended and the item table is
        /// filled this frame. Written once in runtime.post_graph.cpp before the graph records; every later reader
        /// (the raster lane's item recorder, the probe) uses it instead of re-evaluating.
        bool hzb_cull_active_frame = false;
        /// the cull pass was recorded in the frame being recorded (the probe dumps only such a frame)
        bool hzb_cull_recorded_this_frame = false;
        /// the frame slot the last cull lane recorded in (its stats block is the one the shutdown line reads)
        std::uint32_t hzb_cull_last_slot = 0;
        /// whether a cull lane recorded since the last resize (the stats block has a value the line may report)
        bool hzb_cull_stats_valid = false;
        /// this frame's dispatch shape: items the cull lane tests, and the candidates the host's plans sum to
        /// (the CANDIDATE TOTAL is host-known - the item table's runs - which is why the per-frame log can print it
        /// without a GPU read-back; the culled/survivor split is the GPU's and is read at shutdown/probe time).
        std::uint32_t hzb_cull_item_count = 0;
        std::uint32_t hzb_cull_candidate_total = 0;
        /// once-per-session log lines: the gate-closed reasons (the first frames have no history yet; a later close
        /// is the real phase-B decision - a camera/item change) and the first gate-open frame
        bool hzb_cull_gate_closed_logged = false;
        bool hzb_cull_gate_pruned_logged = false;
        bool hzb_cull_gate_open_logged = false;
        // ---- THE SESSION'S CULL TOTALS, accumulated on the HOST from the per-frame stats block ----
        // A cull frame's stats are zeroed before its slot is reused, so the exact session totals need one read of the
        // SLOT'S PREVIOUS FRAME at the moment it is about to be reused - and that read is free: the frame ring has
        // already waited for the slot before this frame records (the same no-stall rule the history HZB read relies
        // on). The shutdown line then reports the run's totals and the per-cull-frame averages, not just the last
        // frame's numbers (spec §10.3's "session cumulative" shape, applied to this phase's stats block).
        std::uint64_t hzb_cull_session_candidates = 0;
        std::uint64_t hzb_cull_session_culled = 0;
        std::uint64_t hzb_cull_session_survivors = 0;
        std::uint64_t hzb_cull_session_overflow_items = 0;
        std::uint32_t hzb_cull_session_frames = 0;
        // ---- THE PHASE-B SCENE GATE (§9.2): byte-exact, per frame slot ----
        // What the frame that BUILT this slot's history HZB recorded: the camera's two matrix lanes (bit patterns,
        // not values) and the ordered visible-item list (leaf identity + model matrix bits). A frame whose snapshot
        // equals the slot's stored one is byte-identical for every pixel the cull reasons about, so the old depth IS
        // this frame's depth; anything else closes the gate and the frame keeps the old path.
        deren::utility::vessel::array<deren::engine::visibility::hzb::hzb_matrix_bits, rhi::max_frames_in_flight>
            hzb_source_view = {};
        deren::utility::vessel::array<deren::engine::visibility::hzb::hzb_matrix_bits, rhi::max_frames_in_flight>
            hzb_source_proj = {};
        deren::utility::vessel::array<deren::utility::vessel::vector<deren::engine::visibility::hzb::hzb_scene_item>,
                                      rhi::max_frames_in_flight>
            hzb_source_items = {};
        /// whether this slot has a snapshot at all (set by the build lane, cleared by the resize invalidation)
        deren::utility::vessel::array<bool, rhi::max_frames_in_flight> hzb_source_valid = {};
        /// THE CURRENT FRAME'S SNAPSHOT, captured ONCE when the gate is evaluated (the item list is ~200 KB of bits,
        /// so capturing it once per frame and reusing it for the compare/save is part of the CPU budget §1.2 sets)
        deren::engine::visibility::hzb::hzb_matrix_bits hzb_current_view = {};
        deren::engine::visibility::hzb::hzb_matrix_bits hzb_current_proj = {};
        deren::utility::vessel::vector<deren::engine::visibility::hzb::hzb_scene_item> hzb_current_items = {};
        bool hzb_current_scene_captured = false;
        // ---- THE PHASE-B PROBE (DEREN_HZB_CULL_PROBE_CAPTURE, §10.2) ----
        // THE HISTORY LANE IS DUMPED, NOT THE CURRENT ONE: the cull reads `frame_slot`'s pyramid as the PREVIOUS use
        // of that slot wrote it (2 frames old), and this frame's build OVERWRITES the same lane later in the same
        // submission. So the copy is recorded INSIDE the cull lane's recorder (before the build lane records), and
        // the file names say "history" - a dump taken after the graph would describe the current frame and the CPU
        // reference would be verified against the wrong data.
        bool hzb_cull_probe_active = false;
        bool hzb_cull_probe_hybrid = false;
        rhi::unique_object<rhi::buffer> hzb_cull_probe_pyramid_readback;   // the HISTORY pyramid lane the cull read
        rhi::unique_object<rhi::buffer> hzb_cull_probe_header_readback;    // ... and its header lane
        rhi::unique_object<rhi::buffer> hzb_cull_probe_survivors_readback; // this frame's survivor lane (after the cull)
        rhi::unique_object<rhi::buffer> hzb_recovery_probe_pyramid_readback;
        rhi::unique_object<rhi::buffer> hzb_recovery_probe_header_readback;
        bool hzb_recovery_probe_enabled = false;
        bool hzb_recovery_probe_copied = false;
        deren::engine::visibility::hzb::hzb_matrix_bits hzb_cull_probe_expected_view{}, hzb_cull_probe_expected_proj{};

        rhi::image_extent hzb_cull_probe_extent = {};
        std::uint32_t hzb_cull_probe_frame_slot = 0;
        std::uint32_t hzb_cull_probe_item_count = 0;
        std::uint32_t hzb_cull_probe_candidate_total = 0;
        std::uint32_t hzb_cull_probe_words = 0;
        std::uint32_t hzb_cull_probe_levels = 0;
        bool hzb_cull_probe_dumped = false;
        // Enable only after the image and performance acceptance checks pass.
        static constexpr bool gaussian_gpu_auto_enabled = true;
        /**
         * THE CHARACTER-FORWARD PASS (deren.engine.pass.character_forward): the same OPAQUE leaves a second time,
         * shaded by the toon pipeline and written OVER the deferred result at depth-EQUAL. It sits after the
         * transparent pass (a toon body drawn under a blended surface would be composited over, which is the
         * right order: the blend belongs on top) and before the resolve.
         */
        // called character_forward_pass, not character_forward_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> character_forward_pass = {};
        /**
         * THE SCREEN-SPACE DEPTH RIM (deren.engine.pass.toon_screen_rim): a fullscreen additive contour, right after
         * the surface it outlines and before the resolve. It has no separate frame - its parameters are the
         * pass's and its inputs are heap slots - so this array is only what the chain lookup fills.
         */
        // called toon_screen_rim_pass, not toon_screen_rim_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> toon_screen_rim_pass = {};
        /**
         * THE GAME-SHADER CHAIN'S DEPTH RIM (deren.engine.pass.game_toon_depth_rim): the SAME fullscreen additive
         * shape as the two rims above, gated by the game chain being the one drawing (`runtime::game_toon_active`)
         * rather than by the article's or Goo's feature name. A THIRD pass rather than a mode of either, for the
         * reason `feature_active` is asked once per name: the article's contour is off whenever a rewritten chain
         * draws and the Goo rim's constants are the Goo material table's, while this stage takes its colour/shape
         * from its parameters (the captured profile's rim, set through `set_toon_screen_rim`).
         */
        // called game_toon_depth_rim_pass, not game_toon_depth_rim_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> game_toon_depth_rim_pass = {};
        /// the scene frame's view of the per-slot segments (a member, so the span it hands the pass outlives it).
        /// The CONTRACT handles, not natives: `scene_frame::segment_buffer::buffer` is `rhi::command_buffer*`
        /// (the secondary is the caller's `shared_ptr`, and the frame carries the referenced pointer).
        deren::utility::vessel::vector<pass::segment_buffer> scene_segment_view = {};
        /// the colour formats the scene pass's secondaries inherit, in attachment order
        deren::utility::vessel::array<rhi::image_format, deren::engine::gbuffer_pass_attachment_count> scene_color_formats = {};
        // called taa_pass, not taa_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> taa_pass = {};
        bool taa_on = false; // [render] taa
        /**
         * WHETHER THE TOON CHARACTER STAGE IS SWITCHED ON. Default FALSE, and that default is the whole
         * contract of this feature's landing: with it off the pass's `feature()` answers inactive, the record step
         * never resolves or records it, and every frame is bit-for-bit what it was before the stage existed -
         * which is what the capture gate checks and what this project requires of a behaviour-visible
         * addition. `set_character_forward` is the only writer.
         */
        bool character_forward_on = false;
        /**
         * WHICH TOON CHAIN THE CHARACTER STAGE DRAWS WITH, SECOND OPT-IN (see @ref game_toon_pipeline_name and
         * `set_game_toon`): true = the game-shader model ported from the pinned MyZmdShaders sources
         * (`game_toon.slang`).
         *
         * THIRD MODEL, NOT A REPLACEMENT FOR `goo_toon_on`: the two answer "which reference does this run
         * draw with" separately, and a run that sets both gets `game_toon` with a one-time diagnostic (see
         * `make_character_forward_frame`) rather than two silently-ignored knobs. Keeping them separate is
         * what lets the cloth A/B hold the stage and the old model fixed while only this one moves.
         */
        bool game_toon_on = false;
        // The two blend weights are NOT here any more: they are the TAA pass's parameters now, set through
        // `set_taa` (which forwards them) and clamped by the pass - see vulkan.pass.taa::set_blend. What stays
        // here is the SWITCH and the jitter phase, because both are frame-loop state: the switch decides whether
        // the projection is jittered at all and which target the scene side writes, and the jitter index is the
        // Halton position the frame loop advances.
        std::uint32_t taa_jitter_index = 0; // position in the Halton sequence
        // The view-projection each swapchain image's history was rendered with. Remembered PER IMAGE on
        // purpose: with several swapchain images in rotation, "the previous frame's camera" is not what that
        // image's history was rendered with, and reprojecting against the wrong matrix is exactly what makes a
        // TAA history smear. It stays HERE rather than in the pass because the camera UBO is what reads it -
        // as `prev_view_proj`, which is where the motion vectors come from - while the pass is what writes it
        // (through `taa_pass::wrote_history`, the renderer updates it only for a frame that really resolved).
        deren::utility::vessel::vector<glm::mat4> image_view_proj = {};
        /**
         * @brief the host the pass record step talks to: the callbacks a stage needs, and the create-time facts
         * @note rebuilt per call (it is a struct of function pointers), so it carries no separate state; the
         *       context is this runtime, which is what the callbacks cast back to
         */
        [[nodiscard]] pass::pass_host make_pass_host() noexcept;
        /**
         * @brief the frame a pass is being recorded in: both counters, the generation's image count, the extent
         * @note `image_count` is the swapchain generation's count and NOT the image index - a pass that keeps a
         *       per-image descriptor family sizes it from the first and indexes with the second
         */
        [[nodiscard]] pass::frame_identity pass_frame() const noexcept;
        /// the bytes of a shader the app registered, by file name (empty when it did not)
        [[nodiscard]] std::span<std::uint8_t const> registered_shader(std::string_view name) const noexcept;
        /**
         * @brief run the HEAP-NATIVE probe once (see source/shaders/debug/heap_probe_comp.slang): the first pipeline in this
         * renderer with NO layout at all, its parameters through vkCmdPushDataEXT, reading a texture from the resource heap
         * through a sampler from the sampler heap
         * @param texture_slot the ABSOLUTE grid slot of the texture to sample (heap_slots::textures + an index)
         * @note it is a member rather than a free helper for the ordinary reason - it needs the device, the
         *       registered shaders and the heap - and it is called ONCE, at scene setup, in A separate command buffer
         *       separate: that is what makes it isolated. The answer is a line in the log, because the question it exists
         *       to answer ("does the native path work here?") cannot be answered by a picture until the whole frame
         *       is converted.
         */
        void run_heap_probe(std::uint32_t texture_slot) const;
        /**
         * @brief ONE probe's recording session, as a CONTRACT command buffer that is already recording
         *
         * WHY IT EXISTS (abi 22's escape-shrink batch): both probes used to hand-make their isolation out of the
         * escape - a `VkCommandPool` with `TRANSIENT`, one allocated `VkCommandBuffer`, a `VkFence`, a
         * `vkQueueSubmit` and a `vkWaitForFences` - every one of which named a device or a queue the contract
         * already exposes. The contract's `make_command_buffer` + `command_buffer::begin_recording` + `submit` +
         * `wait_idle` spell the same thing with no native handle at all, and the BACKEND picks the pool and the
         * queue family (which is why the two `VkCommandPoolCreateInfo`s that read the runtime's
         * `graphics_queue_family_index` are gone - the FIELD stays: `runtime.cpp` still publishes that family as a
         * device fact).
         *
         * `what` names the probe in the failure log (a probe that cannot record is a named line, never a silent
         * skip). Null means the session could not be opened, and the caller returns.
         */
        [[nodiscard]] rhi::shared_object<rhi::command_buffer> make_probe_commands(std::string_view what) const;
        /**
         * @brief hand a PROBE's command buffer to the queue, and answer whether the submit was accepted
         *
         * WHY THIS IS RAW, AND WHY IT IS NOT A CONTRACT BUG: `api_core::submit()` is spelled - in its contract
         * doc - for "the list `begin_commands()` handed out" (the FRAME's): the backend tracks which image is
         * presented and which semaphores are signalled, and it refuses a buffer it did not hand out for that
         * frame. A probe's buffer is isolated BY DESIGN, so it reaches the queue through the escape - the same
         * documented bucket as the host-visible barrier the graphics probe records. The WAIT stays the
         * contract's: `api_core::wait_idle()`, which is exactly what a probe that reads host memory needs, and
         * it is why no fence is created here (the file used to make one, submit with it and wait on it).
         *
         * THE MISSING VOCABULARY IS RECORDED, NOT WORKED AROUND SILENTLY: a `submit_nowait(existing buffer)`-shaped
         * contract verb would let both probes stop deriving a native handle and a queue. Until it exists, this is
         * the escape's, and the count of raw sites here is what says so.
         */
        [[nodiscard]] bool submit_probe_commands(rhi::command_buffer& commands) const;
        /**
         * @brief run the GRAPHICS half of the heap-native probe once (see source/shaders/debug/heap_probe.slang)
         * @param material_slot the ABSOLUTE grid slot of the material table the fragment stage reads; the caller
         *        runs it once with the right slot and once with a deliberately WRONG one, because a probe that can
         *        only say "fine" would pass every check
         * @param mesh_shader
         * @note the same question as run_heap_probe for the pipeline kind the frame is mostly made of: a
         *       heap-flagged, layout-less GRAPHICS pipeline whose fragment stage reads the heap. It renders the
         *       default material's base colour into a 4x4 target cleared to black first - so a white pixel can only
         *       have come from the shader - and reads it back.
         */
        /// @param material_slot @param mesh_shader when true the SAME probe runs through a MESH pipeline instead of a vertex
        /// one
        ///        (docs/mesh_shaders.md step 0): the same triangle, the same fragment stage, the same readback,
        ///        which is what makes the mechanism comparable in the log rather than through a screenshot
        void run_heap_graphics_probe(std::uint32_t material_slot, bool mesh_shader = false) const;
        /**
         * @brief the ONE create-time context every pass is built with
         *
         * It was a block inside `create_passes()` plus a copy per job (the MASK bake, the compute-skinning job) -
         * and a second copy of this struct is exactly how a per-pass entry point per job appears. One builder,
         * used by everything that constructs a pass, is what keeps that from growing back.
         */
        [[nodiscard]] pass::pass_context make_pass_context() noexcept;
        /**
         * @brief publish the resources a PASS may name, in the declaration layer's vocabulary
         *
         * Called once, before the passes are created: it is the renderer's half of the pass filter's registry
         * (`register_resource`), and it is what lets a job name a resource the renderer creates (the material
         * table, the bindless texture array, the per-slot skin matrices) instead of the renderer doing it through
         * an entry point per pass. Everything published here is
         * SESSION-STABLE by the filter's contract - created once, contents rewritten.
         */
        void publish_pass_resources();
        /// the samplers a declaration chooses between, in one place (see pass_context::samplers)
        [[nodiscard]] render_resource::shared::sampler_set shared_samplers() const noexcept;
        /// @brief whether the LIGHTING STAGE is in the flat render mode this frame, published by the chain's caller
        bool scene_unlit = false;
        /**
         * @brief fill this frame's shared constants (`pass::resolved_io::constants`) from the camera/light state
         *
         * Called once per frame, after `pace_and_acquire` has computed the camera record, the light UBO and the
         * fitted scene bounds - so every pass of that frame reads the same numbers the shaders see. It exists as
         * a function because it is the ONE place where `deren.engine.frame_constants` and `camera_ubo`/`light_ubo` have
         * to agree (the facts type deliberately does not include those, so that the pass framework keeps its
         * distance from `deren.vulkan.core`).
         */
        void update_frame_constants() noexcept;
        /**
         * @brief publish every resource that exists right now into `frame_resources`, in the declaration's
         *        vocabulary (`resource_id` + element + instance)
         *
         * Called once per frame before the first stage records: a per-swapchain-image view is a generation
         * object, an alias like `scene_color` is decided per frame (TAA or HDR), and the lazily created shadow
         * map only exists once the scene's resources do - so "this frame's resources" is the only honest publication
         * time. See `pass::resource_table` for why the table exists at all.
         */
        void publish_frame_resources();
        /**
         * @brief the differential check of the resource table against the resolver that just ran
         *
         * THE MIGRATION'S ORACLE: while a pass still has a hand-written resolver in this class, that resolver's
         * answer - the handles it put into `separate`, `targets`, `barrier_images` and `barrier_buffers` - is compared
         * against what the table answers for the SAME declaration entries. A mismatch is a table entry that is
         * wrong or missing, which is exactly the fact that has to be right before the resolver can be deleted;
         * it is logged (once per pass) rather than fatal, so a wrong entry can never change a frame while the
         * layering is being moved. The check becomes vacuous for a pass whose resolver is gone, which is the
         * point at which it has nothing left to disagree with.
         */
        void verify_resource_table(pass::frame_pass const& pass, pass::resolved_io const& io);
        /// create the TAA resolve's shared sampler if it does not exist (see create_passes for why it is
        /// made here rather than in a pipeline builder)
        /**
         * @brief resolve a pass's declaration into this frame's handles (the record step's `resolve` callback)
         * @return false when this frame cannot run the pass, which skips it WITHOUT recording anything
         * @note THE PER-PASS SWITCH IS GONE: this function fills the frame's shared constants and asks the pass
         *       to resolve its declaration (see `frame_pass::resolve`), so the table's contents and the
         *       frame's constants are all the renderer contributes. A pass cannot reach a resource its
         *       declaration does not name, and the renderer no longer knows which pass wants which image.
         */
        [[nodiscard]] bool resolve_pass(pass::frame_pass const& pass, pass::resolved_io& out);
        /** @brief the behaviour's mechanical part, before the pass records: bind the pipeline(s), resync the
         *         viewport. A pass cannot forget these because it does not do them */
        static void apply_pass_behaviour(pass::frame_pass const& pass, pass::resolved_io const& io);
        /**
         * @brief whether the pass whose DECLARATION is named @p name is ready to record (see `frame_pass::ready`)
         *
         * THE FIRST QUESTION THIS RENDERER ASKS IN THE CHAIN'S VOCABULARY instead of through a typed member.
         * Every feature answer used to read `deferred.pipeline_ready()`, `taa_resolve.pipeline_ready()` and ten more
         * like them; they now ask the chain by the name the declaration carries, which is the only key a renderer
         * handed a chain from OUTSIDE has - and "handed from outside" is where this layer is going (see
         * `deren.app.renderer`).
         * @note the frame's pipelines that no pass creates (the G-buffer's, the shadow fit's) are still the
         *       renderer's members, so a feature that needs one of those AND a pass's still reads both
         */
        [[nodiscard]] bool pass_ready(std::string_view name) const noexcept;
        /**
         * @ingroup runtime
         * @brief whether the TAA resolve runs this frame (enabled + deferred lighting + pipeline)
         */
        [[nodiscard]] bool taa_active() const noexcept;
        /** @brief the image the scene-side passes write into (the TAA input, or the HDR target) */
        /** @brief the sub-pixel jitter for a position in the Halton(2,3) sequence, in PIXELS */
        [[nodiscard]] static glm::vec2 taa_jitter_offset(std::uint32_t index) noexcept;
        /** @brief whether the opaque pass writes the G-buffer this frame (pipelines present + enabled) */
        // The opaque pass writes the G-buffer and the lighting stage shades it - the engine's only
        // scene path, so there is no flag for it. gbuffer_pass_active() reports whether the G-buffer
        // can run at all (its pipelines exist, and the debug view has its).
        [[nodiscard]] bool gbuffer_pass_active() const noexcept;
        /** @brief whether the lighting stage shades this frame (the G-buffer pass runs and the debug view is off) */
        [[nodiscard]] bool deferred_lit_active() const noexcept;

        /**
         * Per frame slot: the acceleration structure handle whose heap slot was last WRITTEN.
         *
         * WHY IT EXISTS, and it is a validation error rather than tidiness: the top level structure is rebuilt
         * every frame, and its heap descriptor is rewritten here - so a frame still in flight may be reading the
         * slot the write lands in. With two frames in flight the other slot's frame is routinely still running,
         * which is what made the write invalidate it: measured, 151 validation errors in a frame - the first one
         * naming that command buffer, the rest the cascade of calls on a buffer
         * the layer had already invalidated - and they appeared only when the frame rate was low enough for a
         * frame to still be in flight (which is why turning the demo lights on was what surfaced them).
         *
         * The guard is exact rather than a heuristic: the handle is what the heap slot HAS to carry, so
         * rewriting it with the same value is a no-op that costs a needless write, and rewriting it with a
         * different one is required. A structure REBUILT into a different buffer still writes here, which is
         * the rare case the project's other per-generation writes also accept.
         */
        /// the tier-1 handle written into each slot's heap range last (tier-1 since abi 26: the object, not a
        /// narrowed `VkAccelerationStructureKHR` - comparing objects is what the "only when it changes" guard does)
        deren::utility::vessel::vector<deren::promise::rhi::acceleration_structure*> rt_binding_written = {};

        /** @brief the swapchain was rebuilt: drop everything that pointed at the old generation
         *         (the debug overlay's backend, whose views are gone) */
        void on_swapchain_recreated();

        /**
         * @brief release every view this runtime made over a presentation image.
         *
         * CALLED BEFORE EVERY SWAPCHAIN REBUILD, and that ordering is the whole reason this exists: the
         * rebuild destroys the swapchain and its images, and a view of an image that is gone must not
         * exist when that happens (the contract states the caller's duty; the backend's `recreate()`
         * cannot do it for a caller it does not track). The wait is part of the release rather than left
         * to the caller: the frame these views were made for may still be executing, and a view must not
         * be destroyed while a submitted command buffer references it. A rebuild is rare, so a
         * device-wide wait here costs nothing measurable.
         */
        void release_frame_swapchain_views() noexcept;

        // ---- THE RENDER CHAIN'S PER-IMAGE TARGETS THE ENGINE CREATES (③-D/E A1) ------------------------
        //
        // WHAT MOVED AND WHY: `core::create_render_targets()` used to create these inside the backend, one
        // per swapchain image. The engine creates them now through the contract
        // (`create_image` / `make_view`): a resource the renderer drives must not be born inside the module
        // the renderer loads by name, and `on_swapchain_recreated()` is what rebuilds the whole chain.
        //
        // WHAT DID NOT MOVE: every number. The extent is the frame's render extent, the format is the
        // shared module's `deren::engine::render_layout::hdr_format`, and the flags are exactly the usage bits the backend's
        // creation loop asked for - so the images, their heap descriptors and the picture are the same.
        //
        // ONE PER SWAPCHAIN IMAGE, indexed by the image index ACQUIRE returned: `rhi::max_swapchain_images`
        // is the contract's bound and the array size, the backend refuses a driver that reports more (its
        // the panic), and the engine never indexes past the bound.
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            taa_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            taa_history_image_views = {};
        // THE SCENE'S TWO FULL-RESOLUTION TARGETS, one per swapchain image (③-D/E A1.3): the HDR target the
        // lighting stage (or the TAA resolve) writes and the whole post chain samples, and the display-referred
        // (FXAA input) target the composite writes and FXAA samples. Both at the frame's render extent in
        // `deren::engine::render_layout::hdr_format`; the HDR one carries TRANSFER_SRC as well, because the TAA resolve copies
        // the frame it wrote there into the history image and the screenshot read-back copies out of it (vkCmdCopyImage needs
        // the flag on the image copied FROM).
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images> hdr_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            hdr_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images> ldr_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            ldr_image_views = {};
        // THE G-BUFFER CLUSTER, one set per swapchain image (③-D/E A1.4): the three stored surface targets (in
        // `deren::engine::render_layout::gbuffer_formats` order, single-sampled because a G-buffer cannot be multisampled
        // without per-sample shading - that trade is what makes TAA the anti-aliasing), the motion-vector target, the TAA
        // working image (the scene colour the resolve reads) and the G-buffer pass's depth image. The depth is created through
        // the contract's `depth` ROLE: which concrete depth format a device serves is the backend's capability question, and
        // the backend resolves the role to the format it always used.
        deren::utility::vessel::array<
            deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>,
            deren::engine::render_layout::gbuffer_target_count>
            gbuffer_images = {};
        deren::utility::vessel::array<
            deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>,
            deren::engine::render_layout::gbuffer_target_count>
            gbuffer_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images> velocity_images =
            {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            velocity_image_views = {};
        /// the visibility buffer (V0.1b): per swapchain image, the id the raster wrote and the resolve samples
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            visibility_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            software_depth_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            software_id_images = {};
        /// depth now (it is the opaque producer, so the depth it clears/writes is the one the lighting stage samples),
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            visibility_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            software_depth_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            software_id_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            scene_color_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            scene_color_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>
            gbuffer_depth_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>
            gbuffer_depth_image_views = {};
        /**
         * THE PRESENTATION IMAGE'S VIEWS, ONE PER FRAME SLOT (③-D/E step 2), and the reason the engine
         * has to make them at all.
         *
         * THE BACKEND CREATES THE SWAPCHAIN'S IMAGES, and the contract hands the frame's image out as a
         * view (`api_core::frame_image()`, abi 13/16): `image::make_view()` on it is what turns
         * it into a shared `image_view` (abi 16 item B), which is the handle a render target needs. The
         * pass framework reaches every render target through `resolve_declaration`'s `find()`, so the
         * `resource_id::swapchain_image` family is published from here - instance by instance, for the
         * image index the frame acquired, because that is the image the presentation passes render into.
         *
         * ONE PER SLOT RATHER THAN ONE: the view a recorded frame references has to stay valid until that
         * frame's submission has completed, and a slot's next frame runs after its timeline was
         * waited (`wait_and_acquire()`), so replacing THIS slot's view is safe and replacing the other
         * slot's would not be. Released for good by `release_frame_swapchain_views()` before any swapchain
         * rebuild: a view of a presentation image must not outlive it, and the rebuild destroys the
         * images.
         */
        deren::utility::vessel::array<rhi::unique_object<rhi::image_view>, rhi::max_frames_in_flight> frame_swapchain_views =
            {};
        // THE HALF-RESOLUTION CHAIN, one set per swapchain image (③-D/E A1.5): the stochastic punctual
        // lighting trio - the raw estimate (STORAGE for the compute pass that writes it, SAMPLED for the
        // lighting stage that adds it) and the temporal accumulation (the same pair PLUS TRANSFER_SRC, because
        // the next frame's history is copied FROM it) and that history (TRANSFER_DST | SAMPLED, written only by
        // that copy) - all at `max(1, render/2)`; and the four-level bloom chain, each level at
        // `max(1, render >> (level + 1))`, the levels packed in the grid `heap_image_capacity` apart. The level
        // count comes from the shared module now, for the reason `deren::engine::render_layout::hdr_format` lives there
        // (A1.0/A1.5).
        deren::utility::vessel::array<
            deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_swapchain_images>,
            deren::engine::render_layout::bloom_level_count>
            bloom_images = {};
        deren::utility::vessel::array<
            deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_swapchain_images>,
            deren::engine::render_layout::bloom_level_count>
            bloom_image_views = {};
        // THE FURNACE MODE'S CONSTANT ENVIRONMENT (③-D/E A1.6): ONE 1x1x6 cube, device-wide rather than
        // per-image - the furnace verification mode points the IBL bindings at it as the constant environment
        // (level 1.0), and the unloaded-IBL path uses it as the type-correct CUBE placeholder. Its view covers
        // ALL SIX faces, which is the range that makes the backend answer a CUBE view for a `cube_compatible`
        // image: the same derivation the heap path uses, so this group adds no contract vocabulary.
        rhi::shared_object<rhi::image> furnace_cube_image = {};
        rhi::shared_object<rhi::image_view> furnace_cube_view = {};
        // THE ONE PER-FRAME-SLOT GROUP (③-D/E A1.2): the ray-traced sun visibility, one image per FRAME SLOT
        // - the rays are traced once per frame, not once per swapchain image (that reasoning moves here with
        // the creation). At the frame's render extent, R16F (one visibility factor per pixel), STORAGE for
        // the compute pass that writes it and SAMPLED for the lighting stage that multiplies the sun term by
        // it. ITS LIFETIME IS STILL THE GENERATION'S: the count is the ring's, but a resize moves the render
        // extent it is created at, which is why it is rebuilt in the same function as the per-image groups.
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_shadow_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_shadow_image_views = {};
        // ... and the reflection lane's per-frame-slot pair: HDR radiance in rgb, hit distance in a.
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_image_views = {};
        // the reflection denoiser's per-frame-slot images, in the output-target order (18..25)
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_denoised_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_denoised_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_reprojected_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_reprojected_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_average_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_average_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_average_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_average_history_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_moments_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_moments_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_moments_prefiltered_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_moments_prefiltered_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_moments_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_moments_history_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_surface_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_surface_history_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_depth_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_depth_history_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_prefiltered_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_prefiltered_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_denoised_history_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_denoised_history_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_surface_current_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_surface_current_image_views = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image>, rhi::max_frames_in_flight>
            rt_reflection_depth_current_images = {};
        deren::utility::vessel::array<render_resource::instances::view<rhi::image_view>, rhi::max_frames_in_flight>
            rt_reflection_depth_current_image_views = {};
        /// (re)create the render-chain targets the engine creates: the previous generation is RELEASED first (a
        /// view goes before its image - the view-before-image lifetime rule), then each group is created
        /// at the current render extent and its heap descriptor(s) written - one set per swapchain image for
        /// the per-image groups, one per FRAME SLOT for the ray-traced visibility. Generation 0 and every
        /// later generation both call this, so the two paths cannot drift.
        void create_render_chain_targets();

        // ---- post-processing: HDR scene target -> exposure + ACES + gamma -> swapchain ----
        // THE CHAIN'S GPU MATERIAL, THE PUSH BLOCK'S SHAPE AND THE FXAA PIPELINE ARE ALL PASSES' NOW
        // (deren.engine.pass.post, deren.engine.pass.fxaa): the composite's two pipelines are the passes', the push block's
        // type lives with the passes that push it (this class fills a VALUE of it per frame, in the resolvers),
        // and FXAA's pipeline is its pass's. What is left here is the two samplers the pass context hands over
        // and the values themselves.
        // FXAA state: enabled + the two knobs the shader takes (see pass::post_push_constants)
        bool fxaa_on = false;
        float fxaa_subpixel = 0.75f;
        float fxaa_edge_threshold = 0.166f;
        // A second sampler for the composite's GI upsample: the GI image, the G-buffer depth and the
        // G-buffer normal are all read AT exact texel centres and must not be interpolated (averaging
        // two depths invents a surface between them, which is exactly what an edge-aware test must not
        // see). Everything else in the post chain wants the linear one above.
        // Whether the composite upsamples the GI bilaterally or with the plain bilinear fetch (see
        // pass::post_push_constants::gi_upsample). On by default; false exists for measurement.
        // The post chain's sets are gone with every other set in this renderer: the composite, the bloom levels
        // and FXAA read their images through the frame's heap.
        // per-stage render toggle: whether the shadow pass actually records this frame. Shadow off
        // skips the depth pass (the shadow map is cleared to fully-lit so the main pass samples "no
        // shadow"). Defaults on.
        bool shadow_enabled = true;

        // ---- directional shadow mapping (scene block slot 7 light UBO + binding 8 shadow map) ----
        // Shadow map edge length in texels ([render] shadow_map_size). A MEMBER, not a constant,
        // because M7 surfaced it as a config knob - every user of it (the layered image, the depth
        // pass's rendering instance + pipeline viewport, the light UBO's texel size and the fit)
        // reads this value at creation time. Startup-only: set_shadow_map_size() before the scene
        // import (like set_shadow_cascades, the resources are created when the first scene set binds
        // them); changing it afterwards would need the image, the views and the descriptor rewritten.
        std::uint32_t shadow_map_size = 2048;
        // Layers currently in shadow_images: one per ACTIVE cascade (see create_shadow_resources).
        // Tracked separately from shadow_cascades because shrinking the count keeps the layers that are
        // already allocated - only growing it costs a rebuild.
        std::uint32_t shadow_allocated_layers = 0;
        // Frame limiter (see set_max_fps): the instant the next frame may start, advanced by exactly one
        // period per frame so a slow frame resyncs instead of banking debt (which would show up as a
        // burst of catch-up frames) and a fast one does not drift.
        double max_fps = 0.0;
        std::chrono::steady_clock::time_point next_frame_deadline = {};
        // Cascaded shadow maps: ONE 2D-array depth image per frame slot (while slot A is in flight,
        // slot B already rewrites its map, so the two never race on the same image), with
        // shadow_cascades layers - each layer fitted to its sub-range of the camera view.
        // Rendering goes through the per-layer views (one cascade = one dynamic rendering instance),
        // sampling through the array view (the fragment shader picks its cascade per pixel).
        deren::utility::vessel::vector<render_resource::instances::view<rhi::image>> shadow_images = {}; // layered depth images
        deren::utility::vessel::vector<render_resource::instances::view<rhi::image_view>> shadow_array_views =
            {}; // 2D ARRAY views (sampled)
        deren::utility::vessel::vector<deren::utility::vessel::vector<render_resource::instances::view<rhi::image_view>>>
            shadow_layer_views = {}; // per slot: one 2D view per cascade
        // Active cascades (1 = exactly the single-shadow-map behavior; [render] shadow_cascades) and
        // the fraction of a cascade's range over which the shader blends into the next one.
        render_resource::instances::resource_snapshot shadow_resource_view;
        bool cluster_window_open = false;
        bool post_graph_drew_frame = false;
        bool main_graph_frame = false;
        // Whether THIS frame's cluster sort is recorded by the composed graph (frozen with main_graph_frame):
        // true only when the frame is graph-eligible AND its two managed cluster buffers resolved.
        bool graph_cluster_frame = false;
        // Whether THIS frame's cascaded-shadow pass is recorded by the composed graph: true only when the frame
        // is graph-eligible AND the pass actually runs this frame (the maps are not reused) AND the map resolved.
        bool graph_shadow_frame = false;
        // Whether THIS frame's TAA resolve (and its history copy) is recorded by the composed graph.
        bool graph_taa_frame = false;
        // Whether THIS frame's G-buffer debug view is recorded by the composed graph (it REPLACES the lighting lane
        // on such a frame, which is why the eligibility asks for the G-buffer pass rather than the lighting stage).
        bool graph_debug_frame = false;
        // Whether THIS frame's ray-traced shadow pass is recorded by the composed graph (RT stage 2b): the lane declares
        // the visibility image's storage write from the ray-tracing stage and the lighting lane declares the sampled
        // read, so the graph carries the write -> hand-off pair the pass's removed legacy record issued.
        bool graph_rt_frame = false;
        /// the reflection's graph frame: separate from `graph_rt_frame` because the two ray-traced features
        /// have independent switches (a frame may trace reflections with the cascaded shadows still running)
        bool graph_rt_reflection_frame = false;
        // Per swapchain image: whether the TAA history image has been transitioned to sampled at least once (by
        // either path). The graph can only import "defined contents in a KNOWN layout", so its first use of a
        // history image needs the one transition the removed legacy pass issued for itself - and the invariant every frame
        // relies on is that the history is sampled whenever the graph starts.
        deren::utility::vessel::vector<bool> taa_history_initialized = {};
        // Whether the two STATICALLY BOUND descriptor images (the ray-traced visibility image and the MegaLights
        // resolve image) have had their one layout initialization this GENERATION. The deferred lighting descriptor
        // set keeps them bound even when the eligibility predicated their producers out, and the graph cannot
        // declare a read of contents that are undefined by design - so the runtime performs that single transition
        // once per generation (the same boundary rule the TAA history's first use follows) instead of once per
        // frame, which is what the migration rule's "no second place issues the barrier" is about.
        bool inactive_descriptor_images_seeded = false;
        bool main_graph_reported = false, main_graph_not_ready_reported = false;
        resource_handle<rhi::image> post_graph_output;
        bool bloom_graph_pending = false;
        rhi::error bloom_graph_error = rhi::error::ok;
        using bloom_generation = render_resource::instances::generation;
        using weak_bloom_generation = std::weak_ptr<bloom_generation const>;
        // Generation identity survives an unrelated output-family rebuild and never confuses
        // recycled allocator handles. Expired generations are removed at the next graph boundary.
        deren::utility::vessel::map<weak_bloom_generation, deren::utility::vessel::array<bool, rhi::max_swapchain_images>,
                                    std::owner_less<weak_bloom_generation>>
            bloom_graph_states;
        deren::utility::vessel::array<std::shared_ptr<bloom_generation const>, 5> bloom_graph_pending_generations{};
        deren::utility::vessel::array<deren::utility::vessel::vector<std::shared_ptr<void const>>, rhi::max_frames_in_flight>
            frame_graph_attachments;
        std::uint32_t cluster_attachment_slot = 0;
        // Slots keep even failed recordings/submissions conservatively until paced again.
        deren::utility::vessel::array<deren::utility::vessel::vector<std::shared_ptr<resource_cluster const>>,
                                      rhi::max_frames_in_flight>
            frame_resource_clusters;

        deren::utility::vessel::array<render_resource::instances::resource_snapshot, rhi::max_frames_in_flight>
            submitted_resource_views{};
        deren::utility::vessel::array<render_resource::instances::resource_snapshot, rhi::max_frames_in_flight>
            submitted_fallback_views{};
        std::uint32_t shadow_cascades = 1;
        float shadow_cascade_blend = 0.1f;
        bool shadow_cascade_logged = false; // one-time per-cascade texel-density log
        // one-time log for the shadow-caster switch (see begin_recording): scenes over
        // full_scene_shadow_leaf_limit draw a culled subset instead of every leaf - say so once
        // instead of silently changing behavior
        bool shadow_heuristic_logged = false;
        // Light UBO (scene block slot 7): ONE host-visible buffer per frame slot, like the
        // camera UBO - each slot's scene set points at its buffer, so the per-frame host
        // write into the paced slot's copy can never race a frame still in flight on the other
        // slot. CPU-side light_state mirrors the content: enable_shadows() fills it once,
        // set_shadow_enabled() flips its flag, and pace_and_acquire() copies it into the paced
        // slot's buffer next to the camera UBO - arbitrary-time calls (GUI callbacks included)
        // never touch mapped memory directly.
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> light_buffers = {};
        render_resource::instances::resource_snapshot light_resource_view;
        std::unique_ptr<light_ubo> light_state = std::make_unique<light_ubo>();
        // THE HEAD FRAMES (scene block slot 749), the same per-frame-slot arrangement as the light UBO above and
        // for the same reason: on a model whose head TURNS these three vectors change every frame, so a frame in
        // flight must not read a buffer the next frame is rewriting. `head_states` is the CPU-side value and
        // `set_head_basis` is the only thing that writes it; pace_and_acquire copies the whole array into the paced
        // slot.
        //
        // ONE ENTRY PER GAME-TOON CHARACTER: the character stage draws a list of leaves, so a single frame-wide head
        // frame would shade every character's face against the first character's head. A character's index is
        // carried in the separate high bits primitives' push flags; entry 0 is the single-character path.
        //
        // IT IS INITIALISED TO THE REFERENCE'S FALLBACK FRAME rather than to zeros, which is what a scene that
        // never calls set_head_basis gets: zero vectors would reach the sigmoid's `atan2` and produce NaNs, i.e.
        // a face that is black or flickering instead of one shaded by the fallback.
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> head_buffers = {};
        render_resource::instances::resource_snapshot head_resource_view;
        deren::utility::vessel::array<render_resource::instances::resource_snapshot, pass::output_targets_pass::resource_count>
            output_resource_views;
        deren::utility::vessel::array<head_ubo, max_game_toon_characters> head_states = {};
        // linear exposure scale applied before tonemapping; copied into light_state.light_count.y
        // (the light UBO's first unused lane) right before the per-frame UBO upload, and pushed to
        // the shading stages apply through the scene layout's push-constant range (see
        // record_main_segment)
        float exposure_scale = 1.0f;
        float tone_mapping = 0.0f;
        float bloom_intensity = 0.0f;
        float bloom_threshold = 0.6f;
        // cel/toon shading: quantization steps (0 = plain PBR) and the band edge softness;
        // copied into light_state.light_count.z/w every frame like the exposure lane
        float toon_steps = 0.0f;
        float toon_softness = 0.15f;
        // a scale on the sun (runtime::set_sun_intensity); the furnace mode forces the lane to 0 regardless
        float sun_intensity = 1.0f;
        // THE SUN'S DIRECTION (runtime::set_sun_direction), pointing FROM the surface TOWARD the sun and
        // unnormalized. It is the one source the light UBO is built from (`make_directional_light_ubo`), so
        // changing it moves the shading, the shadow cascades and - through the UBO's `light_dir`, which
        // `sky.glsl` reads - the disc in the sky together. The default is the historic hard-coded vector.
        glm::vec3 sun_direction = glm::vec3(0.3f, 1.0f, 0.5f);
        // bloom parameters (see set_bloom): blend weight into the HDR image and the bright-pass
        // threshold subtracted in linear space (0 intensity disables the effect)

        // F12 screenshot request: set edge-triggered by poll_events, consumed by the caller
        // (see consume_screenshot_request / acquire_current_frame_image)
        bool screenshot_requested = false;
        bool screenshot_key_down = false;
        std::optional<camera_ubo> camera_override;
        bool camera_override_changed = false;
        bool radiance_requested = false, radiance_recorded = false, radiance_ready = false;
        rhi::shared_object<rhi::buffer> radiance_readback;
        rhi::image_extent radiance_extent{};
        // Read-back copy of the presented image, recorded INSIDE the frame's command buffer
        // (end_recording, right before the present transition) while the swapchain image is still
        // in use by the app. The old path transitioned the image after vkQueuePresentKHR, which the
        // spec forbids - the presentation engine has it by then (validation: "performs a layout
        // transition on presentable VkImage ... but the image has not been acquired").
        // screenshot_pending = a copy was recorded and is ready to be read once the submit lands.
        bool screenshot_pending = false;
        // one-time log for "this surface cannot do screenshots" (see end_recording's copy_image_to_buffer
        // result)
        bool screenshot_unsupported_logged = false;
        // THE LANE GRAPH'S TWO FRAME FLAGS. `graph_recorded` says record_graph() opened the frame and
        // end_recording() may close it (a graph that refused the frame leaves it false, so the close has
        // nothing to finish). `post_wrote_swapchain` says the graph's post chain actually wrote the
        // swapchain image this frame - a frame that never got that far must not be read back by the
        // screenshot path, and the image's use at the start of the frame depends on it.
        bool graph_recorded = false;
        bool post_wrote_swapchain = false;
        // S2 BATCH 2: WHAT IS LEFT HERE IS ABOUT THE FRAME, NOTHING ABOUT THE BUFFER. The staging pointer
        // and the record-time extent used to live here because the recorded copy wrote into a buffer this
        // runtime kept; the copy is now recorded through the contract's recording surface and the bytes
        // are read from the BACKEND's slot (core::frame_readback_buffer()), so the frame's state is
        // the one-shot flags above and nothing else.
        bool shadows_enabled = false; // true after enable_shadows() (light UBO filled + pipeline ready)
        // live-tunable depth bias of the shadow pass (dynamic state, set per frame before the
        // depth-only draw): slope-scaled bias removes acne on angled surfaces, the constant
        // factor adds a fixed push; tune from the debug gui when a model shows acne/peter-panning
        float shadow_depth_bias_constant = 0.0f;
        float shadow_depth_bias_slope = 1.5f;
        float shadow_depth_bias_clamp = 0.0f;

        // ---- clustered light culling (M5) ----
        // THE PASS (deren.engine.pass.cluster) creates the pipeline AND the two
        // buffer barriers its writes need; the renderer keeps the grid's dimensions (they come from the
        // swapchain extent) and hands the cluster count over in the pass's frame. Optional: without the shader
        // (or with clustering off) shade_surface() falls back to the brute-force loop, which is exactly what the
        // clustered path is verified against.
        // called cluster_pass, not cluster_stage: the local of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::array<pass::frame_pass*, 1> cluster_pass = {};
        // Per-cascade shadow recording buffers (one per cascade per frame slot), each with its own
        // command pool. The cascade tasks run CONCURRENTLY on the task pool, and a VkCommandPool is not
        // thread safe, so they may not share one - the same rule the main-pass workers already follow,
        // and now the same mechanism (the wrapper carries the pool). secondary_command_buffers stores the
        // slot-scoped secondaries the primary thread records alone (transparent).
        deren::utility::vessel::vector<deren::utility::vessel::vector<rhi::mergeable_command_buffer_ref>> shadow_recording = {};
        // Reused task scratch: the frame builds its task batches into these vectors every frame, so
        // they are members with clear() (capacity kept) instead of a fresh heap allocation per frame
        // (M9 overhead trim: a per-frame allocation plus one std::function per task is a few
        // microseconds of a ~0.35 ms frame on a light scene).
        deren::utility::vessel::vector<std::function<void()>> shadow_task_scratch = {};
        // Shadow-map reuse (M9): the maps depend on the fitted cascade matrices AND on where the
        // casters actually are, so a slot may skip the pass only when BOTH are unchanged since that
        // slot last rendered. The fit half is a counter bumped by every real refit and by the shadow
        // toggles; the geometry half is a hash of the casters' world matrices, computed per frame -
        // an animated/deformed/programmatic scene changes it (the fit cache does NOT, which is exactly
        // the trap the animated-Fox test caught), while a static scene repeats it.
        std::uint32_t shadow_content_version = 1;
        deren::utility::vessel::array<std::uint32_t, rhi::max_frames_in_flight> shadow_rendered_version = {};
        deren::utility::vessel::array<std::uint64_t, rhi::max_frames_in_flight> shadow_rendered_models = {};
        // The other half of geometry changed: a SKINNED caster keeps a constant push.model, its
        // pose lives entirely in the joint matrices the vertex shader reads, so those are hashed at
        // upload instead (set_skin_matrices). Morph targets have no upload hook at all - the caller
        // writes into morph_scratch() directly - so handing that scratch out bumps a revision and
        // conservatively blocks reuse. The animated Fox is the regression test for the first half:
        // hashing push.model alone left it with a frozen shadow map.
        std::uint64_t skin_matrix_hash = 1469598103934665603ull;
        // ATOMIC because morph_scratch() is reached from the animation controller's sampling
        // fan-out, i.e. from several task-pool workers at once (animation::controller::update ->
        // backend::morph_scratch_active -> runtime::morph_scratch). A plain counter there is an
        // unsynchronized read-modify-write (UB, and a lost increment on top), and this value feeds
        // shadow_geometry_signature() - so a lost bump keeps a stale shadow map for a frame, which
        // is exactly the failure the revision exists to prevent. Relaxed is enough: it is only ever
        // compared for inequality, never used to publish other data.
        std::atomic<std::uint32_t> morph_revision = 0;
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> cluster_count_buffers =
            {}; // per slot: one uint per cluster
        render_resource::instances::resource_snapshot cluster_resource_view;
        bool scene_heap_buffers_published = false;
        deren::utility::vessel::vector<render_resource::instances::view<rhi::buffer>> cluster_index_buffers =
            {};                            // per slot: cluster_light_capacity uints per cluster
        bool clustered_lights = true;      // set_clustered_lights()
        std::uint32_t cluster_tiles_x = 0; // active grid this frame (from the extent)
        std::uint32_t cluster_tiles_y = 0;

        // shared CPU worker pool for frame-time parallel stages (run_tasks). Sized to the
        // machine (hardware_concurrency()/4, floor 1) instead of per-consumer pools; tasks
        // are grouped by priority so each consumer waits only for its group. Declared
        // before the scene/pipeline state so the pool outlives what tasks may touch (destructor
        // order is reverse declaration: pipelines etc. go first, the pool joins last).
        // The width is init_utils::default_task_pool_threads(), which carries the measurement
        // that decided the quarter (see source/backends/vulkan/init_utils/init_utils.cppm).
        /// THE POOL WIDTH IS THE HOST'S DECISION (the boundary ruling: the backend does not recommend
        /// thread counts). hardware_concurrency() / 4 - a QUARTER, not a half: measured on a 16-thread
        /// machine, hw/2 cost 11-12% fps (822 -> 735 forward, 1706 -> 1497 unlit) and lengthened the
        /// shadow sub-phase (0.61 -> 0.65 ms) - the recording stages are not worker-starved at hw/4,
        /// and more workers only add wake/join, cache and driver-side recording contention. Kept as a
        /// documented negative result so the experiment is not repeated.
        [[nodiscard]] static std::int32_t default_task_pool_width() noexcept;

        deren::utility::thread_pool task_pool = deren::utility::thread_pool{runtime::default_task_pool_width()};

        // Guards the pipeline registry below (pipelines / default_pipeline_name):
        // parallel recording workers read it through render_environment's binder (shared locks,
        // concurrent), while make_pipeline / set_default_pipeline / resize resync write it
        // (unique lock). A reader/writer lock because reads vastly outnumber writes. Mutable so
        // const accessors (get_pipeline, the env construction inside the const record steps)
        // can take shared locks. The scene tree, per-frame vectors and camera state are NOT
        // guarded: they are only touched on the frame thread or inside run_tasks' synchronous
        // windows, so locking them would only add hot-path cost.
        mutable std::shared_mutex access_mutex;
        // string keys (not string_view): the runtime stores the pipeline names, so lookups
        // stay valid regardless of the caller's storage lifetime. std::less<> enables heterogeneous
        // lookup, so the string_view-based API (get_pipeline / ...) still works without
        // constructing a deren::utility::vessel::string per call.
        deren::utility::vessel::map<deren::utility::vessel::string, pipelines::pipeline_handle, std::less<>> pipelines;
        // NOTE: there used to be a `deren::utility::vessel::deque<deren::utility::vessel::string> pipeline_names` here,
        // "mirroring the pipelines map" so a stable pointer could be handed to render_environment::available. That API does not
        // exist (the recording workers ask the binder by name), so the deque was written by every make_pipeline() and never
        // read. Removed rather than left as a promise. name of the runtime's default pipeline: primitives with DEFAULT
        // semantics (empty pipeline_name) draw with it. Set implicitly to the FIRST created pipeline, or explicitly via
        // set_default_pipeline(); the shadow pass never consults it (its env default is the shadow pipeline).
        deren::utility::vessel::string default_pipeline_name = {};
        // Scene storage: a scene tree of nodes with local transforms + children; every primitive
        // (normal_draw_primitive / instanced_draw_primitive) lives in a node's primitive leaf. The frame
        // record phase walks the tree once per frame: update_world() accumulates world matrices into each
        // leaf (primitive::set_world -> push.model), then each pipeline draws the leaves bound to
        // it (primitive::draw stays polymorphic). This replaces the old flat per-pipeline primitive list.
        //
        // THE TREE IS THE CALLER'S (set_scene() binds it). The caller must keep the
        // tree valid while the runtime is in use and destroy it BEFORE the runtime (the leaves release
        // their GPU resources through this runtime's vma allocator on destruction). Declaration order in
        // the caller (scene after runtime) gives that order automatically.
        scene_tree::scene* bound_scene = nullptr; // the caller's scene; the runtime renders it
        // conservative radius of the bound scene around the camera target / scene center
        // (set by enable_shadows, which receives it). The camera projection far plane uses it
        // (make_orbit_camera_ubo) so zooming in never clips the scene's far side.
        // The `_extent_` infix is here because enable_shadows()'s parameter is called
        // scene_radius: a member of the same name would be hidden by it there (MSVC /W4
        // C4458, an error under /WX).
        float scene_extent_radius = 100.0f;
        // optional whole-scene transform applied on top of every root before local transforms
        // (programmatic grouping / demo rotation; identity by default = no visual change)
        glm::mat4 scene_transform = glm::mat4(1.0f);
        // frustum culling of the main pass (BVH over per-leaf world AABBs vs the camera frustum);
        // enabled by default, disable for verification / debugging
        bool frustum_culling = true;
        // culling caches: the BVH is rebuilt only when the scene changed (bvh_dirty), and the
        // culled result is reused while neither the scene nor the camera moved. cull_bvh stores
        // the last built tree (world AABBs are captured at build time and stay valid as long as
        // the scene is unchanged: update_world rewrites the same matrices each frame).
        //
        // Liveness contract (why the raw primitive const* inside the BVH / cull_visible can
        // never dangle): every scene mutation that removes or adds leaves -
        // make_primitive / make_instanced_primitive, import, set_scene,
        // and scene_changed() for callers editing get_scene() directly - sets bvh_dirty. The
        // next begin_recording() then (1) recollects frame_leaves_buffer from the CURRENT tree, (2)
        // destroys the old cull_bvh (its stale leaf pointers die with it) and rebuilds from
        // those fresh leaves, and (3) re-runs the cull so cull_visible also drops dead leaves.
        // Between frames the caches are never touched, so a leaf removed mid-frame is safe as
        // long as the removal went through an API that sets bvh_dirty (or the caller invoked
        // scene_changed()). Callers editing the tree behind the runtime's back must call
        // scene_changed() after every structural change or the BVH/cull_visible can outlive a
        // destroyed leaf.
        //
        // Static bounds only in the BVH: its boxes are the local AABBs captured at upload/import,
        // so a skinned/morphed primitive is never inserted into it. A skinned leaf is tested
        // separately against a conservative posed bound (skin matrices unioned over its joint
        // block); a morph-only leaf has no such bound and stays always visible. The posed result
        // is cached like the camera result but is invalidated when skin_matrix_hash changes.
        std::optional<deren::utility::bvh<primitive>> cull_bvh = std::nullopt;
        bool bvh_dirty = true;                                              // scene structure/transforms changed -> rebuild
        deren::utility::vessel::vector<primitive const*> cull_visible = {}; // last culled result (main-pass set)
        std::uint64_t cull_skin_hash = 0;                                   // skin pose cull_visible was built against
        // camera identity for result reuse: yaw, pitch, distance, target.xyz (7 floats)
        deren::utility::vessel::array<float, 7> camera_key = {};
        bool camera_moved = true; // camera key differs from the last cull frame
        // THE FRAME'S PRIMARY COMMAND BUFFERS ARE NOT THIS CLASS'S ANY MORE (abi 15). They are the CORE's
        // (`core::frame_command_buffers`), the contract hands out the frame's recording view
        // through `begin_commands()` exactly as it did, and this runtime takes the contract handle for the
        // frame's buffer from `frame_command_buffer()` below and the RAW handle it records with from
        // `native_frame_commands()`. The span that used to alias the core's container is gone with the type
        // it named.
        // per-slot secondary command buffers for pass recording (stage 2/3 of parallel
        // recording):
        //   - shadow: one shadow-pass CB per frame slot (single segment; the depth-only pass
        //     shares one pipeline, so further splitting buys little - stage 2)
        //   - gui: one overlay CB per frame slot (stage 2)
        //   - transparent: one CB per frame slot for the alpha-blended leaves - recorded on the
        //     PRIMARY thread after the opaque segments (transparent leaves are usually few and
        //     order-sensitive, so they do not join the parallel fan-out), executed last before
        //     the gui overlay so blends compose over the opaque depth
        //   - main: SEGMENT secondaries per frame slot (stage 3): the main pass splits its
        //     visible leaves into up-to-SEGMENT contiguous ranges, each recorded on a pool
        //     worker and executed in order. SEGMENT is sized to the task pool (see
        //     record_main_drawcalls), so the GPU can read all secondaries while the slot's
        //     primary executes - they share the primary's lifetime (reused after the slot's
        //     timeline wait, no per-frame allocation, no pool lock).
        // The slot-scoped secondary the primary thread records alone (the alpha-blended pass), plus
        // the per-cascade shadow buffers and the main-pass segments that live elsewhere:
        //  - shadow: one buffer of its own PER CASCADE PER SLOT (see shadow_recording), because the
        //    cascades record concurrently on the task pool and a VkCommandPool is not thread safe;
        //  - main: SEGMENT secondaries per frame slot (stage 3), one per task-pool worker, in
        //    main_segments.
        // This enum used to reserve shadow_0..shadow_3 and gui as well; all five had stopped being
        // recorded by the time the shadow pass moved to per-cascade pairs and the overlay started
        // recording inline, so they were five command buffers allocated and freed per slot for
        // nothing. It is one entry now - the secondaries that are really used.
        enum class secondary_pass : std::size_t {
            transparent = 0,
            count = 1,
        }; // fixed non-segment slots
        // THE CONTRACT'S HANDLE (abi 15/21/44), not the backend's RAII type: `rhi::shared_object` is the
        // spelling the recording face settled on for a caller handle (`api_core::make_command_buffer`), and the control
        // block's deleter IS the contract's one drop (`release()`), so no call site here spells it.
        deren::utility::vessel::vector<
            deren::utility::vessel::array<rhi::mergeable_command_buffer_ref, static_cast<std::size_t>(secondary_pass::count)>>
            secondary_command_buffers;
        // per-slot main-pass parallel segments (stage 3): one secondary buffer per task-pool worker.
        // EVERY ONE CARRIES its COMMAND POOL (handles/handles.cppm) - a VkCommandPool is not thread
        // safe, so a pool per recording thread was already required, and the wrapper now supplies it
        // instead of the engine carrying a {pool, buffer} pair around. One inner vector per frame slot
        // (the GPU reads the secondaries while the slot's primary executes, so they share the primary's
        // lifetime), index = segment.
        deren::utility::vessel::vector<deren::utility::vessel::vector<rhi::mergeable_command_buffer_ref>> main_segments;
        /// Per-slot visibility-raster segments: the item lane records concurrently, then the pass executes
        /// them in item order inside its rendering instance.
        deren::utility::vessel::vector<deren::utility::vessel::vector<rhi::mergeable_command_buffer_ref>> visibility_segments;
        deren::utility::vessel::vector<rhi::mergeable_command_buffer_ref> visibility_segment_view;
        // ---- THE FRAME'S COMMAND BUFFER, IN THE CONTRACT'S HANDLE SPELLING (abi 15) ----------------------
        // The engine's recording lives entirely on the contract now (abi 15-36): this stores the frame's
        // view so the frame steps can hand it to passes, and NO raw-handle bridge exists here any
        // more - the native conversion is the GUI overlay's path through the shared main context, not
        // an engine helper.
        /// THE FRAME'S COMMAND BUFFER, as a bare pointer: what `resolved_io::cmd` and
        /// `resolve_context::cmd` carry. `begin_commands()` answers the core's stable `commands_view`; the core
        /// creates and destroys it, and the caller gets no release. Null means no frame is in flight.
        [[nodiscard]] rhi::command_buffer* frame_command_buffer() const noexcept;
        // per-frame state shared by the split frame steps (the frame steps call them in order,
        // so an external caller can interleave its work between the same steps)
        std::uint32_t current_image_index = 0; // swapchain image acquired by pace_and_acquire()
        float current_aspect = 1.0f;           // swapchain aspect for the frame's UBO + culling
        // A game that shows the scene inside a sub-rectangle of the window (an editor viewport
        // drawn as a document image, say) wants the projection built for THAT rectangle. Set, it
        // replaces the presentation extent's aspect in current_aspect; the render extent and every
        // pass stay window-sized - the image the UI samples is still the whole window, and the
        // projection simply squeezes the world into the shape the viewer will stretch it to.
        std::optional<float> scene_aspect_override = std::nullopt;
        camera_ubo current_ubo = {}; // camera UBO snapshot written in pace_and_acquire()
        // called frame_leaves_buffer, not frame_leaves: the local view of that name in
        // runtime.frames.cppm would hide this member and MSVC /W4 reports C4458 (an error under /WX).
        deren::utility::vessel::vector<primitive const*> frame_leaves_buffer =
            {}; // every scene leaf this frame (shadow + cull input)
        // reused scratch for the shadow-frustum caster fit (see update_shadow_frustum): every
        // scene leaf is tested here, not just the visible ones, so off-screen casters count
        deren::utility::vessel::vector<primitive const*> shadow_caster_scratch = {};
        deren::utility::vessel::vector<primitive const*> frame_visible = {}; // opaque frustum-visible subset (main pass)
        // transparent (alphaMode BLEND) frustum-visible leaves, sorted FAR -> NEAR from the
        // camera each time the cull re-runs: drawn AFTER the opaque pass (depth-write off), so
        // the blend order is back-to-front. Rebuilt in begin_recording together with the cull.
        deren::utility::vessel::vector<primitive const*> frame_transparent = {};
        /**
         * THE OVERLAY LEAVES (`primitive::overlay_kind != 0`), which are the article's two framebuffer
         * multiplies - the eye shadow and the hair shadow.
         *
         * THEY ARE REMOVED FROM `frame_leaves_buffer` AS THEY ARE COLLECTED, so they reach NONE of the lists built
         * from it: not the cull, not `frame_visible`, not `frame_transparent`, and not `shadow_casters`. That is
         * the whole point of the list rather than a convenience - a mask drawn by a shading pass is a shaded
         * quad (see `primitive::overlay_kind` for the measurement), and one drawn by the shadow pass casts a
         * separate shadow. They are drawn by the character-forward stage's overlay group instead, with the
         * multiply pipeline and depth test, after the toon character they modify.
         */
        deren::utility::vessel::vector<primitive const*> frame_overlay = {};
        /**
         * THE OUTLINE LEAVES (`primitive::outline_width > 0`), which are the leaves the article's ① 描边
         * (inverted hull) is drawn from.
         *
         * UNLIKE `frame_overlay` THESE ARE NOT TAKEN OUT OF ANY LIST: an outline is the SAME surface drawn a
         * second time, so its leaf must stay in `frame_visible` (the toon stage re-shades it) AND in
         * `shadow_casters` (its surface still casts the shadow it always did) - only the hull is extra. What
         * this list adds is the per-MATERIAL gate the article has and the mesh does not: a material whose
         * `_OutlineWidth` is 0 gets no hull, and it is a material fact rather than a mesh one (chen's
         * `cloth_02` is 0.0 in the game's table while its neighbours are 0.6).
         *
         * IT IS BUILT FROM `frame_visible` rather than from `frame_leaves_buffer`, and that is a correctness
         * requirement rather than an optimisation: A separate hull is confined to the outside silhouette BY THE
         * DEPTH TEST against the surface the pass just re-shaded (see `character_forward_frame::outline_leaves`),
         * so a leaf the cull dropped would leave its hull with nothing to be occluded by - a whole unlit shell
         * painted over the frame instead of a ring. Culling a leaf must therefore cull its outline with it.
         */
        deren::utility::vessel::vector<primitive const*> frame_outline = {};
        /**
         * THE TOON CHARACTER STAGE'S LEAVES: `frame_visible` MINUS THE FRAME'S STATIC SURROUND
         * (`primitive::environment`, set by `import_scene(..., environment = true)` for the application's
         * second import of `[render] background_glb`).
         *
         * WHY IT IS A separate LIST RATHER THAN A FILTER AT THE CALL SITE: the stage's frame hands the pass
         * a `std::span` over a container that outlives the call (`character_forward_frame::leaves`), so the
         * filtered set has to live somewhere for the frame being recorded - this member is that somewhere,
         * rebuilt with the other per-frame lists.
         *
         * WHY THE SURROUND IS TAKEN OUT AT ALL: the toon chain is the CARTOON AUTHOR'S chain, written against
         * one character's material data (a family, a ramp, a sidecar) that the surround does not have -
         * and the reference never gave it one: its ground and backdrop are ordinary lit/emissive surfaces that
         * the reference's deferred pass draws. This is also why the flag is NOT an "unlit" switch: the
         * scene pass is free to draw the ground with the very same PBR path it draws everything else with.
         */
        deren::utility::vessel::vector<primitive const*> frame_character = {};
        // shadow-pass subset (rebuilt each frame before the shadow recording). SMALL scenes
        // (<= full_scene_shadow_leaf_limit leaves, begin_recording): EVERY leaf - exact and cheap
        // at that size. HEAVY scenes: the camera-visible leaves plus the leaves the BVH reports
        // inside the SHADOW frustum itself. That frustum follows the camera and already contains
        // every caster whose shadow can land in view (update_shadow_frustum merges the per-leaf
        // boxes whose light-space xy overlaps the camera frustum's, which is exact under the
        // orthographic light), so - unlike the old camera-frustum-shifted-by-a-margin heuristic -
        // an off-screen caster such as the wall behind the camera is still included. Instanced /
        // bound-less leaves are always included.
        // ... AND THE STATIC SURROUND IS NEVER ONE OF THEM (`primitive::environment`): a 34 m backdrop dome
        // drawn as a caster would put the character inside a shadow it casts on itself, and the ground disc
        // has nothing to cast onto that the frame can see. It is filtered where the list is built.
        deren::utility::vessel::vector<primitive const*> shadow_casters = {};
        // Built before the shadow recording tasks start and read only by their respective tasks.
        deren::utility::vessel::array<deren::utility::vessel::vector<primitive const*>, deren::engine::max_shadow_cascades>
            shadow_cascade_casters = {};
        std::uint64_t shadow_caster_sample_frames = 0;
        std::uint64_t shadow_caster_candidate_total = 0;
        deren::utility::vessel::array<std::uint64_t, deren::engine::max_shadow_cascades> shadow_caster_submitted_total = {};
        /**
         * THE RAY-TRACING GEOMETRY SET: every mesh leaf the BLAS/TLAS may contain, independent of raster
         * culling and of `primitive::casts_shadow`. The two RT visibility flags are applied as the TLAS
         * instance MASK during the per-frame update, so this set must be a superset of the leaves that can
         * ever be enabled at runtime - hence all mesh leaves rather than a filtered subset. The static
         * surround and the overlay quads are excluded; the reflection miss samples the environment cube
         * instead of tracing the backdrop, and an overlay is a composition quad rather than scene geometry.
         */
        deren::utility::vessel::vector<primitive const*> rt_casters = {};
        // how far up-light of the camera frustum a caster still matters (its shadow can still
        // reach the view). Scene-scale heuristic: max(1, scene_radius / 8); see enable_shadows.
        float shadow_caster_extent = 1.0f;

        // ---- ray-traced shadows (see [render] rt_shadows / set_rt_shadows) ----
        // The flag is the CONFIG's wish; whether anything can be built from it also depends on the
        // device (core::ray_query_available), and the two are kept apart on purpose: a device without
        // ray queries must run the cascaded maps exactly as before, silently, rather than fail or log
        // once per frame.
        bool rt_shadows = false;
        // The reflection knob ([render] rt_reflections): the same device gate as the shadows, but its
        // switch and its structure request. Off by default.
        bool rt_reflections = false;
        // The reflection whitelist's host-side state (see set_rt_reflection_whitelist). Resolved at import,
        // so changing it after a scene is loaded affects the next import rather than the live materials.
        bool rt_reflection_cloth = true;
        float rt_reflection_strength = 0.35f;
        std::uint32_t rt_reflection_samples = 1;
        deren::utility::vessel::string rt_reflection_materials = {};

        // ---- mesh shaders (see docs/mesh_shaders.md) ----
        /**
         * @brief whether a pass may build and use a MESH pipeline on this device
         *
         * THE THREE CONDITIONS, all measured, and they are deliberately kept in one place because each one is a
         * different kind of fact:
         *  1. VK_EXT_mesh_shader AND its `meshShader` feature are enabled (`core.mesh_shader_available`) - without
         *     them `vkCreateShaderModule` refuses the module, and validation says so as an ERROR.
         *  2. the device's push-constant budget covers `mesh_stage_block_size`: a mesh stage must be handed the
         *     draw's whole geometry window as data (there is no input assembler to take it), and that block is
         *     larger than the 128 bytes the spec guarantees - so the path is available where the device reports
         *     room for it and the VERTEX path remains where it does not. The number is logged either way.
         *  3. the heap's push-data window covers it too, which is the limit `vkCmdPushDataEXT` actually obeys.
         */
        bool mesh_shaders = false;
        /// the reason `mesh_shaders` is false, for the one startup log line (empty when it is true)
        deren::utility::vessel::string mesh_shaders_unavailable_reason = {};
        /**
         * @brief THE GATE ITSELF: whether a mesh pipeline may be built on this device, and why not when it may not
         * @param reason filled with the failing condition when the answer is false and a string was passed (null to
         *        skip it - the question is asked twice, and only one caller logs)
         * @note a pure question about the device, so it can be asked before `create_passes` has run: the G-buffer
         *       pipeline is built by the APP's setup path, which is earlier than the pass context.
         */
        [[nodiscard]] bool evaluate_mesh_shaders(deren::utility::vessel::string* reason) const noexcept;
        // (the VESTIGIAL `PFN_vkCmdDrawMeshTasksEXT mesh_dispatch` member the legacy class carried here is
        // GONE rather than duplicated: it was never written and never read - the two call sites resolved
        // the function pointer off the BACKEND's core - and the runtime now caches its PAIR fetched
        // through the escape's native device at construction, see the `mesh_dispatch` members near the
        // top of this class.)
        /**
         * @brief the meshlet split's totals, for the one startup log line (docs/mesh_shaders.md step 3)
         *
         * The split itself is `deren.engine.meshlet`'s and is asserted by source/tests/test_meshlet.cpp; what these two count
         * is how much of THIS SCENE it produced, which is the number that says whether a task stage reading a meshlet table is
         * worth the table (a scene of one meshlet per primitive would not be).
         */
        std::size_t meshlet_total = 0;
        std::size_t meshlet_primitives = 0;
        /// THE TABLE ITSELF: `meshlet_capacity` records of `sizeof(deren::engine::meshlet)`, host-visible, appended to
        /// while the scene imports and read by a task stage through the heap (one slot, written once - see
        /// deren::engine::render_layout::heap_slots::meshlets). `meshlet_total` IS the append cursor.
        render_resource::instances::view<rhi::buffer> meshlet_buffer = {};
        void* meshlet_mapped = nullptr;
        /// one log line for the overflow path, so a scene past the capacity says so once rather than per primitive
        bool meshlet_overflow_logged = false;
        bool meshlet_table_complete = true; // overflow requires whole-index mesh pipelines
        /// one log line for a malformed record (see create_primitive): the second line of defence behind the splitter's tests
        bool meshlet_records_unsound_logged = false;
        /**
         * @brief THE INDIRECT MESH COMMANDS (docs/mesh_shaders.md step 3, the second mechanism), and why the slot is
         *        the primitive's `meshlet_base` rather than a per-frame cursor
         *
         * `vkCmdDrawMeshTasksIndirectEXT` reads `{groupCountX, groupCountY, groupCountZ}` out of a buffer, which is
         * the seam a COMPUTE culling pass needs: culling decides how many of a primitive's meshlets survive, and
         * that number is only known on the GPU. This commit builds the SEAM - the counts written here are the ones
         * the direct call would have carried, so the frame must not move - and the pass that writes them comes next.
         *
         * THE SLOT IS THE PRIMITIVE'S, and that is the whole design. The first attempt handed slots out from an
         * atomic cursor reset per frame in flight, with a fixed capacity and a fall-back to the direct call on
         * overflow; every scenario stayed byte-identical, but `sponza` came out FLAKY (two runs, two hashes), i.e.
         * a command the GPU read was not the command the host meant - a cursor makes WHEN a slot is rewritten a
         * property of the frame's dispatch COUNT, and that count is not the same on every run. Here a slot belongs
         * to one primitive forever (records are appended once, at import, so `meshlet_base` is stable and unique per
         * primitive), so a dispatch rewrites the same slot with the same counts - and a frame's region is a frame
         * in flight's, which the frame-slot wait already guarantees the GPU has finished with. There is no cursor,
         * no capacity left to exhaust, and nothing to fall back for.
         *
         * IT IS COMMAND DATA, NOT A RESOURCE: it is not on the heap, no shader reads it, and the buffer exists only
         * because the command's three arguments have to live somewhere the GPU can read. Host-visible and mapped,
         * with INDIRECT usage, `MAX_FRAMES_IN_FLIGHT` regions of `meshlet_capacity` records.
         */
        render_resource::instances::view<rhi::buffer> mesh_indirect_buffer = {};
        void* mesh_indirect_mapped = nullptr;
        /**
         * THE RAW `VkBuffer` THE COMMAND TOOK STOOD HERE, and its note explains why it is gone: "resolving the
         * entry point without binding the buffer is what silently sent every dispatch down the DIRECT path" - the
         * derivation existed only to hand a native handle to the engine's `PFN_` call. The verb takes the
         * CONTRACT handle (`mesh_indirect_buffer` above), so there is no second handle to get wrong.
         */
        /// one line for the route actually taken, and one for the first slot that two draws disagree about: a
        /// conflict is a DESIGN violation (the same primitive dispatched with two different counts), and it falls
        /// back to the direct call for that dispatch rather than risking a command the GPU reads half-written
        bool mesh_indirect_route_logged = false;
        bool mesh_indirect_conflict_logged = false;
        /// how many dispatches went each way, for the one line the first frame prints (and for the acceptance:
        /// "0 direct" is what says the seam is the one in use rather than a silent fall-back)
        std::atomic<std::uint64_t> mesh_indirect_dispatches = 0;
        std::atomic<std::uint64_t> mesh_indirect_direct_fallbacks = 0;
        /// HOW MANY COMMANDS one frame's lane records (docs/mesh_shaders.md step 3): FOUR runs of `meshlet_capacity`, one
        /// per COMMAND CLASS, because a HOST-CULLED run and an unculled one (the shadow pass) dispatch the same
        /// primitive with DIFFERENT counts - and a shared slot would hand both passes whichever wrote last.
        static constexpr std::uint32_t mesh_command_capacity = 4u * deren::engine::meshlet_capacity;
        /**
         * @brief THE MESH CULLING COUNTERS (docs/mesh_shaders.md step 3, "what the culling buys"): a mesh entry adds
         *        to one per workgroup, the host reads the buffer back once at shutdown and logs the totals
         *
         * `MAX_FRAMES_IN_FLIGHT` lanes of `mesh_stat_stride` (16) uints, on the heap at
         * `deren::engine::render_layout::heap_slots::meshlet_stats` - the only way a mesh stage can reach memory. Host-visible
         * and coherent because the read-back is a plain mapped read after `wait_idle`, and the counters are cumulative for the
         * whole session: the numbers the doc quotes are totals over a fixed scenario, which is what makes them
         * comparable between runs (the gate's scenarios are 40 frames each).
         *
         * WHAT IT ANSWERS: how many meshlets the frustum test rejected. That number is BOTH the culling's effect on
         * the mesh entry AND - because a rejected meshlet still costs a workgroup launch - the number of dispatches a
         * compute pass that culled before the dispatch would not have recorded at all.
         *
         * THE LAST FOUR OF THE SIXTEEN ARE THE VISIBILITY RASTER LANE'S (ids 8..11, mesh_geometry.slang): that entry
         * is a separate mesh stage, so its workgroups are not the pbr/shadow meshlet entries' and its cull needed its
         * an in-engine witness. The allocation/environment size lives in `scene_tables_pass::descriptions` and the
         * heap descriptor write in the constructor - the three numbers (shader stride, allocation, descriptor size)
         * are ONE contract with no compiler between them.
         */
        render_resource::instances::view<rhi::buffer> meshlet_stats_buffer = {};
        void* meshlet_stats_mapped = nullptr;
        /// the one line per session, printed from the destructor (after `wait_idle`, so the counters are final)
        void log_meshlet_stats() const;
        /**
         * @brief THE HOST-CULLED MESHLET TABLE (docs/mesh_shaders.md step 3, the culling's cheapest stage): a per-frame
         *        lane of `meshlet_capacity` records, written while a CULLED session's draws are recorded and read by
         *        that session's mesh entry
         *
         * The host already has the three things the stage's frustum test needs - the primitive's meshlets, the
         * draw's model matrix and the camera - so the cull costs no pass, no command buffer and no draw list, which is
         * why it is the stage that shipped. What it buys is measured: the same pixels with the culled workgroups never
         * launched (see the counters above, and the table in the doc).
         */
        render_resource::instances::view<rhi::buffer> meshlet_culled_buffer = {};
        void* meshlet_culled_mapped = nullptr;
        /// the two endpoints the recording path calls (see render_environment::meshlet_view_proj / _write)
        static bool meshlet_view_proj(void* parent, float* out16);
        static bool meshlet_culled_write(void* parent, std::uint32_t base, std::span<std::byte const> records);
        /**
         * THE VISIBILITY ITEM TABLE (visibility-buffer v0.2b, `deren.engine.visibility::draw_item`): a per-frame
         * lane of id_item_capacity 112-byte records, host-visible because the recording path writes it while it
         * builds the main view's draws and heap-bound because the resolve compute pass is its only reader.
         */
        static constexpr std::uint32_t visibility_item_capacity = deren::engine::visibility::id_item_capacity;
        render_resource::instances::view<rhi::buffer> visibility_items_buffer = {};
        void* visibility_items_mapped = nullptr;
        std::uint32_t visibility_recorded_item_count = 0;
        /// M2's per-frame cut payload: a camera header plus the compact item list the GPU dispatches.
        render_resource::instances::view<rhi::buffer> subtilis_cut_items_buffer = {};
        void* subtilis_cut_items_mapped = nullptr;
        /// Keep snapshots and their geometry alive until the paced slot completes.
        deren::utility::vessel::vector<deren::utility::vessel::vector<std::shared_ptr<subtilis::uploaded_geometry const>>>
            subtilis_page_frames;
        std::uint64_t subtilis_page_sequence = 0;
        std::uint64_t subtilis_page_budget_left = 0;
        std::uint64_t subtilis_page_upload_bytes = 0;
        /// Round-robin cursor for page installs: the next source to be served first.
        std::size_t subtilis_page_install_cursor = 0;
        std::uint64_t subtilis_page_upload_budget = 8ull << 20;
        std::uint64_t subtilis_resident_page_budget = 64ull << 20;
        /// Pending uploads outlive scene removal and frame-snapshot completion.
        deren::utility::vessel::vector<std::shared_ptr<subtilis::uploaded_geometry const>> subtilis_page_uploads;
        /// The knob ([render] subtilis_gpu_cut). Default off: the CPU cut remains the authority.
        bool subtilis_gpu_cut = false;
        pass::subtilis_cut_job cut_job = {};
        render_resource::instances::view<rhi::buffer> software_tiles_buffer = {};
        void* software_tiles_mapped = nullptr;
        render_resource::instances::resource_snapshot software_tiles_resource_view;
        bool software_raster_resources_ready = false;
        static bool visibility_items_write(void* parent, std::uint32_t base, std::span<std::byte const> records);
        /// the last command run of a frame's mesh table: the RUN THE VISIBILITY RASTER WRITES (the first two are
        /// the scene's culled/unculled classes and the shadow pass reuses them, so the visibility lane must not)
        static constexpr std::uint32_t visibility_command_run = 2u * deren::engine::meshlet_capacity;
        static constexpr std::uint32_t hzb_recovery_command_run = 3u * deren::engine::meshlet_capacity;
        /**
         * THE SWITCH ([render] visibility_buffer, v0.5) and the FRAME's frozen verdicts beside it. The verdicts are
         * computed ONCE per frame, in `record_main_drawcalls`, before the first recording decision that depends on
         * them - the same freeze `main_graph_frame`/`graph_cluster_frame` already do - so the record step and the
         * fallback log cannot disagree about this frame.
         */
        bool visibility_buffer_on = false;
        bool subtilis_on = false;
        float subtilis_error_px = 1.f;
        bool subtilis_hysteresis = false;
        bool software_raster_on = false;
        float software_raster_threshold_px = 1.f;
        bool software_raster_active_frame = false;
        bool software_gpu_route_active_frame = false;
        std::uint32_t software_active_tile_count = 0u;
        struct subtilis_history_entry {
            std::uint64_t lifetime_id = 0;
            std::weak_ptr<subtilis::uploaded_geometry const> generation;
            subtilis::dag_cut_history cut;
            visibility::hzb::hzb_matrix_bits model{};
        };
        deren::utility::vessel::map<primitive const*, subtilis_history_entry> subtilis_histories;
        visibility::hzb::hzb_matrix_bits subtilis_previous_view{}, subtilis_previous_proj{};
        std::uint64_t subtilis_view_epoch = 0;
        std::uint32_t subtilis_previous_width = 0, subtilis_previous_height = 0;
        std::uint32_t subtilis_peak_items = 0, subtilis_max_run = 0;
        std::uint64_t subtilis_capacity_frames = 0;
        double subtilis_cut_work_us = 0, subtilis_cut_wall_us = 0;
        std::uint64_t subtilis_cut_frames = 0, subtilis_cut_items = 0;
        std::mutex subtilis_upload_mutex;
        deren::utility::vessel::map<subtilis::import_key, std::weak_ptr<subtilis::uploaded_geometry const>>
            subtilis_upload_cache;
        std::shared_ptr<subtilis::page_arena_pool> subtilis_page_arena_pool;
        bool subtilis_active_frame = false;
        bool subtilis_logged = false;
        /// why this frame was or was not admitted (the record step's lane decision, and the log's vocabulary)
        deren::engine::visibility::admission visibility_admission_frame = deren::engine::visibility::admission::disabled;
        /// the opaque lane this frame records through - `choose_opaque_lane(switch, admission)`'s answer
        deren::engine::visibility::opaque_lane visibility_lane_frame = deren::engine::visibility::opaque_lane::geometry;
        /// one line per session for the first frame the switch was on but the path was not taken
        bool visibility_fallback_logged = false;
        /**
         * @brief this frame's admission verdict for the visibility path (v0.5)
         *
         * The switch, the pipelines, whether the frame has a graph-recordable scene, and the per-leaf clauses of
         * `deren::engine::visibility::admit_leaf` folded into ONE value. Every clause is a way the per-item resolve
         * data would be WRONG: only leaves with default pipeline semantics (a custom pipeline is a different
         * stage), no instanced draw (its model comes from the instance table per workgroup), no skinning and no
         * morph (the per-item record carries one model matrix and one vertex fetch), geometry with a meshlet run
         * and device addresses, and within the item/meshlet fields the packed id carries. A frame with any other
         * leaf is not captured AT ALL - a partially captured frame would be a picture with two G-buffer authors,
         * and the frame fallback must never produce one.
         * @param graph_frame whether this frame records the composed graph at all (the lane to replace exists)
         */
        [[nodiscard]] deren::engine::visibility::admission visibility_frame_admission(bool graph_frame) const noexcept;
        /// @brief the material record's flag word for a leaf (0 when the index is outside the host material table,
        ///        or the table is not mapped yet - the admission then refuses the frame by `material_index_valid`)
        [[nodiscard]] std::uint32_t material_flags_of(primitive const& leaf) const noexcept;
        /// @brief build the visibility raster pass's frame: the item recorder + extent (rebuild per frame)
        pass::visibility_frame make_visibility_frame(bool recovery = false) noexcept;
        /// the recorder: push each admitted item's block, write its table row and issue its dispatch
        bool record_visibility_recovery(deren::promise::rhi::command_buffer& command_buffer, std::uint32_t& recorded);
        bool record_visibility_items(deren::promise::rhi::command_buffer& command_buffer,
                                     std::span<rhi::mergeable_command_buffer_ref const> segments,
                                     pass::visibility_frame::bind_segment_fn bind_segment, void* segment_context,
                                     std::uint32_t& recorded);
        /**
         * THE STRUCTURE PHASE ITSELF, which is one value now (see `deren.engine.ray_tracing`): the bottom and top level
         * structures, the map from their indices back to the casters they were built from, and the MASK/skin
         * copies a hit's shading reads that geometry through. Built once (lazily, on the first frame the flag is
         * on, because the caster set is only known once the scene has been culled), refitted and RE-INSTANCED
         * every frame, from the casters this frame's culling produced and the two jobs below.
         *
         * WHY IT IS THIS RENDERER'S AND NOT A PASS'S: the ray-traced shadow pass's binding is what reads it, and
         * the structures are one build per frame feeding every ray-traced effect, so by the
         * reuse rule it belongs to the shared object - and the phase records BEFORE any rendering instance
         * opens. What stays here beside it is the POLICY: the three knobs, the two predicates
         * (`rt_structures_wanted` / `rt_shadows_active`), the caster set, the ORDER of the phase in the frame, and
         * the scene-set binding the handle is published through.
         *
         * INITIALIZED HERE from the device root this class already has, and that is not a style choice: the
         * constructor's init list has to follow DECLARATION order, and this member is declared before
         * `pass_resources` - so an entry there would be a reorder warning (`-Werror`) for a dependency that is
         * real but does not need the list to express it (`core_face` is declared above everything).
         */
        ray_tracing::structure_set structures{this->core_face, this->core_lifetime};
        // The alphaMode MASK bake (see source/shaders/geometry/mask_bake.slang): ONE JOB OBJECT creates its pipeline
        // (vulkan.pass.mask_bake_job), because it is not a frame pass at all -
        // it runs once, inside the same command buffer as the bottom level builds it feeds, and its input is
        // the caster list this renderer is walking at that moment. It is OFF by default and the shipped shadow
        // does not need it: the ray-tracing pipeline's any-hit stage cuts a MASK surface per hit
        // (source/shaders/rt_shadow.rahit). Absent on a device without ray queries, where masked geometry is solid to a
        // ray - but so is everything else, since nothing traces there at all.
        //
        // The bake reads the material table and the bindless texture array from the HEAP (the slots the shader
        // names itself), which is why it binds no separate set: written where the material table and the texture
        // array are, and read by the dispatch without a bind.
        // THE TWO JOBS ARE THE EXCEPTION THIS FILE STILL HAS, and the reason is a TYPE, not a policy: neither is
        // a `frame_pass` (see their headers - one runs once inside the structure-build command buffer, the other
        // per frame from a caster list), so a chain cannot contain them. Everything else follows the same rule they
        // do: they are built from the pass context, they create their pipelines and sets, and they release them in
        // their destructors. THEY ARE ORDINARY MEMBERS rather than objects a chain contains, and what
        // decided that is the reference count rather than a preference: with `pass_chain::keep` gone these two are
        // the only non-pass objects in the renderer that create GPU resources, so one member each is less machinery than a
        // container that exists to carry exactly two objects of two known types. The DECLARATION ORDER is what leaves
        // the device valid underneath them: `core_lifetime` is declared at the top of this class and is therefore
        // destroyed LAST, so both jobs release their pipelines while the device still exists - the same order the
        // chain's former reference list gave them. A `job_chain` is the shape to reach for if a THIRD job appears.
        pass::mask_bake_job mask_bake = {};
        // Whether that bake runs at all ([render] rt_mask_bake). Off by default: the per-triangle rule
        bool rt_mask_bake = false;

        // ---- skinned meshes (see source/shaders/geometry/compute_skin.slang) ----
        // This engine skins in the VERTEX shader, so the deformed positions never reach memory a build can
        // read, and a skinned mesh's traced shadow is its BIND POSE (measured: the traced shadow's pose
        // section). The pass below writes the same vertices the vertex shader computes into the buffer the
        // structure is built from, once per frame, and the structure is REFITTED rather than rebuilt
        // because only the bytes change.
        // The job creates its pipeline (vulkan.pass.compute_skin_job);
        // what stays here is the POLICY - the knob, the skinned caster list, the buffers each caster is skinned
        // into, and the refit bookkeeping - plus the request list it hands over, kept as a member so a frame
        // does not allocate while recording. A member for the same measured reason as the MASK bake above.
        pass::compute_skin_job compute_skin = {};
        deren::utility::vessel::vector<pass::compute_skin_request> compute_skin_requests = {};
        // Whether the skinning pass runs ([render] rt_skin_bake): a knob because it is the A/B that measures
        // whether a traced shadow now follows the pose, and because a device without ray queries has no
        // structures for it to feed.
        bool rt_skin_bake = false;
        // The ray-traced sun shadow pass (see the source/shaders/rt_shadow.* pipeline stages): its pipeline,
        // push block's shape and its one-shot log line are the PASS's now (deren.engine.pass.ray_traced_shadow), and its
        // member and stage are declared next to the other passes above. The renderer keeps two facts about it:
        // WHERE it sits (after the G-buffer pass, before the lighting stage - see the frame loop) and the
        // transition the lighting stage's heap slot needs on a frame where the pass does not run.
        /**
         * @brief WHAT THE STRUCTURE PHASE NEEDS FROM THIS RENDERER, as one value (see ray_tracing::build_inputs)
         *
         * The casters the culling produced, the material table the alphaMode MASK rule reads, the two knobs, and
         * the two JOBS - which stay this class's members (they are objects that build GPU resources from a pass context)
         * and are driven through `ray_tracing::bake_hooks`: the phase's module drives them without depending on
         * the passes that implement them, and the slice that moves the jobs in changes one side only.
         */
        [[nodiscard]] ray_tracing::build_inputs make_structure_inputs() const noexcept;
        /// @brief the four hooks above, as the function pointers the phase takes (each one casts `parent` back)
        static bool structure_mask_ready(void* parent) noexcept;
        static void structure_record_mask_bake(void* parent, rhi::command_buffer const& command_buffer,
                                               pass::mask_bake_request const& request);

        /**
         * @brief the host's push endpoint for a converted stage (see pass::resolved_io::push_block)
         * @return whether the block was sent
         * @note it is a static member rather than a free helper for the ordinary reason: it needs the device, and
         *       the heap, and the runtime has both. The bytes are the stage's push block, whose last fields
         *       are the two heap indices the renderer fills in before calling this.
         * @note THE BUFFER IS THE CONTRACT'S (`pass::push_endpoint::operator()` is the frozen signature), so the
         *       two callers that are NOT passes - the mesh sessions `render_environment` builds - speak it too
         *       and the native handle is derived HERE, once, through the escape.
         */
        static bool push_stage_block(void* parent, ::deren::engine::recording_target const& target,
                                     std::span<std::byte const> bytes, std::uint32_t extra_lane);
        /**
         * @brief the host's push endpoint for a scene stage, whose third lane is a VALUE the pass supplies
         * @note unlike push_stage_block, this does NOT read the third lane as a post-chain source index: a mesh
         *       stage's spare lane is its (the toon character stage carries the reflection strength there),
         *       and no scene shader declares `post_source_texture`. Splitting the endpoints keeps the post chain's
         *       slot resolution out of every scene draw.
         */
        static bool push_scene_stage_block(void* parent, ::deren::engine::recording_target const& target,
                                           std::span<std::byte const> bytes, std::uint32_t extra_lane);
        /// the pass-layer endpoint spelling: the resolved_io publisher still hands a contract command buffer.
        static bool push_pass_stage_block(void* parent, rhi::command_buffer& commands, std::span<std::byte const> bytes,
                                          std::uint32_t extra_lane);
        static bool push_software_block(void* parent, rhi::command_buffer& commands, std::span<std::byte const> bytes,
                                        std::uint32_t mode);
        /**
         * @brief the same append, WITHOUT the post chain's third lane
         * @note the compute skin stage declares the two heap indices and nothing else, and pushing lanes a shader
         *       has not declared is not something to guess at - so each stage's endpoint appends what it declares.
         */
        static bool push_index_block(void* parent, rhi::command_buffer& command_buffer, std::span<std::byte const> bytes,
                                     std::uint32_t extra_lane);
        /// @brief a block pushed VERBATIM, with no index lanes: the mask bake declares none (it addresses its
        ///        sources and its destination through device addresses and reads one material table)
        static bool push_raw_block(void* parent, rhi::command_buffer& command_buffer, std::span<std::byte const> bytes);
        static bool push_raw_block(void* parent, rhi::command_recorder& command_buffer, std::span<std::byte const> bytes);
        /**
         * @brief the MESH session's three endpoints (docs/mesh_shaders.md step 1), each the runtime's because it
         *        has the device: the device address of a bound buffer, a push at a RAW offset (the geometry lanes
         *        sit past the block `push_stage_block` sends, which appends the heap indices at its end), and
         *        the dispatch itself.
         * @note `draw_mesh_tasks` answers false when the device has no `vkCmdDrawMeshTasksEXT` at all: the command
         *       is an EXTENSION command that the loader's import library does not export, so it is resolved
         *       through `vkGetDeviceProcAddr` once and the answer is cached (see `mesh_dispatch`).
         *
         * IT TAKES A CONTRACT BUFFER because that is what the caller's lanes pass (the primitive's geometry is
         * `unique_object` members now), which is why the hook in `render_environment` narrowed to this shape -
         * and the two DISPATCH entries take the contract `command_buffer&` for the same reason one resource class
         * over: the session keeps the contract handle, and the backend's `draw_mesh_tasks()` verbs resolve their
         * its entry points - no engine-side native handle is involved.
         */
        static std::uintptr_t mesh_buffer_address(void* parent, rhi::buffer const& buffer);
        static bool push_geometry_block(void* parent, ::deren::engine::recording_target const& target, std::uint32_t offset,
                                        std::span<std::byte const> bytes);
        static bool draw_mesh_tasks(void* parent, ::deren::engine::recording_target const& target, std::uint32_t groups_x,
                                    std::uint32_t groups_y, std::uint32_t groups_z);
        /// the same dispatch through the INDIRECT entry point: `command_slot` names the primitive's record (its
        /// `meshlet_base`), and the counts are written there before the call - so a compute pass can later rewrite
        /// that record with the counts culling left, without the recording path changing at all
        static bool draw_mesh_tasks_indirect(void* parent, ::deren::engine::recording_target const& target,
                                             std::uint32_t command_slot, std::uint32_t groups_x, std::uint32_t groups_y,
                                             std::uint32_t groups_z);
        // (THE HEAP-BIND HOOK IS GONE - plan X5 B3.5: `fill_heap_bind`/`contract_heap_bind_infos` existed to
        //  chain the two inherited heap bind infos. The pass layer stopped calling it at abi 20, when a secondary
        //  began going through the contract - whose chain carries the ATTACHMENT inheritance, while the BACKEND
        //  derives the descriptor-heap inheritance from its bound heaps (see `begin_recording`'s note). The
        //  field, the hook and the two raw VkBindHeapInfoEXT it filled were a second truth, and the frame's
        //  publisher stopped filling them in the same change.)
        static bool structure_skin_ready(void* parent) noexcept;
        static bool structure_record_skin(void* parent, rhi::command_buffer const& command_buffer,
                                          std::span<ray_tracing::caster_level const> casters);
        /** @brief write the structure's and its instance table's heap slots for @p frame_slot */
        void write_rt_structure_binding(rhi::acceleration_structure const* tlas, std::uint32_t frame_slot) const;
        /**
         * @brief the DEVICE ADDRESS of a contract buffer, through the `device_address` ability.
         * @return 0 when the backend did not announce the ability, or when the buffer was created without
         *         `buffer_flag::device_address` - the ability's two answers, which every call site here
         *         asks for a buffer it created WITH that flag.
         */
        [[nodiscard]] std::uintptr_t buffer_address(rhi::buffer const& buffer) const noexcept;
        /**
         * @brief Publish a buffer object/range at the logical shader slot @p slot.
         * @return Whether descriptor_space accepted the write; physical layout belongs to the backend.
         */
        [[nodiscard]] bool write_heap_buffer(rhi::buffer const& buffer, std::uint32_t slot, std::uint64_t size,
                                             rhi::descriptor_type type) const;
        // scene center handed to enable_shadows. The fit falls back to center +- scene_radius when a
        // shadow caster has no separate world AABB AND is not an instanced draw whose instance
        // matrices we can read (see instanced_world_aabb).
        glm::vec3 shadow_scene_center = glm::vec3(0.0f);
        // Fit cache: rebuilding the light frustum walks every leaf and transforms 8 corners each,
        // which is O(scene) work for a result that only changes when the camera or the scene moves.
        // shadow_fit_view_proj is the camera matrix the current frustum was fitted for;
        // shadow_frustum_valid is cleared by enable_shadows() (new light setup) and bvh_dirty marks
        // a changed scene.
        //
        // Only the CACHE stays here. The fit itself (splits, per-cascade boxes, texel snapping, the
        // orthographic matrices) is deren.engine.shadow_fit, which needs nothing but glm - and the
        // gathering below stays here because it needs scene_tree and primitive.
        glm::mat4 shadow_fit_view_proj = glm::mat4(1.0f); // unjittered view * proj the last fit used
        // per-frame scratch for the gather: each caster's light-space AABB, then the world boxes it
        // came from. Reused (capacity kept) so a refit allocates nothing on a steady scene.
        deren::utility::vessel::vector<std::pair<glm::vec3, glm::vec3>> shadow_caster_boxes = {};
        deren::utility::vessel::vector<std::pair<glm::vec3, glm::vec3>> shadow_caster_world_boxes = {};

        bool shadow_frustum_valid = false;
        // optional Dear ImGui debug overlay; inactive until enable_debug_gui() succeeds. The
        // runtime drives it inside the frame steps (new_frame before recording, record after the
        // runtime's draw calls) so callers only manage its content via debug_gui().
        /// THE GUI PLUGIN'S OVERLAY (plan X2): a deren_gui_<api>.dll object the loader resolved. null
        /// until enable_debug_gui() brought one up, which is why every call site guards on it.
        std::shared_ptr<deren::gui::overlay> debug_overlay;
        // whether the active overlay is drawn (the built-in F1 toggle flips it);
        // hiding keeps the overlay initialized and its panels intact, so showing is instant
        bool debug_gui_shown = true;
        // F1 edge detection for the overlay toggle (true while the key is down, so one press
        // toggles exactly once - see poll_events)
        bool gui_toggle_down = false;
        // filtered view over core_face, exposed via operator-> (external code never sees the raw core)
        user_filter filtered_core;
        /**
         * THE PASS FILTER (deren.engine.filters): the view a pass's create step is handed, which is how the
         * renderer stops knowing what each pass needs. It shares the device (`core_lifetime`) and carries the
         * resources this runtime publishes for its passes to name - the material table, the bindless texture
         * array, the per-slot skin matrices - instead of the renderer doing it through a bespoke entry point per
         * pass. Declared here,
         * after `core_lifetime`, so it is released before the device.
         */
        pass_filter pass_resources;

        /**
         * THIS FRAME's shared constants, and THIS FRAME's resources in the declaration's vocabulary.
         *
         * The first is handed to every pass through `resolved_io::constants`; the second is what the framework
         * will resolve a declaration against once the per-pass resolvers in this class are gone (see
         * `publish_frame_resources`). Both are per-FRAME state - the table is refreshed every frame rather than
         * every generation, because a separate one families is an alias decided per frame - which is why they sit
         * next to the frame's other state rather than next to the create-time publication above.
         */
        frame_constants frame_facts = {};
        pass::resource_table frame_resources = {};
        /**
         * The differential check's running totals, and the passes it has already named.
         *
         * THE WINDOW IS THE FIRST FEW FRAMES, not just the first: a pass can legitimately resolve later than
         * frame 0 (TAA needs a history, a feature can be gated on the previous frame's result), and a check that
         * only watched the first frame would silently report "not covered" for exactly those. The pass list is
         * what keeps the coverage lines to one per pass rather than one per pass per frame.
         */
        std::uint32_t resource_check_checked = 0;
        std::uint32_t resource_check_mismatched = 0;
        std::uint32_t resource_check_frames = 0;
        bool resource_check_reported = false;
        deren::utility::vessel::vector<pass::frame_pass const*> resource_check_passes = {};

        /**
         * @ingroup runtime
         * @brief collect every leaf primitive under @p node (DFS pre-order) into @p out
         * @note leaves are stored as scene_tree::primitive; every leaf this runtime creates is a
         *       deren::engine::primitive (the GPU primitive implements scene_tree::primitive), so the cast is safe
         */
        static void collect_leaf_primitives(scene_tree::scene_node const& node,
                                            deren::utility::vessel::vector<primitive const*>& out);

        /**
         * @ingroup runtime
         * @brief write every tracked leaf's PREVIOUS world matrix into this frame slot's
         *        previous-transform buffer (scene block slot 13), then refresh the stored copies to
         *        the matrices the frame about to be recorded will draw with
         *
         * Runs once per frame from begin_recording(), straight after the scene tree's world matrices
         * are recomputed - and that position is the whole reason it exists. The GPU needs the two
         * matrices side by side to build a motion vector, and the only per-draw channel that could
         * carry the previous one is a push constant, which is full (a second mat4 would need 64 of
         * the 128 guaranteed bytes, and the block is already 96). A buffer written at DRAW time is
         * not an option either: the main pass records segments on pool workers in parallel, and a
         * shared mapped buffer written from several threads is a race. Writing it here is a single
         * thread, before any recording, exactly once per leaf per frame.
         * @note Frame slot, not frame: each slot has its buffer and its scene set, so a
         *       frame in flight never shares the buffer the next frame rewrites (the same rule the
         *       skin and morph buffers follow).
         * @note A leaf that was culled last frame keeps whatever matrix it had then, so the first
         *       frame it comes back its motion vector is stale. TAA's neighborhood clamp rejects
         *       that, which is why this is not worth a second walk over the whole tree.
         */
        void advance_motion_transforms();
        /**
         * @ingroup runtime
         * @brief publish the joint matrices ONE FRAME AGO into the current frame slot's previous-skin buffer,
         *        then remember this frame's - the deformation half of every skinned vertex's motion vector
         *
         * WHY IT IS SEPARATE FROM advance_motion_transforms(). That function walks the scene tree, because a
         * world matrix is a per-LEAF fact; a joint matrix is not - the animation controller uploads the whole
         * block through set_skin_matrices() before this runs, keeping its CPU source, so this does the same
         * publish-then-refresh the motion transforms do, over the whole block instead of per leaf. Keeping
         * them apart is also what keeps the controller out of it: no controller path can desync the two
         * halves, because the ONLY writer here is this function.
         *
         * @note Called from begin_recording(), immediately after advance_motion_transforms() and therefore
         *       after the animation controller's write window (see animation::controller::update: after
         *       pace_and_acquire(), before begin_recording()). Upload mappings are never read back.
         * @note With no upload this slot keeps its last pose. History still follows the preceding
         *       rendered frame, which can be a different pose in another slot. Identical slot poses
         *       (including a pinned animation_time) give zero deformation motion.
         * @note The identity block the controller bakes into every slot at setup (indices 0-3) is also this
         *       buffer's initial content, so a vertex with no history reads the bind pose; the one frame that
         *       could be wrong is a frame TAA gives no history to anyway (history_valid = 0).
         */
        void advance_motion_deformations();
        /**
         * @ingroup runtime
         * @brief build a normal_draw_primitive from @p info WITHOUT attaching it to the scene tree:
         *        uploads geometry buffers and registers the material (textures + material_record).
         * @param pipeline_name the pipeline the primitive draws with (must already exist)
         * @param info
         * @return the new primitive (caller attaches it into a scene node), or nullptr if the
         *         pipeline does not exist
         * @note make_primitive() is create_primitive() + attach-as-root-leaf; the hierarchy import
         *       (import_scene) attaches leaves to their node instead
         * @note material registration writes every scene set (binding 1), which is only valid
         *       before the first frame or while the runtime is idle - see make_primitive()'s
         *       timing note
         */
        std::unique_ptr<primitive> create_primitive(std::string_view pipeline_name, primitive_create_info const& info);

    public:
        /**
         * @ingroup runtime
         * @brief append a COPY of @p source's material record with per-object factors applied, for the live
         *        object editor.
         *
         * The source row keeps its textures, alpha cut-off, flags and toon lanes; only the PBR factors move:
         * `base_color_factor.rgb *= tint`, `metallic_factor *= metallic_scale`,
         * `roughness_factor *= roughness_scale`, `emissive_factor.rgb *= emissive_scale`. The clone does NOT
         * enter `material_slot_cache` (the cache key is the imported record, not this override), so calling
         * this once per edit is correct and calling it every frame would leak table rows.
         * @param source
         * @param tint
         * @param metallic_scale
         * @param roughness_scale
         * @param emissive_scale
         * @param unlit sets flags bit9, the deferred stage's per-material unlit switch.
         * @param environment_slot stores the per-object IBL slot in flags bits10..13 (0 = scene-wide, 1..15 =
         *        custom); values outside 0..15 are clamped.
         *
         * @return the new material id, or @p source when the table is not mapped/full or @p source is
         *         out of range - a refused override must leave the object drawable rather than crash.
         * @note material registration is only valid before the first frame or while the runtime is idle, like
         *       create_primitive(); the object editor applies an edit before the frame's acquire.
         */
        [[nodiscard]] material_id clone_material(material_id source, glm::vec3 tint, float metallic_scale,
                                                 float roughness_scale, float emissive_scale, bool unlit = false,
                                                 std::uint32_t environment_slot = 0u);

        /**
         * @ingroup runtime
         * @brief rewrite an EXISTING clone created by clone_material() from its base row plus the current
         *        per-object factors. This is what a live material slider calls: it updates in place instead of
         *        appending a table row per frame.
         * @note @p target and @p source are both validated; an out-of-range pair is ignored.
         */
        void update_material_override(material_id target, material_id source, glm::vec3 tint, float metallic_scale,
                                      float roughness_scale, float emissive_scale, bool unlit = false,
                                      std::uint32_t environment_slot = 0u) const;

    private:
        /**
         * @ingroup runtime
         * @brief begin the frame's rendering on the given command buffer: clears the color
         *        attachment with a dark background and the depth attachment
         * @note uses vkCmdBeginRendering (dynamic rendering, Vulkan 1.3 core - the only path
         *       the engine supports; device selection requires an apiVersion >= 1.3 device)
         */

        // ---- scene resource management (see the members above) ----
        void init_scene_resources();     // camera UBO buffers + white fallback texture + texture sampler + material table
        void init_recording_resources(); // primary + secondary command buffers and their pools
        /// The six samplers `shared_samplers()` hands out (③-D/E item C): created through the contract, one
        /// `create_sampler()` per sampler, with the filters/compare the renderer's sites need.
        void init_shared_samplers();
        std::pair<rhi::shared_object<rhi::image>, rhi::shared_object<rhi::image_view>>
        create_shared_image(render_resource::resource_id id, rhi::image_desc desc) const;
        rhi::shared_object<rhi::sampler> create_shared_sampler(render_resource::resource_id id,
                                                               rhi::sampler_desc const& desc) const;
        rhi::shared_object<rhi::buffer> create_shared_upload(std::span<std::byte const> bytes, rhi::buffer_flags flags) const;
        /**
         * @brief reset every per-image flag that describes a swapchain GENERATION
         *
         * A freshly created target image starts in UNDEFINED, carries no content, and no pass has written
         * it yet - which is the state generation 0 (the constructor, after the core built this
         * generation's targets) and every later generation (on_swapchain_recreated) both need. One
         * function, so the two call sites cannot drift apart.
         *
         * @note deliberately NOT the TAA history matrices (image_view_proj): those may only be written
         *       from a real camera snapshot (current_ubo), which the constructor does not have yet, so
         *       they stay with the two call sites that do
         */
        void reset_image_generation_state();
        rhi::error prepare_managed_resources(bool output_only = false);
        /**
         * @brief THE HZB BUILD LANE'S RESOURCES (spec §5.2's runtime-created fallback, M3 phase A2)
         *
         * Called at the start of every frame's resource preparation (`prepare_managed_resources`), and it is the
         * ONE place the two GPU-only HZB tables are sized, created and published. It does nothing at all while
         * DEREN_HZB_BUILD is unset; with the gate on it:
         *   - creates the build pass lazily (the app registers its shader after this runtime is constructed);
         *   - on the FIRST frame or after a RENDER EXTENT change, waits for the device once (the previous
         *     generation's buffers may still be in flight), recreates `hzb_levels` (`frame_slots * pyramid_words`)
         *     and `hzb_header` (`frame_slots * 256 B`) as GPU-only storage buffers with device addresses and
         *     transfer sources, rewrites BOTH heap descriptors, and invalidates both lanes' `hzb_valid`.
         * The resize wait is the only stall it can cause, and it happens once per extent change (§9.3), not per
         * frame. Recorded frames then rebuild before any reader (phase B) looks at a lane.
         *
         * @note WHY IT IS NOT A `render_resource` REQUEST (Lead decision #4, verified first): the manager DOES
         *       rebuild a growing BUFFER `output_size` family (`resource_registry::reconcile` reuses a previous
         *       generation only when `previous->description.buffer.size >= value.buffer.size`,
         *       source/engine/render_resource/instances.cppm:189-201; sizes are max-merged at :160-174, and the
         *       per-frame `prepare_managed_resources()` passes the CURRENT `context.render_extent`). What blocks
         *       the scene-table route instead is that table's admission contract (`runtime.constructor.cppm`'s
         *       table loop requires EVERY table host-visible `storage_coherent` + `zero_on_create`, single
         *       object) - the exact opposite of what §5.2 needs for a 44.2 MB-per-lane GPU-only pyramid - and
         *       that a new table needs a new `render_resource::resource_id`. Both are phase-B/schema work, so
         *       this phase uses the fallback §5.2 documents for precisely this situation. Do not "fix" it back
         *       without that schema change: the acceptance evidence for this decision is in the task-4 report.
         */
        void ensure_hzb_resources();
        void ensure_software_raster_passes();
        /// @brief create the three phase-B fixed-size tables into @p cluster, map the two host-visible ones, zero them
        /// @note called by `ensure_hzb_resources` only when both gates are set: an A2-only or OFF run allocates
        ///       nothing here. A failure marks the cull lane unavailable (the build lane keeps working) - the frame
        ///       then has no cull lane and keeps today's path.
        void create_hzb_cull_tables(resource_cluster& cluster);
        /// @brief write the two HZB heap descriptors (address + length, the same spelling every publish path uses)
        /// @note called by ensure_hzb_resources after each (re)creation; idempotent, and a heap write failure is
        ///       logged rather than fatal (the lane then stays unready and no frame records it)
        void publish_hzb_bindings();
        /// @brief dump the HZB probe readback buffers + metadata (DEREN_HZB_PROBE_CAPTURE, spec §10.2)
        /// @note declared here and defined in runtime.probes.cppm (the diagnostics partition), called by
        ///       runtime.readback.cppm after its device idle - the one post-submit point where the mapped
        ///       readback is valid. A no-op when the env var is unset or no probe copy was recorded.
        void write_hzb_probe_capture();
        // ---- THE PHASE-B (CULL) LANE'S HELPERS (M3 phase B1) ----
        /**
         * @brief capture THIS frame's phase-B scene snapshot: the camera's two matrix lanes and the ordered visible
         *        item list (leaf identity + model matrix bits), from the SAME `current_ubo` / `frame_visible` the
         *        frame records with
         * @note called once per candidate frame by `evaluate_hzb_cull_lane`, and reused when the build lane saves
         *       the snapshot - the item list is ~200 KB of bits on Bistro, which is inside the CPU budget only
         *       because it is captured ONCE (§1.2)
         */
        void capture_hzb_current_scene();
        /// @brief store the current snapshot as the slot's "what built this lane's history HZB" record (§9.2)
        /// @note called from the BUILD lane's recorder after it recorded (the matrices/items that built the pyramid
        ///       are this frame's); also sets `hzb_source_valid[slot]`, the first of the cull lane's two gates
        void save_hzb_source_scene();
        /// @brief whether this frame may cull: this slot's HZB was built AND the frame is byte-identical to it
        [[nodiscard]] bool hzb_scene_gate_open() const noexcept;
        /// @brief the vocabulary of `hzb_scene_gate_open`'s "no" (the once-per-session log line's reason)
        [[nodiscard]] std::string_view hzb_scene_gate_closed_reason() const noexcept;
        /**
         * @brief evaluate the cull lane for this frame and (when it opens) arm the per-frame bookkeeping
         * @param item_count the number of items the frame will record (the dispatch's group count)
         * @return true when `runtime.post_graph.cpp` should append + bind the cull lane
         * @note the whole §9.1 admission for this phase is in one place: the two env gates, the pipeline, the three
         *       fixed-size tables and their heap descriptors, a visibility-lane frame (the cull is the visibility
         *       lane's derived data), the frame's recorded item count, and the byte-exact gate above. Any
         *       false leaves the graph with exactly today's nodes and the frame byte-identical to today's.
         */
        [[nodiscard]] bool evaluate_hzb_cull_lane(std::uint32_t item_count);
        /// @brief zero this frame slot's stats block and clear the candidate total, before the cull lane runs
        void reset_hzb_cull_stats();
        /**
         * @brief allocate the phase-B probe's three readback buffers for THIS frame's dump
         * @return true when the probe is armed (the cull lane records the history-copy block); false when the
         *         screenshot frame cannot be probed - the reason is logged where the decision is made
         * @note the HISTORY pyramid/header copy must be recorded INSIDE the cull lane (before this frame's build
         *       overwrites the lane); the survivors copy is recorded in the same block, after the dispatch
         */
        [[nodiscard]] bool begin_hzb_cull_probe();
        /// @brief record the probe's two history copies + the survivor copy inside the cull lane's recorder
        /// @note called after the cull pass recorded: the history lanes are the ones the dispatch READ (copied
        ///       before the build lane rewrites this slot's lane), the survivor lane is this dispatch's output.
        void record_hzb_cull_probe_copy(rhi::command_buffer& commands);
        void record_hzb_recovery_probe_copy(rhi::command_buffer& commands);
        /// @brief dump the phase-B probe's files + run the in-engine verification against the committed CPU
        ///        reference (DEREN_HZB_CULL_PROBE_CAPTURE, spec §10.2/§6.7)
        /// @note declared here and defined in runtime.probes.cppm; called by runtime.readback.cppm after its device
        ///       idle. A no-op when the env var is unset or no cull lane recorded on the screenshot frame.
        void write_hzb_cull_probe_capture();
        /// @brief the session's last culling frame's counts: `candidates / culled / survivors` + the overflow items
        /// @note read from the mapped results buffer at shutdown (after `wait_idle`), the same pattern
        ///       `log_meshlet_stats` uses - this is the only GPU->CPU read of the stats block in a phase-B run
        /// @note non-const because it performs the LAST accumulation: the frame slots' stats blocks still carry
        ///       their last culling frame's numbers at shutdown (each slot's previous frame is accumulated when the
        ///       slot is reused), so this reads them once more to make the session totals exact.
        void log_hzb_cull_stats();
        void create_shadow_resources(); // collect managed scene resources
        rhi::error upload_scene_constant(std::uint32_t completed_slot, render_resource::resource_id id,
                                         std::span<std::byte const> bytes);
        void publish_cluster_bindings() const;
        void publish_camera_bindings() const;
        void publish_deformation_bindings() const;
        void publish_scene_table_bindings();
        void create_cluster_buffers(); // (lazily) per-slot cluster count/index buffers (M5)
        // Diagnostics for the optional features (see log_feature_status / warn_missing_feature): a
        // toggle whose prerequisites are missing would otherwise do nothing at all - the user clicks,
        // nothing changes, and the log has no trace to explain it. Each message is emitted at most
        // once per session, keyed by the feature name.
        deren::utility::vessel::vector<deren::utility::vessel::string> warned_features = {};
        void
        prepare_scene_resources(); // (lazily) create the shadow map and the clustered-light buffers, and write their heap slots
        void
        write_light_and_shadow_bindings() const; // write the light UBO and the shadow map into each frame slot's heap block
        material_id register_material(
            primitive_create_info const& info); // upload textures into the array, append a material_record, return its index
        /// @brief fill the whole skin palette with identity matrices, so a skinned primitive that never
        ///        received matrices still skins to its bind pose instead of collapsing onto the origin
        /// @note the palette has two readers with no animation controller of their own: the glTF loader,
        ///       which gives every vertex `joints = (0,0,0,0)` / `weights = (1,0,0,0)`, and an asset that
        ///       declares skins but is bound by a project that never runs one (the managed path). Joint
        ///       indices reach past the palette's first four entries (0-3 are the contract's identity
        ///       block), so seeding only those four leaves the rest reading zero matrices. Writing only the
        ///       current slot keeps the history and mirrored copies untouched - see each buffer's own
        ///       comment for why they are not this method's to fill.
        void seed_identity_skin_palette();

    public:
        /**
         * @ingroup runtime
         * @brief what the runtime reports back after a stage, for the chain's caller to fill
         *
         * The frame loop's decisions, read from the passes that answer them: whether the stochastic
         * lighting chain's resolve wrote an accumulation this frame (the next frame's history flag is set from
         * it), and whether the TAA resolve wrote a history (the camera UBO's `prev_view_proj` is only advanced
         * when it did).
         */
        struct frame_results {
            /// the stochastic punctual lighting chain's resolve wrote its accumulation this frame: the next
            /// frame's history flag for THIS image is set from it
            bool taa_wrote_history = false;
            rhi::error gaussian_record_error = rhi::error::ok;
        };

        /**
         * @ingroup runtime
         * @brief the FACTS a feature answer is composed from: the renderer's half of the registry
         *
         * WHY A VALUE RATHER THAN ACCESSORS: the feature table is a POLICY (what runs this frame) and the facts it is
         * made of are the renderer's (its pipelines, its frame's content, the device, its knobs). So the renderer
         * reports the facts and the CHAIN'S CALLER decides - which is exactly the split every feature answer in this
         * renderer has been expressing by hand ("the knob AND the pass built its pipeline AND the frame has a
         * surface"), now with the two halves alone sides of the seam.
         *
         * WHAT IS NOT HERE: anything a pass answers about itself (`unlit`, `ssao_enabled`, whether this frame's
         * temporal resolve recorded) - the chain's caller builds those passes and asks them - and the *composed* predicates the
         * built; `taa_active` picks the scene target and jitters the projection), which appear here as atoms so that
         * the two sides cannot implement the same composition twice.
         */
        struct feature_facts {
            /// the runtime's predicates, each of which the renderer also acts on (see the list above)
            bool gbuffer_pass = false;  // gbuffer_pass_active(): the surface pipeline exists and this frame shades
            bool deferred_lit = false;  // deferred_lit_active(): the lighting stage is this frame's shading path
            bool rt_shadow = false;     // rt_shadows_active(): the knob and the device
            bool rt_reflection = false; // rt_reflections_active(): the reflection knob and the device
            bool fxaa = false;          // post_fxaa_active(): the knob and the FXAA pass
            /**
             * post_upscale_active(): the render chain running below the output size AND the upscale pass having
             * built its pipeline. Reported as an atom for the same reason `fxaa` is: the runtime acts on it (it
             * picks the composite's target and pipeline variant), the frame reports it in `frame_facts` and the
             * chain caller's table relays it, so all three read ONE composition rather than three.
             */
            bool upscale = false;
            /// the knobs the feature table composes with, and the frame's content
            bool gbuffer_debug = false;       // the debug view's knob
            bool shadow = false;              // the checkbox AND enable_shadows() having succeeded
            bool clustered = false;           // the clustered-lights knob
            bool taa = false;                 // the TAA knob
            bool bloom = false;               // the bloom knob, resolved (intensity > 0)
            bool transparent_pending = false; // this frame has alpha-blended geometry to composite
            /**
             * this frame has OPAQUE geometry for the character-forward stage to re-shade, AND the stage is
             * switched on. The two are one flag rather than two because the stage has nothing to say about a
             * frame with no opaque geometry - and because the pass's gate must be able to answer "skip"
             * without the record step ever resolving its declaration.
             */
            bool character_forward_pending = false;
            bool gbuffer_pipeline = false; // the surface pipeline exists (the scene pass records with it)
            bool structures_ready = false; // this frame's top level structure is built for the slot
            bool furnace = false;          // the analytic verification mode
            float punctual_lights = 0.0f;  // live punctual lights (the light UBO's lane)
        };

        /**
         * @ingroup runtime
         * @brief THE RUNTIME'S PER-FRAME SERVICES for whoever builds the chain of passes
         *
         * WHY THIS EXISTS: the runtime kept one TYPED member per pass and therefore knew, in its frame loop, which
         * pass wanted which frame - thirteen `set_frame` calls, five stage preambles and nine result reads, every
         * one of them naming a concrete pass. Handing the chain over means the runtime must stop naming passes,
         * and this is the boundary that replaces it: the DATA is the runtime's (the leaves the culling produced,
         * the per-cascade secondaries) and the PASS is the chain caller's, so the
         * runtime builds the frame and the chain's caller hands it to the pass it belongs to.
         *
         * A VALUE, rebuilt per stage call: every field is a function pointer plus the one `parent` they all take,
         * so building it costs a handful of stores. It is passed BY VALUE to `chain_wiring::prepare`, which means a
         * mis-wired stage is a null pointer the chain's caller can see rather than a member it should not have touched.
         */
        struct frame_services {
            void* parent = nullptr; // this runtime: what every function pointer below casts back to
            // ---- the frames ONLY the runtime can build, because they carry its recording machinery (the
            //      per-slot secondary buffers, the per-cascade secondaries, the draw-state factory and the task
            //      scheduling those run through). Every other frame is the PASS's now: see
            //      `frame_pass::prepare_frame`, which the host calls for every pass in a stage before this ----
            pass::shadow_frame (*make_shadow_frame)(void* parent) = nullptr;
            pass::scene_frame (*make_scene_frame)(void* parent) = nullptr;
            pass::transparent_frame (*make_transparent_frame)(void* parent) = nullptr;
            /// the character-forward frame: the OPAQUE leaves again, plus the pipeline name the session binds.
            /// Unlike the separate two above it carries no recording machinery - the pass draws directly into
            /// the primary - so it is here because the LEAF LIST is the runtime's, not because of a secondary.
            pass::character_forward_frame (*make_character_forward_frame)(void* parent) = nullptr;
            /// the GAUSSIAN snapshot: the immutable per-frame upload the splat pass draws, built by the runtime
            /// because it has the camera and the frame's completion points. An empty pointer means "nothing to
            /// draw this frame".
            std::shared_ptr<gaussian_splatting::raster_frame const> (*make_gaussian_frame)(void* parent) = nullptr;
            std::shared_ptr<gaussian_splatting::gpu_frame const> (*make_gaussian_gpu_frame)(void* parent,
                                                                                            bool pipelines_ready) = nullptr;
            gaussian_splatting::gpu_frame_timing (*gaussian_timing)(void* parent) = nullptr;
        };

        /**
         * @ingroup runtime
         * @brief what the runtime needs from whoever builds this frame's concrete passes
         *
         * `prepare` runs immediately before a stage records, and it is where the chain's caller gives its passes their
         * frames for that stage (see `frame_services`). `collect` runs after
         * a stage, and it is where the chain's caller reports the results the frame loop decides on (see `frame_results`).
         * The NAME is the stage's, which is the frame's structure - the chain's caller switches on it and the runtime
         * never learns which pass is behind it.
         */
        struct chain_wiring {
            void* parent = nullptr;
            void (*prepare)(void* parent, frame_services const& services, std::string_view stage) = nullptr;
            void (*collect)(void* parent, std::string_view stage, frame_results& out) = nullptr;
            /**
             * The FEATURE TABLE, in the declaration's vocabulary: what the record step gates each pass on, what the
             * overlay offers and what the startup log reports (see `feature_facts` for the renderer's half).
             */
            bool (*feature_active)(void* parent, feature_facts const& facts, std::string_view name) = nullptr;
            /// ... and the different question "could this feature ever run this SESSION", which the overlay's menu
            /// and `log_feature_status()` ask (see the note on the runtime's forwarding answer)
            bool (*feature_available)(void* parent, feature_facts const& facts, std::string_view name) = nullptr;
            /**
             * The swapchain was rebuilt, so every per-generation object the chain's caller creates is stale - the same call the
             * record step makes for a pass, for the GPU objects the chain's caller keeps OUTSIDE the chain (this
             * application's reflection descriptor family is the one today).
             */
            void (*recreated)(void* parent) = nullptr;
        };

        /**
         * @ingroup runtime
         * @brief hand this runtime the frames of passes that live outside the chain
         * @param wiring the two callbacks and their context; an empty one gives every pass an empty frame, which
         *        is a frame that records nothing (see `chain_wiring`)
         * @note the chain's caller must outlive this runtime's recording, which is the same contract the chain itself has
         */
        void set_chain_wiring(chain_wiring const& wiring) noexcept;
        /// fill the frame loop's stage arrays and its two GI halves from a chain, BY DECLARATION NAME (see
        /// `set_pass_chain`): the frame structure is this renderer's, the passes belong to the chain's caller
        void bind_frame_chain(pass::pass_chain& chain) noexcept;

        /**
         * @ingroup runtime
         * @brief publish the ONE frame constant a chain caller produces mid-chain
         *
         * INSIDE the temporal pass's recording - and read by the spatial filter later in the same chain, so it
         * cannot travel through `collect` (that runs after the whole chain). Only the chain's caller knows the
         * answer, so this is the narrow channel it writes it through rather than handing over the whole constants
         * value to scribble on.
         */

        /**
         * @ingroup runtime
         * @brief publish the LIGHTING STAGE's flat-render state, which the renderer's policy reads
         *
         * The flag itself is the lighting pass's parameter (the shader returns the stored albedo), and the renderer
         * needs it for one thing it decides alone: whether a screen-space effect that reads the G-buffer is
         * worth running at all (the flat mode's image is stored albedos rather than a transport term). Since the
         * pass left the renderer, the code that builds the chain publishes
         * a policy predicate without keeping a pass.
         */
        void set_scene_unlit(bool unlit) noexcept {
            this->scene_unlit = unlit;
        }
        /**
         * @ingroup runtime
         * @brief report a feature that cannot do what it was asked, at most once per session
         *
         * PUBLIC because the chain's caller is the one that now knows both halves of the question: the renderer
         * answers "this feature cannot run" (`feature_active` / `feature_available`) and the chain's caller is what asked
         * the feature to do something. The deduplication and the "not before the startup is complete" rule are
         * the runtime's, so the log stays one line per feature whatever calls it.
         */
        void warn_missing_feature(std::string_view key, deren::utility::vessel::string const& message);

        /**
         * @ingroup runtime
         * @brief the host hook the frame's LAST WRITER draws the debug overlay with (see `pass::draw_callback`)
         *
         * WHY IT IS PUBLIC, and it is the same shape as `warn_missing_feature`: the overlay is this renderer's
         * (it creates the ImGui renderer and the flag that turns it off), but WHICH pass records it is the chain
         * caller's to know - the overlay has no load op, so it has to be recorded inside whichever pass writes the
         * frame last, and that is a property of the chain. The chain's caller installs this hook on the passes that may be
         * last (`deren.app.renderer` does it in `attach`), and each pass decides for itself whether it is.
         */
        [[nodiscard]] pass::draw_callback overlay_draw() const noexcept;

        /**
         * @ingroup runtime
         * @brief HAND THIS RENDERER THE CHAIN OF PASSES IT RECORDS
         *
         * THE HANDOVER ITSELF, and it is one call because everything else moved first: the per-pass frames, the stage
         * preambles, the result collection and the feature table are the chain caller's since the slices this document
         * records. What the runtime keeps is the RECORD LOOP - the stage sequence, the marks, the renderer's work
         * between the stages - so this call is where the two meet:
         *
         *  * the renderer's STAGE ARRAYS are filled BY DECLARATION NAME out of @p chain (that is what still ties the
         *    record loop to this application: which stage runs which pass, which IS the frame's structure);
         *  * the two GI HALVES are assembled the same way, because their order (the trace half, the frame's rule
         *    between them, the denoise half) is the frame loop's;
         *  * @p chain must OUTLIVE the recording, exactly as the `parent` the wiring carries must;
         *  * @p wiring is the per-frame knowledge the renderer does not have (see `chain_wiring`).
         * @note a name the chain does not declare leaves that stage empty, which the record step treats as "no pass here" -
         *       a frame that draws less rather than a crash
         */
        void set_pass_chain(pass::pass_chain& chain, chain_wiring const& wiring) noexcept;

        // The application's filtered view of the device root (S2's shared filter batch): it forwards
        // `wait_idle()` and nothing else, because the ten accessors it used to carry - the device, the
        // window, the swapchain's extent and format, the current frame, the allocator - were measured to
        // have ZERO callers across the repository (see filters.cppm's note). The const overload answers the
        // same object: `user_filter` has no mutating member left to hide.
        user_filter* operator->() noexcept {
            return &this->filtered_core;
        }
        user_filter const* operator->() const noexcept {
            return &this->filtered_core;
        }

        /**
         * @ingroup runtime
         * @brief orbit camera state; left-drag rotates, wheel zooms
         */
        orbit_camera camera;

        // ---- ABI 38: the frame's shape and camera, for host-side queries -----------------------------
        /**
         * @brief what a diagnostics reader needs to describe the frame: both extents and the timing shape
         *
         * `render` is the extent the passes shade at (the render scale is ALREADY applied), so a managed
         * caller that projects a world point gets pixels the passes agree with; `output` is what
         * presentation shows, i.e. the size a window manager would report.
         */
        struct frame_diagnostics {
            rhi::image_extent render = {};
            rhi::image_extent output = {};
            std::uint32_t gpu_intervals = 0;
            bool gpu_timings = false;
        };
        [[nodiscard]] frame_diagnostics query_frame_diagnostics() const noexcept {
            return frame_diagnostics{
                .render = this->render_extent_value,
                .output = this->output_extent,
                .gpu_intervals = gpu_mark_count - 1,
                .gpu_timings = this->gpu_timings_available(),
            };
        }
        /**
         * @brief the camera the frame renders with, as the UBO the passes receive
         *
         * THE SAME EXPRESSION THE FRAME'S UBO SNAPSHOT USES (see `current_ubo`): the cube capture's
         * override while one is active, otherwise the orbit camera over the scene's bounds. Exposed so a
         * host can answer world/screen queries with the matrix the GPU actually used instead of
         * recomposing one from the same knobs and disagreeing whenever the two drift.
         *
         * `proj` is jittered while TAA runs; `view_proj_unjittered` is the matrix to project through.
         */
        [[nodiscard]] camera_ubo frame_camera() const noexcept;

        /**
         * @ingroup runtime
         * @brief background clear color applied every frame (the skybox is drawn over it, so it
         *        shows only where the environment pass leaves the background uncovered)
         */
        // background_color, not clear_color: render()'s VkClearValue local is called
        // clear_color and a member of that name would be hidden by it there (MSVC /W4
        // C4458, an error under /WX).
        glm::vec3 background_color = glm::vec3(0.02f, 0.02f, 0.03f);

        /**
         * @ingroup runtime
         * @brief run a batch of tasks on the runtime's shared worker pool and block until that
         *        priority group finished. Frame-time parallel stages (the animation controller's
         *        per-source sampling fan-out today, more later) submit their tasks here instead
         *        instead of keeping private pools, so all CPU parallelism shares one pool sized to the
         *        machine (hardware_concurrency()/4 threads, floor 1).
         * @param tasks the batch; each task runs exactly once on a pool worker
         * @param priority the stage this batch belongs to (see task_priority); run_tasks waits
         *        only for this stage's tasks, so parallel stages can share the pool safely
         * @note synchronous: returns only after every task in the batch finished, which is what
         *       the frame phases need (the paced slot is read right after animation sampling)
         */
        void run_tasks(std::span<std::function<void()>> tasks, task_priority priority = task_priority::animation);

        /**
         * @ingroup runtime
         * @brief worker count of the shared task pool (what run_tasks() fans out over); callers
         *        that need to slice their work across workers (e.g. the animation controller's
         *        per-source sampling) size their slices to this
         */
        [[nodiscard]] std::int32_t task_pool_threads() const noexcept {
            return this->task_pool.thread_count();
        }

        /**
         * @ingroup runtime
         * @brief construct the runtime over a FINISHED core the caller already has a handle to
         * @note the runtime's objects (the pipelines a pass has not taken over, the descriptor families, the
         *       readback staging buffer) are still created and destroyed by this runtime, in that order - the
         *       shared root only changes WHO creates and destroys the device, not who creates and destroys those
         */
        explicit runtime(rhi::shared_object<rhi::api_core> core, deren::promise::rhi::create_info const& options = {});

        /**
         * @ingroup runtime
         * @brief build the renderer FROM a device root the caller acquired (batch ⑥, abi 19)* @param options the contract's
         * creation structure, `deren::promise::rhi::create_info`: the run-time `native_window`, `render_scale`, `vsync` (see
         * `deren.engine.backend_loader`'s banner for which field it translates for the wire)
         * @param shared_core
         * @param clamped_render_scale
         *
         * THIS CONSTRUCTOR LOADS NOTHING. Getting the root is the APPLICATION's decision - which backend,
         * from where, with which search rules, and what to do when it is not there - and the renderer is
         * handed the result together with the SAME `create_info` that produced it (one descriptor, no
         * second options structure).
         *
         * IT REFUSES AN EMPTY ROOT AND A DISAGREEING CONTRACT LOUDLY, as the first thing it does
         * (require_core in runtime.constructor.cppm): `core_face` is a reference because everything here
         * is written against a device that exists, and the object's `api_core::api_version()` is
         * checked against `rhi::abi_version` before any member is built from it. Both are PANICS with the
         * numbers in the message: there is no recoverable path from either (a different version means the
         * two halves disagree about the vtable and about every by-value structure the contract carries).
         *
         * `options.native_window` non-null means the CALLER creates and destroys that window: the backend binds to it and
         * neither creates nor destroys it, while this runtime registers its orbit-camera callbacks on it.
         * THE FIELD IS A `GLFWwindow*` FOR THIS HALF AND THE NATIVE HANDLE ON THE WIRE (SHARED flip):
         * `deren.engine.backend_loader` converts it, because the backend is a DLL with its GLFW image -
         * while the callbacks run in THIS image's GLFW and need exactly that pointer.
         */

        /**
         * THE ONE CONSTRUCTION THAT DOES THE WORK (③-D/E step 2): the engine's creation options and
         * the device root the C entry answered with. The public constructors above are the two ways a
         * caller can reach it - one makes the root, one receives it - and both hand over what the body
         * needs. Private, because `rhi::shared_object<rhi::api_core>` is an implementation fact: allowing a
         * caller to combine arbitrary options with an arbitrary root would invite a mismatch between
         * what the device was built from and what this runtime thinks it was built from.
         *
         * THREE PARAMETERS RATHER THAN TWO, and the third is not decorative: `render_scale` has to be
         * clamped in the ONE place that rule lives (`render_layout::clamp_render_scale`) after the device
         * answered - the backend clamps the scale it sizes its swapchain with, and the engine clamps the
         * same value for the targets IT creates, so the value both halves use is passed IN rather than
         * read back from the backend (the contract exposes no "the backend's clamped scale" accessor, and
         * one would be a contract addition for a number the caller already holds).
         */
        runtime(deren::promise::rhi::create_info const& options, rhi::shared_object<rhi::api_core> shared_core,
                float clamped_render_scale);

        /**
         * @ingroup runtime
         * @brief destroy the runtime's device objects while the device is still valid
         * @note explicit destructor: the members that create device objects (pipelines a pass has not taken over,
         *      descriptor families, the readback staging buffer) are released here, and `core_lifetime` is declared
         *      ABOVE them so the device is still valid while they go. The DEVICE itself may outlive this runtime
         *      when the caller kept a copy of the shared core - that is what sharing it means - so nothing
         *      here may assume it is the last user.
         */
        ~runtime();

        /**
         * @ingroup runtime
         * @brief initialize the Dear ImGui debug overlay on top of this runtime's window
         * @return true when the overlay is active afterwards (initialized, or already active)
         * @note the overlay is drawn inside the runtime frame phases: its
         *       per-frame new_frame/record calls are driven by the runtime once enabled. Call
         *       after the runtime is fully set up (window/device ready). Safe to call again to
         *       re-enable after shutdown; no-op when already active.
         * @note F1 toggles the overlay at runtime: hide/show the whole
         *       overlay without losing its panels, and press it once more to bring it back
         */
        bool enable_debug_gui();

        /**
         * @brief true while the debug overlay has the mouse: the camera orbit/zoom callbacks are
         *        suppressed then, so dragging an overlay slider cannot rotate or zoom the view
         */
        [[nodiscard]] bool debug_gui_wants_mouse() const noexcept;

        /**
         * @ingroup runtime
         * @brief access the debug overlay to manage its content from outside (register panels,
         *        push widgets, show/hide windows)
         * @return the runtime's gui_content (non-const: adding/removing panels mutates it)
         * @note panels added here are drawn every rendered frame by the runtime; add them after
         *       enable_debug_gui() (or any time — they are only drawn while the overlay is active)
         */
        [[nodiscard]] deren::gui::overlay& debug_gui() noexcept;

        /**
         * @ingroup runtime
         * @brief drive one whole application frame in a single call by running the frame phases
         *        directly (see below): poll/skip/close, recreate-if-minimized, pace + acquire,
         *        record (world accumulation / culling / shadow / main pass / overlay) and
         *        submit + present, with no opportunity to interleave per-frame host writes.
         * @return frame_status: proceed when a frame was presented; skipped when not renderable
         *         (minimized or swapchain recreated - caller yields and calls again); closed on
         *         window close; one of the stage-specific *_failed values on a fatal Vulkan
         *         error (is_failure() tests for any of them)
         * @note callers that must write per-frame data (animation poses, skin matrices, morph
         *       weights) between pacing and recording call the granular phases themselves in the
         *       same order: poll_events -> recreate_if_minimized -> pace_and_acquire, then the
         *       writes (they may only touch per-slot buffers after pace_and_acquire has waited
         *       the slot's timeline), then begin_recording -> record_main_drawcalls ->
         *       end_recording -> submit_and_present.
         */
        frame_status render_frame();

        // ---- frame phases: one frame is these calls in order. render_frame() runs them all
        //      back to back; callers with per-frame host writes run them at fine granularity
        //      (writes go between pace_and_acquire() and begin_recording()) ----
        /** @brief poll window events; returns closed on ESC/native close, skipped while minimized.
         *         F1 toggles the debug overlay (initializing it on demand when it was disabled at
         *         startup), edge-triggered so one press toggles exactly once */
        frame_status poll_events(bool default_keyboard = true);
        /** @brief recreate the swapchain if the window was minimized (extent 0) since the last frame */
        void recreate_if_minimized();
        /** @brief wait the frame slot's timeline, acquire the next image, write the camera UBO,
         *         and remember the paced slot; skipped when the swapchain
         *         was recreated, acquire_failed on a fatal acquire error */
        frame_status pace_and_acquire();
        /** @brief begin the slot's command buffer and run the CPU scene prep (world-matrix
         *         accumulation + frustum culling); begin_recording_failed when vkBeginCommandBuffer fails */
        frame_status begin_recording();
        /** @brief record the shadow pass, the attachment transitions and the main scene pass */
        void record_main_drawcalls();
        /** @brief run the CPU half of the frame preparation before anything is recorded: pick this
         *         frame's lane graph and settle the per-frame flags every later stage reads
         *         (`main_graph_frame`, shadow reuse, the debug lane's selection, ...) */
        void prepare_scene_recording();
        /** @brief record the frame's lane graph - the passes the graph says this frame needs, in lane
         *         order; record_failed when a pass reports a fatal recording error */
        frame_status record_graph();
        /** @brief the recording half of record_graph(), split out so the graph's setup and its
         *         recording can be read (and tested) apart; false when a pass failed to record */
        bool record_graph_content();

        /**
         * @ingroup runtime
         * @brief record the depth-only shadow-pass drawing content into @p command_buffer:
         *        bind the shared scene block + shadow pipeline, set the live depth bias, draw
         *        every scene leaf. The caller frames it (already inside the shadow rendering
         *        instance, depth-only).
         * @note extracted from record_main_drawcalls() so the same content can be recorded
         *       inline (stage 1) or into a per-slot secondary command buffer (stage 2,
         *       parallel recording) - only bind/push/draw commands, no barriers / begin-end.
         */
        /** @brief refit the directional shadow frustum to the current camera view (called once
         *         per frame from pace_and_acquire; skips the work unless the camera or scene moved,
         *         see shadow_frustum_valid) */
        void update_shadow_frustum();
        /**
         * @brief world-space AABB of an INSTANCED leaf (one draw covering many transforms)
         * @param leaf the leaf to bound
         * @param wmin
         * @param wmax
         * @return false when the leaf is not an instanced draw, its source/bounds are missing, or its
         *         instance slice cannot be read - the caller then has to fall back to a coarser bound
         */
        [[nodiscard]] bool instanced_world_aabb(primitive const& leaf, glm::vec3& wmin, glm::vec3& wmax) const;
        /// @brief record ONE cascade's content into its secondary: the begin (with the depth-only inheritance), the
        ///        cascade index's push, the scene block, the live bias state and every caster - the frame's callback
        /// @param parent the runtime these callbacks are registered against (cast back in the definitions)
        /// @param secondary
        /// @param cascade_index
        /// @param pipeline THE CONTRACT HANDLE the pass resolved (`frame_pass::pipeline_handle`), which this session
        ///        binds with `command_buffer::bind_pipeline` - the raw lane is gone with the pass framework's
        /// @param mesh_stage
        /// @param meshlets
        /// @return whether the secondary was recorded (a failed begin must not be executed)
        static bool record_shadow_cascade(void* parent, rhi::mergeable_command_buffer_ref const& secondary,
                                          std::uint32_t cascade_index, rhi::pipeline* pipeline, bool mesh_stage, bool meshlets);
        /// @brief the frame loop's scheduler, handed to the pass so one task per cascade records a secondary
        static void run_shadow_tasks(void* parent, std::span<std::function<void()>> tasks);
        /// @brief record the casters of one cascade, with either pipeline: @p mesh_stage says whether they are
        ///        DISPATCHED (the mesh form, see docs/mesh_shaders.md step 1) or drawn with the input assembler
        void prepare_shadow_cascade_casters();
        void record_shadow_content(::deren::engine::recording_target secondary, std::uint32_t cascade_index,
                                   rhi::pipeline* pipeline, bool mesh_stage, bool meshlets) const;

        /**
         * @ingroup runtime
         * @brief fingerprint of everything the shadow pass reads as input: the caster count, every
         *        caster's world matrix, the uploaded skin matrices and the morph-scratch revision
         * @return one 64-bit fingerprint, equal across frames exactly when the shadow maps a slot
         *         already has are still the maps the frame would render
         *
         * The shadow-map reuse compares this against the fingerprint of the frame that last rendered
         * a slot (see record_main_drawcalls). A skinned caster keeps a CONSTANT world matrix - its
         * pose lives entirely in the joint matrices - so the skin upload has to be part of the
         * fingerprint or an animated model keeps a frozen map; morph targets are written through
         * morph_scratch(), which has no upload hook, so it bumps a revision instead. XXH3 per matrix,
         * not a byte loop over the concatenation: this runs on every frame, the reused ones included.
         */
        [[nodiscard]] std::uint64_t shadow_geometry_signature() const;

        /**
         * @brief whether there is a scene for the composed graph to record
         * @note The only condition is a G-buffer pipeline (`gbuffer_pass_active()`): everything else the graph
         *       needs - the post chain, the overlay lanes, the ray-traced shadow's pipeline - is the graph's
         *       readiness question (a lane whose pass did not build is refused by record_post_graph, and the frame
         *       fails on that error). A frame with no scene at all is NOT failed: record_post_process defines it
         *       with the background colour. The per-feature exclusions that used to live here existed only
         *       because the legacy tail could record those lanes differently; that path is gone.
         *       Evaluated ONCE per frame at the top of record_main_drawcalls() and frozen in `main_graph_frame`.
         */
        [[nodiscard]] bool main_graph_candidate() const noexcept;

        /**
         * @brief whether this frame's cluster sort has the managed buffers the graph lane imports
         * @note The graph records the sort inside the frame only when its two per-slot buffers are resolvable
         *       AND carry an object for this frame slot (they do on every real frame; a stub chain that resolved
         *       the declarations but never created the buffers has none). A frame that lacks them fails the graph's build:
         *       there is no second path to record the sort outside the graph
         *       and the graph declares no reads for that frame.
         */
        [[nodiscard]] bool cluster_resources_available() const noexcept;

        /**
         * @ingroup runtime
         * @brief resync every pipeline's cached fullscreen viewport/scissor from the current
         *        swapchain extent, on the primary thread and before the scene content is recorded
         *
         * A resize changes the extent the cached values were built from, and begin_pipeline() pushes
         * the cached values - so they are refreshed once per frame here, for every pipeline that can
         * draw (the scene pipelines, the skybox/post chain, the G-buffer, deferred lighting and TAA).
         */
        void update_pass_geometry();

        /**
         * @ingroup runtime
         * @brief record the frame's back half through the composed graph
         *
         * THE ONE RECORDING PATH: the graph records the scene chain and the post chain (see record_post_graph),
         * after this function has checked that the frame is recordable at all. An ineligible frame (no G-buffer
         * pipeline) is DEFINED rather than failed - the swapchain image is cleared to the background colour - so a
         * frame loop survives a pipeline that failed to build; a frame whose POST or OVERLAY pass is missing is
         * refused by the graph and fails with one log line.
         * @return true when a fullscreen pass actually wrote the SWAPCHAIN image (the HDR frame's post-processed
         *         result), false when the frame was refused before recording the graph
         */
        [[nodiscard]] bool record_post_process();
        [[nodiscard]] rhi::error record_post_graph();
        [[nodiscard]] rhi::error finish_post_graph();
        /**
         * @brief whether the FXAA pass is this frame's LAST writer (the frame's question: the composite's
         *        target and pipeline variant, the overlay's caller, set_fxaa() and the feature registry all ask it)
         */
        [[nodiscard]] bool post_fxaa_active() const noexcept;
        /**
         * @brief whether the UPSCALE pass is this frame's LAST writer
         *
         * The frame's question, exactly as `post_fxaa_active` is: the composite's target and pipeline
         * variant, the overlay's caller, the feature registry and `frame_facts::upscale_resolves` all ask it.
         * It is true only BELOW render_scale 1.0 - at 1.0 the render chain IS the output, so a resolve would be
         * a same-size resample that costs a pass and changes nothing, and the frame stays exactly the frame it
         * has always been.
         */
        [[nodiscard]] bool post_upscale_active() const noexcept;
        /**
         * @brief the debug overlay, drawn INSIDE the instance of whichever pass is the frame's last writer
         *
         * A static thunk because a pass's frame takes a plain function pointer and a context: what it calls is this
         * class's `record_overlay_if_enabled`, which is a member. The FXAA pass gets it on the frames it runs and
         * the composite on the frames it does not - one callback, handed to exactly one of them per frame.
         * THE HANDLE IS THE CONTRACT'S (abi 20, see `pass::draw_callback::record`): the third-party overlay's
         * recorder is not a contract consumer, so this thunk derives the native handle once.
         */
        static void draw_overlay_after(void* parent, rhi::command_buffer& commands,
                                       deren::promise::rhi::command_buffer_begin_info const& begin);
        static rhi::error finish_overlay_after(void* parent, deren::promise::rhi::command_buffer& commands,
                                               deren::promise::rhi::rendering_info const& rendering);
        /** @brief the overlay, when it should draw into @p commands (inside the caller's instance): it records
         *         its segment under @p begin and the segment is executed here */
        void record_overlay_if_enabled(rhi::command_buffer const& commands,
                                       deren::promise::rhi::command_buffer_begin_info const& begin);
        /// the recorded overlay segment, waiting for @c finish_overlay_after
        rhi::mergeable_command_buffer_ref overlay_segment = {};
        rhi::mergeable_command_buffer_ref output_overlay_segment = {};
        void* output_overlay_context = nullptr;
        output_overlay_recorder output_overlay_record = nullptr;
        bool scene_color_required = false;
        rhi::error finish_overlay_if_enabled(rhi::command_buffer& commands, rhi::rendering_info const& rendering);

        /** @brief end the rendering instance / render pass and finish recording;
         *         end_recording_failed when vkEndCommandBuffer fails */
        frame_status end_recording();
        /** @brief submit the recorded command buffer and present the image (recreating the
         *         swapchain when presentation reports out of date); submit_failed /
         *         present_failed on fatal errors */
        frame_status submit_and_present();

        /**
         * @ingroup runtime
         * @brief create a named pipeline from raw SPIR-V and cache it in the runtime. The first
         *        pipeline created becomes the runtime's DEFAULT pipeline (implicitly); primitives
         *        with default semantics draw with it. Every pipeline is heap-native and layout-less,
         *        so any number of them can coexist in one scene (leaves choose by name).
         * @param pipeline_name the pipeline's name (used by primitives to request it, and by
         *        render_environment to bind it); must be unique
         * @param fragment_shader_code raw SPIR-V binary of the fragment shader
         * @param mesh_vertex_shader_code raw SPIR-V binary of the MESH stage, which IS the vertex stage
         *        since step 4 (docs/mesh_shaders.md): a name without a mesh module is an ERROR rather
         *        than a fallback
         * @param meshlet_shader_code the meshlet form of that stage - one workgroup per meshlet, culled
         *        against the camera; optional, and preferred over the mesh form where it exists
         * @return success, or an error message on failure
         * @note thread-safe (registry guarded), but call OUTSIDE the frame loop: recording
         *       workers read the registry lock-free during a frame (see record_main_segment's
         *       concurrency note), so mid-frame registration would race them. Register at setup
         *       or between frames (while idle).
         */
        std::expected<void, deren::utility::vessel::string>
        make_pipeline(std::string_view pipeline_name, std::span<std::uint8_t const> fragment_shader_code,
                      // THE MESH FORM, which is the pipeline itself since step 4 (docs/mesh_shaders.md): the vertex stage is
                      // gone, so a name without a mesh module is an ERROR rather than a fallback. Stored under @p pipeline_name
                      // in `mesh_pipelines`, which is what a session that binds by name looks in first.
                      std::span<std::uint8_t const> mesh_vertex_shader_code,
                      // ... AND THE MESHLET FORM OF IT (docs/mesh_shaders.md step 3), the same shape again one level in: one
                      // workgroup per meshlet, culled against the camera, stored in `meshlet_pipelines` under the same name
                      // and preferred by the named sessions over the mesh form.
                      std::span<std::uint8_t const> meshlet_shader_code = {});

        /**
         * @brief build the VISIBILITY RASTER PIPELINE (visibility-buffer v0.3b scaffolding): a mesh stage + the
         *        id-only fragment over ONE `r32_uint` target with the depth test on
         *
         * @note IT IS NOT BOUND YET - the raster lane that records the dispatch is the next step. Building it here
         *       keeps a pipeline-creation failure at startup (where every other pipeline's failure is reported)
         *       instead of in the middle of a frame, and it proves the mesh-stage/mesh-fragment pair over an
         *       INTEGER target is creatable with the heap-native push block the stage declares.
         * @param mesh_code the mesh module's SPIR-V (visibility.mesh.spv)
         * @param fragment_code the fragment module's SPIR-V (visibility.frag.spv)
         * @return nothing, or the reason the pipeline could not be created
         */
        [[nodiscard]] std::expected<void, deren::utility::vessel::string>
        make_visibility_pipeline(std::span<std::uint8_t const> mesh_code, std::span<std::uint8_t const> fragment_code);

        /**
         * @ingroup runtime
         * @brief register the CHARACTER-FORWARD pipeline under @p pipeline_name
         *
         * A SEPARATE ENTRY POINT FROM make_pipeline rather than an overload of it, because that one builds
         * the FORWARD FAMILY's pipeline - the swapchain format, src-alpha blending, depth LESS_OR_EQUAL -
         * which is right for a leaf that shades straight into the display target and wrong for this stage in
         * all three. This one goes through `core::make_character_forward_pipeline`: ONE HDR target, blending
         * OFF, depth compare EQUAL (see that builder for why each of the three is forced rather than chosen).
         *
         * The result lands in the SAME two registries (`mesh_pipelines` / `meshlet_pipelines`) under the same
         * name, so a session that binds by name finds it through the one lookup every forward session already
         * performs. That is what lets the character-forward pass get its pipeline by setting
         * `render_environment::default_name` and nothing else - no binder change, no redirect flag.
         *
         * It does NOT become the implicit default: `default_pipeline_name` is left alone, because a frame
         * whose leaves are drawn before any character pipeline is registered must not silently acquire one.
         */
        std::expected<void, deren::utility::vessel::string>
        make_character_forward_pipeline(std::string_view pipeline_name, std::span<std::uint8_t const> fragment_shader_code,
                                        std::span<std::uint8_t const> mesh_vertex_shader_code,
                                        std::span<std::uint8_t const> meshlet_shader_code = {});

        /**
         * @ingroup runtime
         * @brief register the OVERLAY (multiply) pipeline under @p pipeline_name
         *
         * THE THIRD ENTRY POINT OF THE SAME SHAPE, and the third set of states: `make_pipeline` builds the
         * forward family's (swapchain format, src-alpha blending, depth LESS_OR_EQUAL),
         * `make_character_forward_pipeline` the toon stage's (HDR target, blending off, depth EQUAL), and this
         * one the article's two masks' (HDR target, `dst = src * dst`, depth LESS_OR_EQUAL). It goes through
         * `core::make_overlay_pipeline`, which states why each of those is forced - including why the depth
         * compare cannot be the toon stage's `EQUAL`.
         *
         * It lands in the same two registries and, like the toon pipeline, never becomes the implicit default.
         * A device that refuses it is not a failure of the run: the pass takes an EMPTY name to mean "draw no
         * overlay" (`character_forward_frame::overlay_pipeline_name`), because the only alternative - drawing
         * the masks with the toon pipeline - would paint two shaded quads over the face.
         */
        std::expected<void, deren::utility::vessel::string>
        make_overlay_pipeline(std::string_view pipeline_name, std::span<std::uint8_t const> fragment_shader_code,
                              std::span<std::uint8_t const> mesh_vertex_shader_code,
                              std::span<std::uint8_t const> meshlet_shader_code = {});

        /**
         * @ingroup runtime
         * @brief create the ARTICLE'S ① 描边 (inverted hull) pipeline under @p pipeline_name
         * @param pipeline_name the name the pipeline is registered under (the runtime's
         *        `outline_pipeline_name = "outline"`)
         * @param fragment_shader_code raw SPIR-V of outline.frag (the article's inverted-hull fragment stage)
         * @param mesh_vertex_shader_code raw SPIR-V of pbr.mesh - the geometry is the outline's mesh stage,
         *        because a hull has to push its vertices outward and only that stage does (see `pbr.slang`)
         * @param meshlet_shader_code raw SPIR-V of the meshlet form, or empty when there is none
         * @return success, or an error message on failure
         *
         * THE FOURTH ENTRY POINT OF THE SAME SHAPE, and the fourth set of states: `make_pipeline` builds the
         * forward family's (swapchain format, src-alpha blending, depth LESS_OR_EQUAL), `make_character_forward_pipeline`
         * the toon stage's (HDR target, blending off, depth EQUAL), `make_overlay_pipeline` the article's two
         * masks' (HDR target, `dst = src * dst`, depth LESS_OR_EQUAL), and this one the ① 描边 hull's (HDR
         * target, opaque blend, depth LESS_OR_EQUAL). It goes through `core::make_outline_pipeline`, which
         * states why each of those is what it is.
         *
         * IT LANDS IN THE SAME TWO REGISTRIES AND, LIKE THE OTHER TWO FAMILY PIPELINES, NEVER BECOMES THE
         * IMPLICIT DEFAULT: it declares ONE colour attachment, so a default-semantics leaf drawn by it would
         * paint an unlit hull where a shaded surface belongs. A device that refuses it is not a failure of the
         * run: the pass takes an EMPTY name to mean "draw no outline"
         * (`character_forward_frame::outline_pipeline_name`), which is the frame this renderer produced before ①
         * landed.
         */
        std::expected<void, deren::utility::vessel::string>
        make_outline_pipeline(std::string_view pipeline_name, std::span<std::uint8_t const> fragment_shader_code,
                              std::span<std::uint8_t const> mesh_vertex_shader_code,
                              std::span<std::uint8_t const> meshlet_shader_code = {});

        /**
         * @ingroup runtime
         * @brief make @p pipeline_name the runtime's default pipeline (the one default-semantics
         *        primitives draw with; see make_pipeline for the implicit first-pipeline default)
         * @param pipeline_name a pipeline previously created via make_pipeline()
         */
        void set_default_pipeline(std::string_view pipeline_name);

        /**
         * @ingroup runtime
         * @brief turn clustered light culling on/off (no-op without the cluster PASS's pipeline)
         * @param enabled true = the shading stage loops only its cluster's light list
         * @note CPU-side only (the flag rides the light UBO's cluster_grid.w lane): the next frame's
         *       cluster pass and shading both read it, so it is safe to toggle mid-run.
         */
        void set_clustered_lights(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief turn the TOON CHARACTER STAGE on/off
         *
         * OFF BY DEFAULT, and that is the feature's contract rather than a conservative choice: the stage
         * re-shades the scene's opaque leaves over the lit frame, so with it on every opaque surface in the
         * scene is drawn by the character pipeline - which is what a character viewer wants and what a
         * scenario comparing against the pre-existing references must not have.
         *
         * @param enabled true = the character-forward pass records this frame (when there is opaque geometry
         *        to re-shade and the pipeline was created); false = it is skipped without even resolving
         * @note CPU-side only: the flag rides `feature_facts::character_forward_pending`, which the pass's
         *       gate reads, so it is safe to toggle mid-run - the next frame's stage sees it.
         */
        void set_character_forward(bool enabled) noexcept;

        /**
         * @brief whether the character-forward pipeline exists, i.e. whether the toon stage CAN run
         *
         * The pipeline needs the mesh stage, so a device without `VK_EXT_mesh_shader` registers none - and a
         * switch offered for a stage that cannot draw is the bug `feature_available` exists to prevent. This is
         * that question asked of the registry rather than of the knob.
         */
        [[nodiscard]] bool character_forward_ready() const noexcept;

        /**
         * @ingroup runtime
         * @brief draw the character stage with the GAME-SHADER model instead of the old chain
         *
         * WHAT IT SELECTS, EXACTLY: the pipeline name `make_character_forward_frame` hands the pass - see
         * @ref game_toon_pipeline_name. It does NOT turn the stage on: `character_forward` remains the stage
         * switch, so the A/B can hold "the game model" from "the stage exists".
         *
         * OFF BY DEFAULT: a run that does not ask for it gets the frame the old chain produces.
         * @note CPU-side only: read while the frame is COMPOSED, so a mid-run toggle is seen by the next frame
         *       and disturbs no in-flight recording.
         */
        /**
         * @brief shape/colour of the screen-space depth rim, for the GameToon profile-on chain
         *
         * The captured viewer's hair/face contour is a depth-contour term; the renderer's game-shader chain carries a
         * dedicated sampled-depth pass for it (`deren.engine.pass.game_toon_depth_rim`, which the post graph records
         * only while `game_toon_active()`), and this setter configures THAT pass. The article's `toon_screen_rim`
         * and the Goo chain's `goo_rim` are deliberately not touched: this knob belongs to the game chain's
         * profile, and retuning another chain's stage from it would make two experiments one parameter.
         * `strength = 0` keeps the contour off.
         */
        void set_toon_screen_rim(float width, float scale, float strength, float r, float g, float b) const noexcept;

        void set_game_toon(bool enabled) noexcept;

        /**
         * @brief whether the GAME-SHADER model's pipeline exists, i.e. whether `game_toon` can select anything
         *
         * Asked of the registry rather than of the knob, exactly as `goo_toon_ready` is: the pipeline needs the
         * mesh stage, so a device without `VK_EXT_mesh_shader` registers none.
         */
        [[nodiscard]] bool game_toon_ready() const noexcept;

        /**
         * @brief whether THE GAME-SHADER MODEL IS THE ONE DRAWING this frame: `game_toon` on AND its pipeline there
         *
         * The same single-predicate rule as `goo_toon_active`: `make_character_forward_frame` chooses the name
         * with it, and a stage that must stay silent under the new model asks this rather than recomposing the
         * two halves (a knob on without a pipeline must not silence the old rim and draw nothing).
         */
        [[nodiscard]] bool game_toon_active() const noexcept;

        /**
         * @ingroup runtime
         * @brief HOW THE RUNTIME REACHES A MATERIAL'S TOON MAPS, without knowing what a sidecar is
         *
         * WHY A CALLBACK RATHER THAN THE DATA: the toon maps are named in a `.toon.tsv` beside the model, and
         * the module that reads it lives in `gltf_loader` - which `deren_engine` deliberately does not depend
         * on (see that target's note: the engine is loader-agnostic). So the runtime cannot store a sidecar, and
         * it must not learn what one is. What it CAN say is what it needs: given a material's NAME and one of
         * the four `toon_slot` lanes, the texture input for it, and the artist's `_Use` bits for that material.
         * The APPLICATION is the layer that links both, so the application installs this.
         *
         * A NULL `texture` MEANS "THIS RENDERER HAS NO TOON SOURCE", and then every primitive's toon block stays
         * empty - which is every model that is not a character, and every build that never installs one. A null
         * `flags` with a live `texture` is allowed and means "every lane that resolved is wanted"; the two are
         * separable because a caller may have the maps without the sidecar's switches.
         */
        struct toon_lookup {
            void* parent = nullptr;
            /// the texture input for @p lane of @p material_name, or an INVALID one when the material has no such
            /// map OR the artist's `_Use` flag is off - the two collapse HERE on purpose, because to a shader
            /// they are one instruction ("do not read a ramp") and the record carries no enable word for it (see
            /// `material_record::toon_indices`). The sidecar keeps them apart for diagnosis, and the application
            /// is where the distinction is consumed.
            texture_input (*texture)(void* parent, std::string_view material_name, toon_slot lane) = nullptr;
            /// the COLOUR for @p lane of @p material_name, or WHITE when the material has no such row.
            ///
            /// SEPARATE FROM `texture` BECAUSE IT CAN BE: a caller may have the maps and not the colours (an older
            /// sidecar), and a null callback here leaves every lane at the neutral white `toon_inputs` starts with -
            /// which is the same state a material with no `color` row reaches, and for the same reason.
            glm::vec4 (*colour)(void* parent, std::string_view material_name, toon_colour_lane lane) = nullptr;
            /// ONE SIDECAR SCALAR of @p material_name, or @p fallback when the material states none.
            ///
            /// THE THIRD CALLBACK EXISTS FOR A BLEND STATE, which is the one toon fact that is not a map, not a
            /// colour and not a family: the author's transparent variant is selected by a MATERIAL PROPERTY
            /// (`_TransParentToon`) and its blending by a PAIR OF NUMBERS (`_SrcBlend 5` / `_DstBlend 10` on
            /// chen's `cloth_02`), and in this port neither glTF nor the family can express it - glTF's
            /// `alphaMode` on that material is OPAQUE. So the runtime asks the sidecar for the two numbers by
            /// NAME, exactly as it asks for the two maps and the colours, and the honesty of that is the point:
            /// "this surface is alpha-blended" gets to be a statement the ASSET makes rather than a material name
            /// or a family the port hard-codes. See `toon_inputs::alpha_blend`.
            float (*scalar)(void* parent, std::string_view material_name, std::string_view row, float fallback) = nullptr;
        };

        /**
         * @ingroup runtime
         * @brief install the toon map source used by the NEXT import (see toon_lookup)
         * @note the source must stay valid through the import. The lookup is read while `import_scene` builds each
         *       primitive's `primitive_create_info`, so a lookup installed after the import has no effect on
         *       what was imported - which is the honest behaviour for a source rather than a mystery.
         */
        void set_toon_lookup(toon_lookup const& lookup) noexcept;

        /**
         * WHERE THIS RENDERER GETS A MATERIAL'S TOON MAPS (see `toon_lookup`). Empty by default, and then every
         * primitive's toon block stays empty - which is what makes "no source installed" and "no sidecar beside
         * this model" the same state rather than two to handle.
         */
        /// named `toon_lookup_source` rather than `toon_lookup`: the struct above is `toon_lookup`, and a
        /// member of that name would hide the type inside this class's scope
        toon_lookup toon_lookup_source = {};

        /**
         * @ingroup runtime
         * @brief enable directional shadow mapping: fills the light UBO with an orthographic
         *        view-proj framing the given scene bounds (plus the light direction, matching
         *        the sky sun). Must be called after the models exist (the shadow pass draws them).
         * @param scene_center world-space center of the shadow frustum (usually the scene bounds
         *        center after the scene offset is applied, i.e. where the models actually sit)
         * @param scene_radius conservative radius covering all shadow casters
         * @note requires the shadow PASS's pipeline (deren.engine.pass.shadow, created by create_passes()); no-op otherwise
         */
        void enable_shadows(glm::vec3 const& scene_center, float scene_radius);

        /**
         * @ingroup runtime
         * @brief enable or disable main-pass frustum culling (BVH vs camera frustum)
         * @param enabled true (default) culls leaves outside the view frustum before drawing
         */
        void set_frustum_culling(bool enabled) noexcept {
            this->frustum_culling = enabled;
        }

        /**
         * @ingroup runtime
         * @brief enable or disable the directional shadow each frame
         * @param enabled true (default) records the shadow pass and samples the map; false skips
         *        the depth pass - pbr.frag then skips calc_shadow entirely (fully lit)
         * @note requires enable_shadows() to have succeeded. Flag-only toggle: nothing is cleared
         *       and no command is recorded; the shader simply stops sampling the stale map
         */
        void set_shadow_enabled(bool enabled);

        /**
         * @ingroup runtime
         * @brief ask for ray-traced sun shadows ([render] rt_shadows)
         * @param enabled true = shadows are traced against the scene's acceleration structures
         * @note the request is granted only on a device with ray queries (core::ray_query_available);
         *       everywhere else, and while the flag is false, the cascaded shadow maps are what the
         *       shading stages sample and nothing about the frame changes
         * @note the structures themselves are built by the first frame that records with the flag on,
         *       because the caster set they are built from is only complete once the scene is loaded
         */
        void set_rt_shadows(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief ask for ray-traced reflections ([render] rt_reflections)
         * @param enabled true = the deferred stage composites a traced reflection term
         * @note granted only on a device with ray queries. The structures are shared with the ray-traced
         *       shadows, so asking for either feature builds them.
         */
        void set_rt_reflections(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief restrict ray-traced reflections to an optional material whitelist
         * @param cloth true = materials in the loader's `cloth` toon family receive the reflection
         * @param strength composite multiplier in [0, 1]; 0 disables the term, 0.35 is the intended subtle amount
         * @param materials comma-separated, case-insensitive name substrings; empty = only the cloth family
         * @note the whitelist is resolved while a scene is imported, so call this before the scene load. It
         *       is stored as a bit in each material record (`info.rt_reflection`), which is why a later change
         *       does not retroactively affect materials already imported.
         */
        void set_rt_reflection_whitelist(bool cloth, float strength, deren::utility::vessel::string materials);

        /**
         * @ingroup runtime
         * @brief set the number of reflection rays per pixel ([render] rt_reflection_samples)
         * @param samples 1 = mirror trace with the roughness fallback; 2-4 = GGX-distributed samples
         * @note clamped to [1, 4]. Ignored without ray-traced reflections.
         */
        void set_rt_reflection_samples(std::uint32_t samples) noexcept;

        /**
         * @ingroup runtime
         * @brief whether the alphaMode MASK bake runs when the structures are built ([render] rt_mask_bake)
         * @param enabled false = masked geometry is built OPAQUE, i.e. solid to every ray
         * @note a no-op without ray-traced shadows (no structures, no bake), so a frame
         *       with them off is byte-identical either way. It exists as a knob because the bake is an
         *       approximation - a triangle is either in the structure or not, while the raster path discards
         *       per fragment - and the size of that difference is what its measurement compares (see
         */
        void set_rt_mask_bake(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief whether skinned casters are re-skinned and their structures refitted every frame
         *        ([render] rt_skin_bake)
         * @param enabled false = the structures keep whatever pose they were last built or refitted in
         * @note the structures are built from the model-space bind pose (see acceleration_structure::add), so
         *       without this pass a traced shadow of an animated mesh is cast by the mesh where it is NOT -
         *       default, and unlike set_rt_mask_bake it is read every frame: the pass runs per frame, so the
         *       flag can be flipped at any time and the next frame's traced shadows follow.
         */
        void set_rt_skin_bake(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief THE VISIBILITY BUFFER'S SWITCH ([render] visibility_buffer): record the opaque path through the
         *        GPU-driven id raster + compute resolve instead of the fragment G-buffer pass
         * @param enabled true = every ADMITTED frame records the visibility lanes and skips the geometry lane;
         *        false = the geometry lane records exactly what it always did (the byte-identical default)
         * @note ALL-OR-NOTHING PER FRAME: a frame one admission clause cannot carry records the geometry lane for
         *       every leaf and says why ONCE (see deren::engine::visibility::admission). Two G-buffer authors in
         *       one frame is the failure mode this gate exists to make impossible.
         * @note startup-order safe: called after create_passes() (the gate also asks whether the two pipelines
         *       exist), and read per frame, so a later flip takes effect on the next frame
         */
        void set_visibility_buffer(bool enabled) noexcept;
        void set_visibility_texture_streaming(bool enabled) noexcept {
            texture_streaming.set(enabled);
        }
        /// Select static LOD0 runs on admitted visibility frames; takes effect next frame.
        void set_subtilis(bool enabled) noexcept;
        void set_subtilis_error_px(float value) noexcept;
        void set_subtilis_hysteresis(bool enabled) noexcept;
        /// M2: let the GPU write an eligible item's cut run and mesh-task command instead of the CPU.
        void set_subtilis_gpu_cut(bool enabled) noexcept;
        /// Per-frame page upload budget, shared by every source. Takes effect next frame.
        void set_subtilis_page_upload_bytes(std::uint64_t value) noexcept;
        /// Resident page-slot arena budget, shared by every uploaded source.
        void set_subtilis_resident_page_bytes(std::uint64_t value) noexcept;
        void set_software_raster(bool enabled) noexcept;
        void set_software_raster_threshold_px(float value) noexcept;
        [[nodiscard]] bool subtilis_enabled() const noexcept {
            return this->subtilis_on;
        }
        /// The [render] visibility_buffer request itself; the effective lane is chosen per frame.
        [[nodiscard]] bool visibility_buffer_requested() const noexcept {
            return this->visibility_buffer_on;
        }
        /// The [render] software_raster request itself; software_raster_available() is the session.
        [[nodiscard]] bool software_raster_requested() const noexcept {
            return this->software_raster_on;
        }
        [[nodiscard]] bool rt_shadows_requested() const noexcept {
            return this->rt_shadows;
        }
        [[nodiscard]] bool rt_reflections_requested() const noexcept {
            return this->rt_reflections;
        }

        /** @brief whether the visibility path's two passes exist AND both built their pipelines this session */
        [[nodiscard]] bool visibility_available() const noexcept;
        /** @brief whether the software-raster passes and their resources are ready this session */
        [[nodiscard]] bool software_raster_available() const noexcept;
        /** @brief whether the ray-query device and the ray-traced shadow pass can run this session */
        [[nodiscard]] bool rt_shadows_available() const noexcept;
        /** @brief whether the ray-query device and the reflection pass can run this session */
        [[nodiscard]] bool rt_reflections_available() const noexcept;

        /**
         * @ingroup runtime
         * @brief whether ANY ray-traced feature is asking for the acceleration structures
         * @note the structures serve both ray-traced features, so they are built when either wants them -
         *       and they must be, because both pipelines declare the top level structure as a descriptor:
         *       a shader that statically uses a binding needs it to have been written, whether or not the
         *       branch that reads it runs.
         */
        [[nodiscard]] bool rt_structures_wanted() const noexcept;

        /** @brief whether ray-traced shadows are actually on (asked for AND the device can do it) */
        [[nodiscard]] bool rt_shadows_active() const noexcept;

        /** @brief whether ray-traced reflections are actually on (asked for AND the device can do it) */
        [[nodiscard]] bool rt_reflections_active() const noexcept;

        /**
         * @brief the import-time whitelist test: cloth family, or a configured name substring
         * @param material_name the glTF material name (the last place it exists)
         * @param toon_family the loader's classification of that name (6 == cloth)
         */
        [[nodiscard]] bool rt_reflection_material_matches(std::string_view material_name,
                                                          std::uint32_t toon_family) const noexcept;

        /**
         * @ingroup runtime
         * @brief select the specular BRDF model preset (pbr.frag, gui "brdf model" combo):
         *        0 = GGX + joint Smith (default), 1 = GGX + height-correlated Smith,
         *        2 = Beckmann + Smith, 3 = Blinn-Phong + Smith
         * @param model preset id (clamped to the valid range)
         * @note CPU-side only: the value rides the light UBO's std140 padding and is copied into
         *       the paced slot's buffer every frame, so this is safe at any time (GUI included)
         */
        void set_brdf_model(std::int32_t model) const noexcept;
        /**
         * @ingroup runtime
         * @brief select the diffuse BRDF model (pbr.frag, gui "diffuse model" combo):
         *        0 = Lambert (default), 1 = Oren-Nayar
         * @param model model id (clamped)
         * @note same timing rule as set_brdf_model
         */
        void set_diffuse_model(std::int32_t model) const noexcept;
        /**
         * @ingroup runtime
         * @brief linear exposure scale applied to the rendered image before tonemapping
         *        (pbr.frag / skybox.frag read it from the light UBO / skybox push constant)
         * @param exposure multiplier (1 = unchanged; clamped to a sane 0.05 .. 20 range)
         * @note same timing rule as set_brdf_model: CPU-side only, copied into the paced slot
         *       every frame, so this is safe at any time (GUI slider included)
         */
        void set_exposure(float exposure) noexcept;
        void set_tone_mapping(std::int32_t mode) noexcept;
        void set_environment(float rotation_degrees, float strength, std::int32_t background, glm::vec3 color,
                             float blur) const noexcept;
        /**
         * @ingroup runtime
         * @brief publish the FACE SDF's head frame (scene block slot 749) for the next frame
         *
         * WHY THE APPLICATION PROVIDES THIS RATHER THAN THE RUNTIME: the head frame comes from a BONE, and bones live
         * in the loader's skeleton - which `deren_engine` deliberately does not depend on (the engine is
         * loader-agnostic, the same reason `set_toon_lookup` exists). So the layer that links both resolves the
         * head joint and hands the three axes over, and the runtime only stores and uploads them.
         *
         * ARBITRARY-TIME, like `set_exposure`: it writes `head_state` and the next `pace_and_acquire` copies that
         * into the paced slot, so a frame already in flight keeps the frame it started with. Calling it every
         * frame is how a model whose head TURNS stays correct; calling it once is correct for a model that cannot
         * turn its head, which is what this repository's only SDF-bearing model is.
         */
        /**
         * @brief publish the toon stage's LIGHT RIG (the sun/head-light split and the chain's global scalars)
         *
         * The character stage's global numbers are one block rather than fields of every material record - see
         * `deren::engine::toon_rig` for what belongs there and `deren::engine::render_layout::heap_slots::toon_rig` for why it
         * is safe to write outside the frame path: nothing rewrites it while a frame is in flight, so a call from the import
         * path or from a settings change cannot be read half-written. It MEANS the call must be made BEFORE the frame loop
         * starts (or between frames), which is what the application does.
         */
        void set_toon_rig(toon_rig const& rig) const noexcept;
        void set_head_basis(head_ubo const& basis) noexcept;
        /// publish one character's head frame; `index` must be < `max_game_toon_characters`. The one-argument
        /// overload above is the index-0 shorthand that keeps every single-character caller unchanged.
        void set_head_basis(std::uint32_t index, head_ubo const& basis) noexcept;
        /**
         * @ingroup runtime
         * @brief the current exposure scale (see set_exposure)
         */
        [[nodiscard]] float exposure() const noexcept;

        /**
         * @ingroup runtime
         * @brief cel/toon shading: quantize the direct-light diffuse falloff (and harden the
         *        shadow edge / the specular lobe) into @p steps bands
         * @param steps 0 = plain PBR (default); 2..8 = band count (rounded, clamped)
         * @param softness band edge width in normalized [0,1] space (0.01..0.5); smaller = harder
         *        cel edges
         * @note same timing rule as set_exposure: CPU-side, copied into the light UBO every frame
         */
        void set_toon_shading(float steps, float softness) noexcept;
        /**
         * @brief a scale on the sun's radiance (0..3; 1.0 = the shading path's constant unchanged).
         * @note the furnace mode forces the lane to 0 whatever this says - it turns the sun OFF, and a
         *       slider must not be able to argue with that.
         */
        void set_sun_intensity(float scale) noexcept;

        /**
         * @ingroup runtime
         * @brief move the sun: `[lighting] sun_direction`, pointing FROM the surface TOWARD the sun
         *
         * ONE CALL MOVES EVERYTHING THAT MUST AGREE. The light UBO is rebuilt with this direction (the
         * shading's `light_dir` and the shadow cascades' matrices), the sky reads the same field out of that
         * UBO for its disc, and the env bake took it at startup - so a moved sun is a moved sun everywhere
         * rather than a new shadow direction under an old sky.
         *
         * A CHANGE INVALIDATES THE CACHED SHADOW FIT: the cascades are fitted in light space, so they are only
         * valid for one direction - the same invalidation a new light setup does. Setting the SAME direction
         * again is free, which is what lets a caller mirror it every frame.
         *
         * @param direction the sun's direction in world space, unnormalized; a zero vector is ignored because
         *        there is no direction in it and `normalize` would put NaNs through the whole lighting stage
         */
        void set_sun_direction(glm::vec3 direction) noexcept;

        /**
         * @ingroup runtime
         * @brief describe the frame's rectangular AREA LIGHT (the reference package's 30 m soft box)
         *
         * A SECOND LIGHT IS NOT A SECOND LIGHT IN THIS ENGINE. The shading, the shadows, the sky's disc and
         * the environment bake all read ONE directional light out of the light UBO, so an emitter is expressed
         * through it: `centre`/`axis` land in the two `area_light`/`area_light_axis` lanes appended after
         * `cluster_depth`, and the CALLER separately points the sun at the emitter (`set_sun_direction`) and
         * scales its radiance (`set_sun_intensity`). See `deren::app_config::derive_area_light`.
         *
         * @param centre    emitter centre in world space (metres)
         * @param half      HALF the emitter's side (metres); <= 0 means NO area light and writes zero to both
         *                  lanes, which is the default and the byte-identical contract
         * @param irradiance whether the emitter CONTRIBUTES ENERGY, i.e. whether the caller lets it take over
         *                  the main light's direction and radiance (v1.1). The lane's `w` component carries the
         *                  sign, because the block has no spare boolean: `half` when true, `-half` when false.
         *                  A zero `half` still writes a literal `0`, never `-0`. Note that as of v1.1 no shader
         *                  reads this lane any more (the polygon-Lambert size correction it used to gate was
         *                  deleted); the sign is kept because the wire layout is pinned and the value is what a
         *                  capture can be audited against.
         * @param axis      the emitter's normal (centre -> target), unnormalized; only read while `half > 0`
         * @param penumbra  the shadow's penumbra radius in WORLD metres (0 = the shadow keeps its hard edge)
         * @note CPU-side and idempotent, copied into the light UBO every frame; unlike `set_sun_direction` it
         *       does NOT invalidate the cached shadow fit - the cascades are fitted to the sun's direction, and
         *       this only widens the lookup inside them. `enable_shadows` rebuilds `light_state` from scratch,
         *       so a caller that enables shadows must call this AFTER that (the frame loop does).
         */
        void set_area_light(glm::vec3 const& centre, float half, bool irradiance, glm::vec3 const& axis,
                            float penumbra) const noexcept;

        /**
         * @ingroup runtime
         * @brief bloom amount for the post-process pass (bright-pass threshold + blend weight)
         * @param intensity how much of the blurred bright pass is added back (0 disables bloom)
         * @param threshold linear luminance subtracted in the bright pass (visible range 0..0.75:
         *        brightest highlights glow); both are clamped to sane ranges
         * @note same timing rule as set_exposure: CPU-side, copied into the post push constants
         */
        void set_bloom(float intensity, float threshold) noexcept;
        /**
         * @ingroup runtime
         * @brief enable/disable FXAA and set its two knobs
         * @param enabled when true the composite renders into a display-referred (gamma-encoded) LDR image and an
         *        extra fullscreen pass anti-aliases it into the swapchain; when false the composite writes the
         *        swapchain directly (no extra pass, no LDR read)
         * @param subpixel sub-pixel term strength, 0..1 (0 = pure directional blend; higher also blends away the
         *        single-pixel aliasing FXAA leaves on near-axis-aligned edges)
         * @param edge_threshold relative luma contrast below which a pixel counts as flat and is left untouched
         *        (FXAA default 0.166; lower = more edges treated, softer image)
         * @note requires the FXAA PASS's pipeline (deren.engine.pass.fxaa, created by create_passes()); without it
         *       the flag has no effect. CPU-side, copied into the post push constants every frame (same timing
         *       rule as set_exposure)
         */
        void set_fxaa(bool enabled, float subpixel = 0.75f, float edge_threshold = 0.166f) noexcept;

        /**
         * @ingroup runtime
         * @brief cap the render loop at @p fps frames per second (0 or less = uncapped)
         *
         * A frame limiter, not a present-mode choice: with Mailbox - and, measured, even with
         * FIFO_LATEST_READY - the loop free-runs as fast as the CPU can record, which burns most of a
         * core producing frames nobody sees. The wait lives in pace_and_acquire() so it is attributed
         * to the pace phase and never happens while a swapchain image is in flight. 0 is the default because
         * that is the mode a throughput measurement needs.
         */
        void set_max_fps(double fps) noexcept;

        /** @brief whether the FXAA pass is currently enabled (see set_fxaa) */
        [[nodiscard]] bool fxaa() const noexcept {
            return this->fxaa_on;
        }

        /**
         * @ingroup runtime
         * @brief enable/disable the GPU pass timing read-back
         * @param enabled when true (the default) every frame records one timestamp per pass
         *        boundary and the completed measurements are averaged over one second of wall time,
         *        logged once per window and exposed through gpu_timing_summary(); the whole-session
         *        average is logged when the runtime shuts down; when false no timestamp is
         *        written and nothing is read back
         * @note the switch only matters on devices that can timestamp at all
         *       (core::gpu_timing_available()); the marks themselves are a handful of
         *       vkCmdWriteTimestamp calls per frame, so the cost of leaving it on is negligible -
         *       this exists for a measurement-free profile run
         */
        void set_gpu_timings(bool enabled) noexcept {
            this->gpu_timings_enabled = enabled;
            // one switch for measure this frame: the CPU phases follow the GPU marks
            this->cpu_timings.set_enabled(enabled);
        }
        /** @brief overlap host presentation with next-frame preparation when the backend supports it. */
        void set_async_present(bool enabled) noexcept {
            this->async_present_enabled = enabled;
        }

        /** @brief whether GPU pass timings are being collected (see set_gpu_timings) */
        [[nodiscard]] bool gpu_timings() const noexcept {
            return this->gpu_timings_enabled;
        }

        /**
         * @ingroup runtime
         * @brief report of the current timing window: the mean GPU milliseconds per pass
         * @return e.g. "gpu:  shadow 0.11  main 0.24  bloom 0.01\n     composite 0.08  fxaa 0.00
         *         tail 0.00\n     total 0.43 ms" (broken over lines to fit the narrow overlay
         *         panel), or a short "off"/"unavailable"/"collecting" note
         * @note safe to call every frame (it returns the last completed window's text, which
         *       changes once per window, about once a second) - the debug overlay binds a label to it
         */
        [[nodiscard]] deren::utility::vessel::string gpu_timing_summary() const;
        /// log the WHOLE-SESSION average once, from the destructor (the point where the GPU has finished)
        void log_gpu_timing_average() const;

        /**
         * @ingroup runtime
         * @brief the furnace verification mode ([render] furnace)
         * @param enabled true = the sun is off; the constant-environment half is not implemented yet
         * @note the intent is an analytic reference: with the sun off and the environment a constant level L,
         *       a diffuse surface's outgoing radiance is exactly albedo * L, so a frame with the mode on is
         *       computable by hand and an independent estimate can be checked against it rather than agreed with.
         *       Both lanes are wired: the sun is off, and the environment is the constant cube the frame clears
         *       (see `furnace_cube_ready`).
         */
        void set_furnace(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief hand the runtime a loaded shader, by file name, for the passes that build their pipelines
         * @param name the file name a pass asks for at create time (a pass's constant)
         * @param bytecode raw SPIR-V; copied, because the caller's buffer is a local in a startup scope
         * @note THE APP IS THE SHADER LOADER and this is the hand-over: the runtime knows a shader DIRECTORY
         *       and a file format nowhere, and a pass knows neither - it asks for its by name. Register
         *       before calling create_passes(); a pass whose shader is missing says so and does not run.
         */
        void register_shader(std::string_view name, std::span<std::uint8_t const> bytecode);

        /**
         * @ingroup runtime
         * @brief run every wired pass's CREATE step: what a pass holds, built from its declaration
         * @note A pass that cannot build what it records with logs why and stays inactive. Idempotent (a pass is
         *       created once per device generation), and it must run after the samplers
         *       the pass context hands over exist. Until it runs, the
         *       passes that hold a pipeline are inactive and the frame records exactly what it did before they
         *       existed - which is why a startup failure here is a log line and not a broken frame.
         */
        void create_passes();

        /**
         * @brief re-skin every skinned caster and REFIT its structure, for this frame* @param casters the structure set's map,
         * so the request list is built from the same walk that built the structures (a caster that was skipped there has no
         * entry here and is not skinned)
         * @return whether anything was recorded
         * @param commands the frame's recording buffer, through the CONTRACT (abi 20): the job's dispatches are
         *        contract verbs, and the frame loop's caller (`structure_record_skin`) hands this frame's
         *        referenced buffer over after checking it is the primary the structure set was given.
         * @note the job writes the vertices the VERTEX shader would compute, into the buffer the structure
         *       was built from, and the refit then makes traversal see them. It has to run AFTER the
         *       animation uploaded this slot's per-joint matrices and BEFORE the frame writes the scene
         *       set's binding 16 - the ordering the mask bake's-set comment explains.
         */
        bool record_compute_skin_pass(deren::promise::rhi::command_buffer& commands,
                                      std::span<ray_tracing::caster_level const> casters);
        /// @brief refill the job's request list from the skinned casters the structure set built
        void fill_compute_skin_requests(std::span<ray_tracing::caster_level const> casters);

        /**
         * @ingroup runtime
         * @brief name the G-buffer pass's default pipeline is bound under while it records
         * @note the G-buffer pipeline is NOT registered in the runtime's named pipeline cache: it
         *       declares three color attachments, so it can only be used inside the G-buffer
         *       rendering instance (the named cache's pipelines all declare the single HDR target
         *       and are usable in the ordinary forward instance). The G-buffer pass therefore hands
         *       its pipeline to default-semantics leaves under this name - a leaf with explicit
         *       pipeline semantics still requests its name and is skipped with a log, because
         *       drawing it here would violate the instance's attachment formats.
         */
        static constexpr std::string_view gbuffer_pipeline_name = "gbuffer";

        /**
         * @brief the name the character-forward pipeline is registered under, which is what its pass binds
         *
         * THE ONE PLACE THE STRING LIVES, and it has to be reachable from three: `app_pipelines.cpp` registers the
         * pipeline under it, `make_character_forward_frame` hands it to the pass, and a log or a test that
         * wants to ask "is the toon stage's pipeline present" uses it rather than A separate literal.
         *
         * UNLIKE `gbuffer_pipeline_name`, this name IS in the runtime's registry (`mesh_pipelines` /
         * `meshlet_pipelines`): the character-forward pass binds it by setting `render_environment::default_name`,
         * and a session that binds by name looks those maps up. The G-buffer pipeline is kept OUT of them
         * because it is only ever the pass's default, whereas this one has to be findable by the one
         * lookup every forward session already performs.
         */
        static constexpr std::string_view character_forward_pipeline_name = "character_forward";

        /**
         * @brief the name the OVERLAY (multiply) pipeline is registered under, which the character-forward
         *        pass binds for its overlay group
         *
         * THE ARTICLE'S TWO FRAMEBUFFER MULTIPLIES - the eye shadow and the hair shadow - draw with this one
         * pipeline, and the state that makes them overlays rather than surfaces is the pipeline's:
         * `dst = src * dst` (see `core::make_overlay_pipeline`), with the depth test on so each mask lands only
         * on the geometry it was authored over. Registering it by NAME rather than keeping it as the pass's
         * object follows `character_forward_pipeline_name` exactly, and for the same reason: the pass is handed
         * the name (it does not hold a registry) and the session's bind callback resolves it.
         */
        static constexpr std::string_view overlay_pipeline_name = "overlay";

        /**
         * @brief the name the OUTLINE (inverted hull) pipeline is registered under, which the
         *        character-forward pass binds for its outline group
         *
         * THE ARTICLE'S ① 描边 - `MyZmdOutlineShader` - draws with this one pipeline, and the state that makes a
         * hull an outline rather than a surface is the pipeline's: FRONT faces culled (so only the pushed-out
         * back shell survives), depth compare LESS_OR_EQUAL and no blend (see `core::make_outline_pipeline`).
         * Registering it by NAME rather than keeping it as the pass's object follows
         * `overlay_pipeline_name` exactly, and for the same reason: the pass is handed the name (it does not hold
         * a registry) and the session's bind callback resolves it. An empty name means "draw no outline" - the
         * frame this renderer produced before ① landed - which is what the pass reads it as.
         */
        static constexpr std::string_view outline_pipeline_name = "outline";

        /**
         * @ingroup runtime
         * @brief the name the GAME-SHADER TOON MODEL's fragment stage is registered under
         *        (`source/shaders/toon/game_toon.slang`)
         *
         * THE SAME PASS, THE SAME FRAME AND THE SAME STATE AS `character_forward_pipeline_name` AND
         * `goo_toon_pipeline_name`: this name differs in ONE thing - which `.spv` the fragment stage came from - so
         * `[render] game_toon` swaps the shading model and nothing else. It is registered through the same
         * `make_character_forward_pipeline` for the same reason `goo_toon` is (one HDR target, depth compare
         * EQUAL, depth write off), and the name is chosen between in `make_character_forward_frame`.
         *
         * THE MODEL IS PORTED FROM `author_src`'s `ZmdToonMain.hlsl` family and verified against the original
         * cloth DXBC; the module is a plumbing milestone until the cloth branch lands (its entry still calls the
         * shared body, so `game_toon` on / `goo_toon` off reproduces the old chain's pixels).
         *
         * PRECEDENCE WHEN BOTH MODEL KNOBS ARE ON: `game_toon` wins, with a one-time diagnostic from
         * `make_character_forward_frame`; the two knobs stay separate so an A/B can move one at a time.
         */
        static constexpr std::string_view game_toon_pipeline_name = "game_toon";

        /**
         * @ingroup runtime
         * @brief create the G-buffer pipeline: the deferred path's surface-only fragment stage
         * @param fragment_shader_code raw SPIR-V of gbuffer.frag
         * @param mesh_vertex_shader_code raw SPIR-V of the MESH stage that feeds the surface write: the
         *        G-buffer reuses the forward vertex stage's work (instancing / skinning / morphing /
         *        tangents are identical, only the shading half differs), and it is required because the
         *        vertex form is gone (docs/mesh_shaders.md step 4)
         * @param meshlet_vertex_shader_code the MESHLET form of that stage - one workgroup per meshlet,
         *        culled against the camera before it emits anything; optional, and the pass keeps the
         *        mesh form when it is empty
         * @return success, or an error message on failure
         * @note the pipeline declares the three deren::engine::render_layout::gbuffer_formats targets plus the depth format,
         *       so it is only valid inside a rendering instance with exactly those attachments - the
         *       one set_gbuffer_debug() builds. Register it like any other pipeline (it is NOT the
         *       default: the G-buffer pass binds it explicitly).
         */
        std::expected<void, deren::utility::vessel::string>
        make_gbuffer_pipeline(std::span<std::uint8_t const> fragment_shader_code,
                              std::span<std::uint8_t const> mesh_vertex_shader_code = {},
                              std::span<std::uint8_t const> meshlet_vertex_shader_code = {});

        /**
         * @ingroup runtime
         * @brief create the samplers the declarations choose between (the G-buffer's NEAREST one and the post
         *        chain's LINEAR one are two of the five the heap carries)
         * @return success, or an error message on failure
         * @note the samplers must exist before create_passes(): the pass context hands every pass the five a
         *       declaration may pick, and the sampler heap is where a shader finds them.
         */
        /** @brief how many jitter positions the Halton(2,3) TAA sequence cycles through */
        static constexpr std::uint32_t taa_jitter_count = 8;

        /**
         * @brief this frame's SCENE, as the scene pass needs it (see vulkan.pass.scene::scene_frame)
         * @note the leaves, the per-slot secondary buffers and the three callbacks the pass cannot answer for
         *       itself: a fresh draw state per segment, the scheduler, and the attachment formats
         */
        [[nodiscard]] pass::scene_frame make_scene_frame() noexcept;
        /** @brief build ONE segment's draw state (the renderer holds the pipeline registry and the mode) */
        static render_environment make_scene_environment(void* parent, ::deren::engine::recording_target target, bool gbuffer);
        /** @brief the renderer's scheduler, handed to the pass so the segment fan-out stays the frame loop's */
        static void run_scene_tasks(void* parent, std::span<std::function<void()>> tasks);
        /**
         * @brief what a RESOLVER is given: this frame's resources and this runtime's three lookups
         *
         * The framework's `frame_pass::resolve` default resolves a declaration against `resolve_context`
         * (see deren.engine.pass): the resource table published for the frame, the frame identity and command buffer,
         * and the runtime's answers for the DECLARATION's keys - the set index, the extent of a resource
         * element, a pipeline name. One function, because every pass is handed the same thing.
         */
        [[nodiscard]] pass::resolve_context make_resolve_context() noexcept;
        /** @brief the extent of a declared resource element (the bloom levels, the probe grid) - the rule that
         *         used to live in `pass_extent`, now shared with the framework's resolver */
        [[nodiscard]] rhi::image_extent resolve_resource_extent(render_resource::resource_id id,
                                                                std::uint32_t element) const noexcept;
        /**
         * @brief THE CREATED IMAGE ANSWERS its EXTENT (③-D/E A1.7)
         *
         * The extent a DERIVED target was created at IS the extent its passes have to be resolved with, so the
         * SECOND copy of the size formula - the one that sat in `resolve_resource_extent` while the creation
         * site computed the same number - is gone: both the half-resolution trio and the bloom levels answer
         * from the image the engine actually created. A manager that holds nothing (only before the
         * generation is created, or after a creation the backend refused) answers the frame's extent
         * rather than a second formula.
         */
        [[nodiscard]] rhi::image_extent render_target_extent(rhi::image const* image) const noexcept;
        /**
         * @brief the pipeline a `behaviour::pipelines` name refers to
         *
         * Two places are asked, in this order: this renderer's registry (the pipelines the APP registered), and
         * then the CHAIN'S passes, each by name - because a chain's stages may share one pipeline (the post
         * chain's four bloom levels record with the composite's R16F variant). Asking the passes is what keeps this
         * chain-agnostic: no branch here names a pass.
         */
        [[nodiscard]] pass::pipeline_ref resolve_pipeline(std::string_view name) const noexcept;
        /** @brief this frame's blended geometry, as the transparent pass needs it */
        [[nodiscard]] pass::transparent_frame make_transparent_frame() noexcept;

        /**
         * @brief replace the staged clouds with a single cloud, or an empty pointer to stop drawing splats
         *
         * This is the original one-cloud entry point and stays a clear+add wrapper: the application that
         * still loads one cloud keeps calling it, while a scene with several objects stages its clouds
         * through clear_gaussian_assets()/add_gaussian_asset(). A null asset clears the stage without
         * touching anything else.
         */
        void set_gaussian_asset(std::shared_ptr<gaussian_splatting::raster_asset const> asset,
                                glm::mat4 const& model = glm::mat4{1.0f}) noexcept;

        /// @brief remove every staged cloud; the next frame records no splat stage
        void clear_gaussian_assets() noexcept;

        /**
         * @brief stage one cloud in the shared splat pass
         *
         * Every staged instance is projected, globally depth-sorted and composited by ONE pass, so adding
         * clouds does not add passes. @p stable_id must be distinct per instance for the sort's
         * deterministic tie-break; a cloud's model transform places it in world space.
         */
        void add_gaussian_asset(std::shared_ptr<gaussian_splatting::raster_asset const> asset, glm::mat4 const& model,
                                std::uint64_t stable_id) noexcept;

        /// @brief this frame's immutable splat snapshot, or an empty pointer when there is nothing to draw
        [[nodiscard]] std::shared_ptr<gaussian_splatting::raster_frame const> make_gaussian_frame() noexcept;
        [[nodiscard]] std::shared_ptr<gaussian_splatting::gpu_frame const>
        make_gaussian_gpu_frame(bool pipelines_ready) noexcept;

        /// @brief whether a cloud is set to draw (`feature_active`'s half of the splat stage's gate)
        ///
        /// The gate is not cosmetic: the record step asks a pass's feature BEFORE it resolves the declaration, so
        /// answering false here is what keeps a session with no cloud from resolving the stage's targets at all -
        /// the same reason every other stage's gate is the pass's feature name.
        [[nodiscard]] bool gaussian_active() const noexcept {
            return !this->gaussian_instances.empty();
        }
        /**
         * @brief this frame's OPAQUE geometry again, as the character-forward pass needs it
         *
         * The SAME leaf list the scene pass drew (`frame_visible`), because the pass re-shades those surfaces
         * rather than A separate set: a leaf the scene pass culled has no lit pixel to overwrite, and a leaf
         * it drew but this list omitted would keep the deferred shading while its neighbours did not.
         *
         * WITH ONE EXCEPTION, AND IT IS A CONFIGURED ONE: the frame's STATIC SURROUND (`frame_character`, i.e.
         * `frame_visible` minus `primitive::environment`) is left to the scene pass's shading, because the
         * toon chain is a character's chain and the `[render] background_glb` ground and backdrop have no
         * material data for it - and no counterpart in the reference, whose ground and dome are ordinary lit
         * and emissive surfaces. See `frame_character`.
         */
        [[nodiscard]] pass::character_forward_frame make_character_forward_frame() noexcept;

        // =============================================================================================
        // THE CHAIN WIRING'S SEAM: the frames ONLY this renderer can build (they
        // carry its recording machinery), the per-image ordering rules its stages run, and the two callbacks
        // the application implements. Nothing here names a pass's TYPE as a member - the point is that
        // this renderer stops keeping one pointer per pass and is handed a chain instead - and since the frame
        // composition moved into the passes (`frame_pass::prepare_frame`) the builders below are down to the
        // three whose frames carry the parallel-recording policy.
        // =============================================================================================
        /// the shadow pass's frame: the per-cascade secondaries the structure phase recorded, the map's edge and
        /// the two callbacks. The secondaries are copied into a member so the span the frame carries stays valid
        /// for the whole recording (a local would dangle the moment the builder returned).
        [[nodiscard]] pass::shadow_frame make_shadow_frame() noexcept;
        /// every builder and ordering rule above, bound to this runtime: what `chain_wiring::prepare` is handed
        [[nodiscard]] frame_services make_frame_services() noexcept;
        /// this frame's half of the feature table (see `feature_facts`), which is what the wiring's answers are
        /// composed from
        [[nodiscard]] feature_facts make_feature_facts() const noexcept;
        /**
         * @brief the per-frame values only this renderer can compute, for the passes that build their frames
         *
         * EVERY FIELD IS FILLED WITH THE EXPRESSION THE BUILDER IT REPLACED USED, which is a correctness rule
         * rather than tidiness: `gi_specular` and `debug_view` are COMPOSED answers (the knob AND this frame's
         * structures, the chain wiring's feature table), and the feature facts carry knobs of the same names.
         *       top level structure, which the structure phase REBUILDS during the frame - a value computed at
         *       `pace_and_acquire` would be the previous frame's answer. This is the same timing trap
         *       `frame_constants::gi_instance_table` is filled late for.
         */
        [[nodiscard]] pass::frame_facts make_frame_facts() const noexcept;
        /// run the wiring's `prepare` for one stage, or do nothing when no wiring is set (see `chain_wiring`)
        /// @note this is also where every pass in @p stage builds its frame (see frame_pass::prepare_frame),
        ///       BEFORE the wiring's `prepare` - so a wiring that still wants to override a frame can
        void prepare_stage(pass::stage const& stage);
        /// run the wiring's `collect` for one stage and apply what it reports (see `frame_results`)
        void collect_stage(std::string_view stage);
        /// clear one image's "the G-buffer instance wrote the motion-vector target" flag, so the next sampler of
        /// that image publishes it (what a stage whose pass samples it after TAA already moved it must do)
        /// the per-cascade secondaries a shadow frame's span points at (see make_shadow_frame).
        /// CONTRACT pointers, not natives: `shadow_frame::cascades` is `std::span<rhi::command_buffer* const>`,
        /// and the `shared_ptr`s the caller passes live in `shadow_recording`.
        deren::utility::vessel::array<rhi::mergeable_command_buffer_ref, deren::engine::max_shadow_cascades>
            shadow_secondaries_scratch = {};
        /// the wiring for this frame's passes; empty until `set_chain_wiring` is called, and a frame with no wiring
        /// gives its passes no frames - which is what makes the seam's absence visible rather than silent
        /// named `frame_wiring` rather than `wiring`: `set_chain_wiring`/`set_pass_chain` take a
        /// `chain_wiring wiring`, and a member of that name would be hidden by the parameter - MSVC /W4 reports C4458, which
        /// /WX makes an error
        chain_wiring frame_wiring = {};
        /**
         * THE FACTS PUBLISHED TO THE PASSES FOR THE STAGE ABOUT TO RECORD (see make_frame_facts and
         * `frame_pass::prepare_frame`).
         *
         * NOT named `frame_facts`, although that is its type: this class already has a `frame_facts` member and
         * it is the frame CONSTANTS (see `frame_constants frame_facts` above) - one underscore apart from the
         * published facts would be a trap for whoever reads either name next.
         */
        pass::frame_facts stage_facts = {};

        /**
         * @ingroup runtime
         * @brief enable/disable temporal anti-aliasing
         * @param enabled when true (and the deferred path is the active render mode) the projection is
         *        jittered every frame, the G-buffer's motion vectors are resolved against a reprojected
         *        history, and the result is what the post chain processes. This is the deferred path's
         *        anti-aliasing: it resolves sub-pixel detail no edge filter can, AND the
         *        shimmer in motion that no edge filter can remove. The pass builds its pipeline
         *        (deren.engine.pass.taa); without it the flag has no effect.
         * @note the pass's two history weights are its, set through `taa_pass::set_blend()`: a pixel
         *       that did not move blends 0.9 of the history (10% of the current frame per frame; higher
         *       converges smoother but reacts slower to lighting changes), and one that moves a pixel or
         *       more per frame falls to the floor - lower trusts the current frame more under motion,
         *       which trades smoothing for less ghosting
         * @note there is no PER-OBJECT motion vector to clamp against yet, only the camera:
         *       fix for it. The G-buffer motion vectors are camera-only at this milestone, so a
         *       deformed (skinned/morphed) object can ghost slightly - see gbuffer.frag.
         */
        bool set_taa_enabled(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief set the shadow map's edge length in texels ([render] shadow_map_size)
         * @param size requested edge length; clamped to 256..8192 and rounded to a power of two
         * @note STARTUP-ONLY, like set_shadow_cascades: the layered image, its per-layer views, its
         *       heap slot, the depth pass's rendering instance and the shadow pipeline's viewport
         *       are all created from it, so it must be called before the scene import (the resources
         *       are created lazily by the first primitive that asks for the scene). A later call is ignored with a log line
         *       rather than silently taking effect on the next resize.
         */
        void set_shadow_map_size(std::uint32_t size) noexcept;

        /**
         * @ingroup runtime
         * @brief set how many shadow cascades to fit, render and sample
         * @param cascades 1 (one box over the whole visible range, the historic behavior) up to
         *        deren::engine::max_shadow_cascades; clamped
         * @note call it BEFORE the scene is imported (the resources exist by then and the cascade
         *       count only changes which layers are used). The split scheme is a practical
         *       logarithmic/uniform blend, so cascade 0 gets a fraction of the far cascade's texel
         *       size - the whole reason a single map cannot serve near and far at once.
         */
        void set_shadow_cascades(std::uint32_t cascades) noexcept;

        /** @brief set the cascade blend band (0 disables blending; 0.1 = the last 10% of a cascade) */
        void set_shadow_cascade_blend(float blend) noexcept;

        /** @brief whether TAA is enabled (see set_taa) */
        [[nodiscard]] bool taa() const noexcept {
            return this->taa_on;
        }

        /**
         * @ingroup runtime
         * @brief draw the scene's opaque geometry into the G-buffer and show a debug view of it
         *        instead of the shaded image
         * @param enabled when true the opaque pass records into the three G-buffer targets (1x) and
         *        a fullscreen pass visualizes one channel into the HDR target, which the post chain
         *        then processes as usual. Without a pipeline from make_gbuffer_pipeline() +
         *        make_gbuffer_debug_pipeline() the flag has no effect (gbuffer_pass_active() is false
         *        and no scene is drawn at all). The debug view wins over the lighting stage:
         *        inspecting the stored data is not a render mode.
         * @note alphaMode BLEND geometry is skipped in this mode: it is composited over a SHADED
         *       image, and the debug view is not one
         */
        void set_gbuffer_debug(bool enabled) noexcept;

        /**
         * @ingroup runtime
         * @brief log which optional features are actually available this session
         *
         * One line naming every optional pipeline that could NOT be created (deferred lighting,
         * G-buffer debug view, TAA, FXAA, shadow pass, skybox, clustered light culling). Those
         * features are toggled from the debug overlay and from the config, and a toggle whose
         * pipeline is missing does nothing at all - silently, which reads as "this switch is
         * broken". Call it once after the pipelines are created (main does) so the log answers
         * that question up front; `warn_missing_feature` additionally reports a toggle that
         * cannot take effect at the moment it is switched on.
         */
        void log_feature_status() const;

        /**
         * @ingroup runtime
         * @brief whether an optional feature is usable this session (its pipeline was created)
         * @param name one of "deferred", "gbuffer-debug", "taa", "fxaa", "shadow", "skybox",
         *        "clustered" - unknown names return false
         *
         * The debug overlay asks this to decide what to offer (see deren::engine::gui::widget::visible_when):
         * a control whose pipeline does not exist can never do anything, so it is hidden instead of
         * being shown inert. log_feature_status() prints the same information once at startup.
         */
        [[nodiscard]] bool feature_available(std::string_view name) const noexcept;

        /**
         * @ingroup runtime
         * @brief which render features actually RUN this frame
         *
         * One declared place for "what exists, what it needs, and is it on" - every field is derived
         * from the config/GUI state plus the pipelines that were created, so nothing can disagree.
         * It is the input to pass recording (the shadow pass and the cluster dispatch are skipped
         * when no shading stage would read their output) and to `feature_active()`, which the debug
         * overlay uses to decide what to offer and the log uses to report what ran.
         *
         * The gates that are NOT just "the switch is on" are the interesting ones, and each carries
         * its reason:
         *  - shadow: skipped in the flat (unlit) render mode - nothing samples the map there, so the
         *    pass is pure waste (measured: 0.22 ms, ~45% of a 0.5 ms frame).
         *  - clustered: skipped when no punctual light is active (nothing to sort) and in unlit mode.
         *  - taa/ssao: they consume the G-buffer, so they need the G-buffer pass to have run.
         *  - bloom: off with an intensity of 0 or while the G-buffer debug view is up.
         *  - transparent: needs alpha-blended leaves to have been culled, and an instance to composit
         *    them into (so not the debug view, which shows the G-buffer and not a frame).
         */
        struct render_features {
            bool unlit = false;         // the flat render mode (no lighting anywhere)
            bool gbuffer_debug = false; // the opaque pass stores the G-buffer for the debug view
            bool shadow = false;        // record the directional shadow pass
            bool rt_shadow = false;     // record the ray-traced shadow pass (the knob, ray queries, its pipeline)
            bool rt_reflection = false; // record the ray-traced reflection pass (the knob, ray queries, its pipeline)
            bool clustered = false;     // record the cluster compute pass
            bool taa = false;           // resolve TAA
            bool ssao = false;          // the lighting stage applies screen-space AO (shader-side gate)
            bool bloom = false;         // run the bloom chain
            bool fxaa = false;          // run the final FXAA pass
            bool upscale = false;       // resolve the render chain up to the output (post_upscale_active)
            bool transparent = false;   // the transparent pass has work to record
        };
        [[nodiscard]] render_features active_features() const noexcept;

        /**
         * @ingroup runtime
         * @brief the last completed CPU phase window, as the overlay label shows it
         * @return one line per phase (pace / begin / scene / post / submit) with fixed-width
         *         millisecond fields, updated once per 60-frame window - the CPU counterpart of
         *         gpu_timing_summary(), and the instrument for the range where the frame is no
         *         longer GPU-bound (see cpu_phase)
         */
        [[nodiscard]] deren::utility::vessel::string cpu_timing_summary() const;

        /**
         * @ingroup runtime
         * @brief whether a feature is available AND switched on right now (name-keyed)
         * @param name "gbuffer-debug", "taa", "fxaa", "shadow", "clustered",
         *        feature_available()
         *
         * This is what the overlay gates its controls on (`deren::engine::gui::widget::visible_when`): a
         * control is offered exactly when switching it could change the frame. feature_available()
         * answers the different question "could this ever run this session", which is what the
         * startup log reports.
         */
        [[nodiscard]] bool feature_active(std::string_view name) const noexcept;

        /**
         * @ingroup runtime
         * @brief one captured frame image: tightly packed 8-bit RGBA (top-left origin, row-major)
         */
        struct frame_image {
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            deren::utility::vessel::vector<std::uint8_t> rgba = {}; // width * height * 4, R G B A
        };
        struct radiance_image {
            std::uint32_t width = 0, height = 0;
            deren::utility::vessel::vector<float> rgba = {};
        };
        /// Override the orbit camera for offscreen views; nullopt restores the ordinary camera.
        void set_camera_override(std::optional<camera_ubo> view) noexcept {
            camera_override = std::move(view);
            camera_override_changed = true;
        }
        /// The projection aspect the scene is rendered with. nullopt restores the presentation
        /// extent's aspect; a value must be finite and positive (callers validate before getting
        /// here). Applies from the next frame, like every other frame-start quantity, and feeds the
        /// UBO, the culling frustum and the projection helpers (project_point/screen_ray) alike.
        void set_scene_aspect(std::optional<float> aspect) noexcept {
            scene_aspect_override = aspect;
        }
        /// One unread request at a time. No allocation until the frame graph records the copy.
        [[nodiscard]] bool request_radiance_capture() noexcept {
            if (radiance_requested || radiance_recorded || radiance_ready) {
                return false;
            }
            radiance_requested = true;
            return true;
        }
        /// Opaque scene radiance before later composition. Waits for submitted copy completion.
        [[nodiscard]] std::expected<radiance_image, deren::utility::vessel::string> acquire_radiance_image();

        /**
         * @ingroup runtime
         * @brief read back the frame captured by the last screenshot request
         * @return the captured image (8-bit RGBA, swizzled from the swapchain format), or an error
         *         string when nothing was captured / the swapchain format is unsupported
         * @note the pixels were already copied GPU-side while the frame was recorded - since S2 batch 2 by
         *       the contract's copy_image_to_buffer() into the BACKEND's read-back slot (see
         *       end_recording in runtime.frames.cppm) - so this only waits for the device to idle, reads
         *       the slot's mapping and swizzles: no transition of a presentable image, because the
         *       presentation engine holds it by then. Still a low-frequency
         *       debug feature: expect a visible hitch, do not call per frame. Requires a 4-channel
         *       8-bit swapchain format (BGRA/RGBA, sRGB or UNORM); the sRGB encoding is preserved,
         *       so the PNG matches what was on screen.
         */
        std::expected<frame_image, deren::utility::vessel::string> acquire_current_frame_image();

        /**
         * @ingroup runtime
         * @brief ask whether a frame was captured for the pending screenshot request
         * @return true when the read-back copy has been recorded and is ready to be read by
         *         acquire_current_frame_image() (which consumes it) - so the caller's pattern stays
         *         `if (consume_screenshot_request()) { acquire_current_frame_image(); ... }`
         * @note the request itself (F12 edge in poll_events, or request_screenshot()) is consumed
         *       during recording: end_recording() records the copy into that frame's command
         *       buffer while the swapchain image still belongs to it. A request whose frame could
         *       not be recorded (zero-sized swapchain) stays pending for a later frame.
         */
        [[nodiscard]] bool consume_screenshot_request() noexcept;

        /**
         * @ingroup runtime
         * @brief request a screenshot without the F12 key (scripted / automatic captures)
         * @note sets exactly the request that the F12 edge trigger sets, so the caller still
         *       consumes it through consume_screenshot_request() and holds the read-back + save;
         *       lets a headless-ish run (e.g. `--capture-frames`) capture a frame with no human
         *       at the keyboard
         */
        void request_screenshot() noexcept {
            this->screenshot_requested = true;
        }

        /**
         * @ingroup runtime
         * @brief set the active punctual lights (point/spot, pbr.frag's direct-light loop).
         *        Each light is evaluated through the same BRDF path as the directional sun
         *        (inverse-square falloff, optional smooth range cutoff, spot cone mask) and
         *        never casts a shadow in this version.
         * @param lights the lights to enable. Every `deren::engine::punctual_light` field is honored:
         *        `position`, linear `color` (radiance = color * intensity), `range` (0 =
         *        infinite falloff, otherwise a smooth cutoff at this distance), and for spot
         *        lights `spot = true` + `spot_direction` + `spot_outer_cos` (cos of the outer
         *        half-angle; the shader derives the soft inner cone as mix(outer, 1, 0.6)).
         *        Entries beyond `deren::engine::max_punctual_lights` (128) are dropped.
         * @note same timing rule as set_brdf_model: CPU-side only, copied into the paced
         *       slot's buffer every frame, so safe at any time (GUI included). The demo GUI edits
         *       four slots ONE AT A TIME - a `punctual light` combo picks the slot and the group
         *       below draws only that one (enable + position / color / intensity / range, plus
         *       direction / inner and outer cone when the slot is a spot) - so a spot light is
         *       settable from the panel as well as by a programmatic caller.
         */
        void set_point_lights(std::span<punctual_light const> lights) const noexcept;

        /**
         * @ingroup runtime
         * @brief set the live depth bias of the directional shadow pass (applied every frame via
         *        vkCmdSetDepthBias before the depth-only draw)
         * @param constant_factor fixed depth bias added to every fragment's depth
         * @param slope_factor slope-scaled bias (depth units per depth-unit of surface slope) -
         *        the main acne control for angled surfaces
         * @param clamp maximum depth bias magnitude (0 = no clamp)
         * @note cheap: only changes the value recorded into the command buffer, no pipeline or
         *       resource rebuild; useful to chase shadow acne / peter-panning per model
         */
        void set_shadow_depth_bias(float constant_factor, float slope_factor, float clamp) noexcept {
            this->shadow_depth_bias_constant = constant_factor;
            this->shadow_depth_bias_slope = slope_factor;
            this->shadow_depth_bias_clamp = clamp;
        }

        /**
         * @ingroup runtime
         * @brief mark the scene tree as changed (structure or per-node local transforms edited
         *        through get_scene(), e.g. programmatic animation): the culling BVH is rebuilt on
         *        the next frame. Internal scene mutations (import / make / clear)
         *        invalidate automatically.
         */
        void scene_changed() noexcept {
            this->bvh_dirty = true;
            this->subtilis_histories.clear();
        }

        /**
         * @ingroup runtime
         * @brief print the scene tree (names + local-transform marker + leaf primitive pipeline)
         *        to the log, one indented line per node, plus a shape summary
         * @note diagnostic helper: shows whether an import rebuilt the real hierarchy (gltf
         *       node names and nesting) or a flat list of root leaves (pipeline names)
         */
        void log_scene_tree() const noexcept;

        /**
         * @ingroup runtime
         * @brief bind the scene tree this runtime renders. The tree is supplied by the caller
         *        (never by the runtime): it must stay valid while the runtime is in use and be
         *        destroyed before the runtime goes away, because the leaves' GPU buffers are
         *        released through the runtime's vma allocator when the tree is destroyed.
         * @param scene the caller-supplied scene tree to render
         * @note bind before creating/importing primitives and before the first frame; the
         *       culling BVH is invalidated so the next frame rebuilds it
         */
        void set_scene(scene_tree::scene& scene) noexcept {
            this->bound_scene = &scene;
            this->subtilis_histories.clear();
            this->bvh_dirty = true; // a new tree's world AABBs must be (re)collected
        }

        /**
         * @ingroup runtime
         * @brief access the scene tree (roots + children + per-node local transforms) for
         *        programmatic whole-group / subtree transforms
         * @note the tree structure is fixed after import (no reallocation of scene or the
         *       children vectors while nodes are only edited in place), so pointers/references
         *       into the tree stay valid until the next make_primitive / import / clear call
         */
        [[nodiscard]] scene_tree::scene& get_scene() noexcept {
            if (this->bound_scene == nullptr) {
                deren::utility::panic("contract violation: runtime::get_scene() called before set_scene() bound a scene");
            }
            return *this->bound_scene;
        }
        [[nodiscard]] scene_tree::scene const& get_scene() const noexcept {
            if (this->bound_scene == nullptr) {
                deren::utility::panic("contract violation: runtime::get_scene() called before set_scene() bound a scene");
            }
            return *this->bound_scene;
        }

        /**
         * @ingroup runtime
         * @brief get a cached pipeline by its name
         * @param pipeline_name the name passed to make_pipeline()
         * @return pointer to the cached pipeline, or nullptr if no pipeline with that name exists
         */
        [[nodiscard]] pipelines::pipeline_handle const* get_pipeline(std::string_view pipeline_name) const noexcept;

        /**
         * @ingroup runtime
         * @brief upload the scene-wide IBL resources (prefiltered env / irradiance / BRDF LUT)
         *        into the frame's heap; call it before creating models that use IBL
         * @param info precomputed split-sum IBL bytes (see deren::engine::generate_* helpers)
         * @note the images are uploaded once and shared by every primitive (they used to be
         *       duplicated per primitive)
         * @note call before the first frame, or only while the runtime is idle (no frame in
         *       flight): the heap slots for the three cubes are rewritten, and a frame in flight may be
         *       reading them - a heap write has no update-after-bind notion to make that legal. Mid-loop
         *       IBL swaps need wait_idle() first.
         */
        bool set_ibl(ibl_input const& info);
        /**
         * @ingroup runtime
         * @brief upload one environment slot: 0 rewrites the scene-wide IBL, 1..3 write a per-object custom
         *        environment's prefiltered cube and irradiance pair
         *
         * A custom slot does not need the BRDF LUT (slot 0's is shared), so its @p info may leave `brdf_lut`
         * and `lut_size` empty. Slot 0 still requires all three inputs. The heap slots are rewritten, so the
         * same idle requirement as the slot-0 overload applies: call before the first frame or after
         * wait_idle().
         * @return false when the slot is out of range, the input is incomplete, or the upload failed; the
         *         previous contents of that slot stay valid on failure.
         */
        bool set_ibl(std::uint32_t environment_slot, ibl_input const& info);
        bool set_local_probe(std::span<std::uint8_t const> half, std::uint32_t size, std::uint32_t mips, glm::vec3 position,
                             glm::vec3 minimum, glm::vec3 maximum, float fade, float gain) const;
        void disable_local_probe() const noexcept {
            light_state->probe_max_enabled.w = 0;
        }

        /**
         * @brief upload the ARTICLE'S POST LUT (`ZmdLutPost.shader`'s `_LutTex`) into its heap slot
         *
         * A `width x height` R8G8B8A8_SRGB image, uploaded once, exactly as `set_ibl` uploads the BRDF LUT - and for
         * the same reason the two are separate entry points rather than fields of one info struct: the IBL arrives
         * from the async generators while this arrives from the application's bake (`bake_post_lut` in main.cpp),
         * which is a different producer with a different lifetime.
         *
         * THE CONTENT IS THE IDENTITY, and that is what makes the port's LUT weight default safe: the shader's
         * addressing is the article's log-domain encoding, so a cube holding `decode(address)` at every texel reads
         * back as the colour it was looked up with - a frame with the weight at 1 and no artist's cube is the frame
         * without any LUT at all, which is a measurement the capture gate can check.
         */
        void set_post_lut(std::span<std::uint8_t const> pixels, std::uint32_t width, std::uint32_t height);

        /**
         * @ingroup runtime
         * @brief upload the GOO REFERENCE'S PRE-INTEGRATED FGD LUT into its heap slot
         *
         * A `width x height` R8G8B8A8_**UNORM** image, uploaded once from the reference's PNG
         * (`deren-ab/gooblender/images/PreIntegratedFGD_GGXDisneyDiffuse.png`, 64x64, 5234 B). The step-5 spec's
         * §3.4 ruling is why it is a SHARED GLOBAL image rather than a `toon_slot` lane: the reference's FGD group
         * holds one `ShaderNodeTexImage`, three containers share that data-block, and the sample coordinate is
         * computed from shading parameters - so per-material lanes would be eleven rows of sidecar pointing at one
         * file, i.e. the full lane cost for zero information. See `deren::engine::render_layout::heap_slots::goo_fgd_lut`.
         *
         * UNORM AND NOT `_SRGB`, which is the one thing about this upload that is easy to get wrong and changes the
         * picture rather than the format field: the data-block's `colorspace` is `'Non-Color'` (every other
         * `_RD`/`_D` image in this project is `'sRGB'`), so Blender hands the node graph the texel's RAW bytes and
         * an sRGB upload would decode all three of `specularFGD` / `diffuseFGD` / `reflectivity` once (spec §3.1).
         */
        void set_goo_fgd_lut(std::span<std::uint8_t const> pixels, std::uint32_t width, std::uint32_t height);

        /**
         * @ingroup runtime
         * @brief upload the scene-wide skin matrices (scene block slot 9) into the frame slot
         *        paced by the last pace_and_acquire(): the caller fills the buffer layout
         *        [identity block (4 mat4s) | per-skin joint blocks] and calls this once per frame
         *        AFTER pace_and_acquire(); primitives reference their block start via
         *        material_push_constants::skin_base (0 = the identity block: unskinned draws)
         * @param matrices at most scene_skin_capacity mat4s; anything beyond the capacity is dropped
         * @note host-visible copy, no Vulkan objects involved; the per-slot buffers guarantee an
         *       in-flight frame never shares the buffer being rewritten
         */
        void set_skin_matrices(std::span<glm::mat4 const> matrices);

        /**
         * @ingroup runtime
         * @brief like set_skin_matrices() but into an explicit slot buffer (used for setup-time
         *        uploads that must be visible to every slot, e.g. the identity block before the
         *        render loop starts), optionally at a block offset so several animation
         *        controllers can hold disjoint regions of the same skin buffer
         */
        void set_skin_matrices(std::span<glm::mat4 const> matrices, std::uint32_t slot, std::uint32_t base = 0);

        /** @brief set_skin_matrices() into the paced slot at a block offset (animation regions) */
        void set_skin_matrices_at(std::span<glm::mat4 const> matrices, std::uint32_t base);

        /**
         * @ingroup runtime
         * @brief host-visible scratch memory of the ACTIVE frame slot's morph buffer (scene set
         *        binding 10, scene_morph_capacity floats each). The caller lays out per-primitive
         *        morph blocks (per vertex per target pos-delta/nrm-delta floats, then the
         *        per-target weights, then the per-target PREVIOUS weights) and points primitives at
         *        their block through material_push_constants::morph_base / morph_targets /
         *        morph_vertices (see those fields for the layout convention).
         * @note THE TWO WEIGHT REGIONS ARE A CONTRACT, and the second one is why a morphing mesh has a
         *       motion vector at all: the vertex stage reads the block's FIRST weight region as this
         *       frame's weights and the SECOND as the weights one frame ago, so a caller that rewrites
         *       weights per frame must copy the first region into the second BEFORE overwriting it -
         *       otherwise its mesh reports a morph deformation that is not happening. A caller that sets
         *       weights once (at setup) has nothing to do: animation::controller::update, which is the
         *       only per-frame writer this renderer has, bakes both regions equal and then keeps them in
         *       step. See docs/deformation_motion_vectors.md.
         * @return the mapped base of the slot paced by the last pace_and_acquire(), or nullptr when
         *         the morph buffer is unavailable
         */
        [[nodiscard]] void* morph_scratch() noexcept;

        /**
         * @ingroup runtime
         * @brief like morph_scratch() but for an explicit slot buffer (used for setup-time bakes
         *        that must be duplicated into every slot's buffer before the render loop starts)
         */
        [[nodiscard]] void* morph_scratch(std::uint32_t slot) noexcept;

        /**
         * @ingroup runtime
         * @brief create a primitive and attach it to the scene tree as a new leaf (root node).
         * @param pipeline_name the pipeline the primitive draws with (must already exist)
         * @param info geometry and material textures
         * @return pointer to the created primitive (stored in the scene tree), or nullptr if the
         *         pipeline does not exist
         * @note the leaf's local transform is @p info.model_matrix and its world is identity
         *       (the frame record phase runs update_world before drawing, so primitive::set_world writes
         *       the same matrix into push.model as before)
         * @note call before the first frame, or only while the runtime is idle (no frame in
         *       flight): registering a material appends texture entries to the heap's bindless array, and a
         *       write landing where an in-flight frame may be reading is a hazard the heap has no
         *       update-after-bind rule to make legal. Mid-loop creation needs wait_idle()
         *       first.
         */
        primitive* make_primitive(std::string_view pipeline_name, primitive_create_info const& info);

        /**
         * @ingroup runtime
         * @brief collect every leaf primitive of the given pipeline (DFS over the scene tree)
         * @param pipeline_name the pipeline name passed to make_primitive()
         * @return models whose leaf node name matches @p pipeline_name, in scene-tree order
         */
        [[nodiscard]] deren::utility::vessel::vector<primitive const*>
        get_primitives(std::string_view pipeline_name) const noexcept;

        /**
         * @ingroup runtime
         * @brief append an instanced_draw_primitive: draws @p source's geometry once per transform
         *        in ONE draw call per frame (per-instance matrices in scene block slot 6)
         * @param source any primitive of this runtime (its geometry is drawn transforms.size() times;
         *        it must stay in the runtime's primitive list while the instanced primitive is drawn)
         * @param transforms one world matrix per instance (fully places the source geometry)
         * @return pointer to the appended instanced primitive, or nullptr if nothing was appended
         */
        primitive* make_instanced_primitive(primitive const& source, std::span<glm::mat4 const> transforms);

        /**
         * @ingroup runtime
         * @brief batch-import a scene by traversing the stored node hierarchy (structural
         *        node stream) and its drawables (geometry stream) together.
         *        @p nfirst must model deren::engine::scene_node_iterator: DFS pre-order over every
         *        scene node INCLUDING transform-only nodes, exposing get_name() /
         *        get_local_transform() / get_depth() / get_drawable_count(). @p dfirst must
         *        model deren::engine::scene_drawable_iterator (++ plus geometry/material getters);
         *        the loader keeps both streams over the same pool in the same order, so each
         *        node's get_drawable_count() drawables are the next entries of the drawable
         *        stream. The runtime drives the traversal: it rebuilds the node tree into
         *        scene_tree::scene (one scene_node per loader node, named, with its local
         *        transform; a node's drawable becomes a primitive leaf attached to that node —
         *        extra primitives of one node become identity-local child leaves), uploads
         *        buffers and registers materials. No glTF (or any scene format) knowledge
         *        lives in the runtime.
         * @param nfirst,nlast iterator pair over the scene's node hierarchy
         * @param dfirst,dlast iterator pair over the scene's drawables
         * @param offset translation applied to every scene ROOT node's local transform
         *        (e.g. -scene_center + sink); children inherit it through update_world
         * @param environment true when this import IS the frame's static surround rather than a subject
         *        (the application's second import of `[render] background_glb`): every leaf created here
         *        is flagged `primitive::environment` and is then skipped by the toon character stage and
         *        left out of the shadow casters, while the scene pass draws it as usual. Default false,
         *        i.e. the subject's import is untouched. See `primitive_create_info::environment`.
         * @param character_index
         * @param destination_parent optional node in the bound scene that receives the imported scene roots
         *        as children instead of the scene root list. The import still creates leaves and registers
         *        materials; the caller owns the parent's lifetime.
         * @return counts of imported primitives and materials
         * @note call before the first frame, or only while the runtime is idle (no frame in
         *       flight): importing registers materials, which appends texture entries to the heap's
         *       bindless array, and a write landing where an in-flight frame may be reading is a
         *       hazard the heap has no update-after-bind rule to make legal. Mid-loop imports
         *       need wait_idle() first.
         */
        template <class NI, class DI>
            requires scene_node_iterator<NI> && scene_drawable_iterator<DI>
        scene_import_result import_scene(NI nfirst, NI nlast, DI dfirst, DI dlast, glm::vec3 const& offset,
                                         bool const environment = false, std::uint32_t const character_index = 0u,
                                         scene_tree::scene_node* const destination_parent = nullptr) {
            if (this->bound_scene == nullptr) {
                deren::utility::panic("contract violation: runtime::import_scene() called before set_scene() bound a scene");
            }
            scene_import_result result = {};
            result.import_instance = this->bound_scene->next_import_instance++;
            std::uint32_t const materials_before = this->material_count;
            deren::utility::vessel::map<subtilis::import_key, std::shared_ptr<subtilis::imported_asset const>>
                subtilis_import_cache;
            // converts a pure image_source (e.g. the glTF loader's image_view) into the
            // internal texture_input with the slot's upload format; invalid images -> white
            auto const to_texture = [](auto const& image, rhi::image_format const format) {
                return texture_input_from(image, format);
            };
            // per-node drawable -> primitive_create_info (reads the next drawable of the stream)
            auto const fill_info = [&](DI& drawable, primitive_create_info& info) {
                auto const vertex = drawable.get_vertex();
                auto const index = drawable.get_index();
                info.vertex_data = vertex.data;
                info.vertex_stride = vertex.stride;
                info.vertex_count = vertex.count;
                info.index_data = index.data;
                info.index_type =
                    index.width == 4 ? deren::promise::rhi::index_type::uint32 : deren::promise::rhi::index_type::uint16;
                info.index_count = index.count;
                info.albedo = to_texture(drawable.get_albedo(), rhi::image_format::rgba8_srgb);
                info.metallic_roughness = to_texture(drawable.get_metallic_roughness(), rhi::image_format::rgba8_unorm);
                info.normal = to_texture(drawable.get_normal(), rhi::image_format::rgba8_unorm);
                info.occlusion = to_texture(drawable.get_occlusion(), rhi::image_format::rgba8_unorm);
                info.emissive =
                    to_texture(drawable.get_emissive(), rhi::image_format::rgba8_srgb); // glTF emissive textures are sRGB
                auto const factors = drawable.get_factors();
                info.factors.base_color_factor = factors.base_color_factor;
                info.factors.emissive_factor = factors.emissive_factor;
                info.factors.metallic_factor = factors.metallic_factor;
                info.factors.roughness_factor = factors.roughness_factor;
                info.factors.normal_scale = factors.normal_scale;
                info.factors.occlusion_strength = factors.occlusion_strength;
                info.factors.alpha_cutoff = factors.alpha_cutoff;
                info.factors.alpha_mask = factors.alpha_mask;
                info.factors.alpha_blend = factors.alpha_blend;
                info.double_sided = drawable.get_double_sided();
                if constexpr (requires {
                                  drawable.get_subtilis().present;
                                  drawable.get_subtilis().bytes;
                                  drawable.get_subtilis().version;
                                  drawable.get_subtilis().profile;
                                  drawable.get_subtilis().profile_attributes;
                              }) {
                    if (this->subtilis_on) {
                        auto const payload = drawable.get_subtilis();
                        if (payload.present) {
                            subtilis::import_input input{payload.bytes,
                                                         payload.version,
                                                         payload.profile,
                                                         payload.profile_attributes,
                                                         !factors.alpha_mask && !factors.alpha_blend,
                                                         vertex.data,
                                                         vertex.stride,
                                                         vertex.count,
                                                         index.data,
                                                         index.width,
                                                         index.count};
                            if (auto imported = subtilis::import_payload(input)) {
                                auto key = imported->cache_key();
                                auto existing = subtilis_import_cache.find(key);
                                if (existing != subtilis_import_cache.end()) {
                                    info.subtilis_import = existing->second;
                                    ++result.subtilis_cache_hits;
                                } else {
                                    info.subtilis_import =
                                        std::make_shared<subtilis::imported_asset const>(std::move(*imported));
                                    subtilis_import_cache.emplace(key, info.subtilis_import);
                                }
                                if (!subtilis::admit_table(*info.subtilis_import, this->meshlet_total, meshlet_capacity)) {
                                    info.subtilis_import.reset();
                                    ++result.subtilis_fallback_lod0;
                                    ++result.subtilis_failures[static_cast<std::size_t>(
                                        subtilis::import_failure::capacity_table)];
                                } else {
                                    ++result.subtilis_imported;
                                }
                            } else {
                                ++result.subtilis_fallback_lod0;
                                ++result.subtilis_failures[static_cast<std::size_t>(imported.error())];
                            }
                        }
                    }
                }
                // THE TOON FAMILY, resolved by the loader from the material's NAME (the last place the name
                // exists). Copied here like every other per-material fact so the runtime never sees a string.
                info.toon_family = drawable.get_toon_family();
                // The traced-reflection whitelist, resolved from the same name and family while both are at
                // hand. `rt_reflection_cloth` grants the whole cloth family; the configured name substrings
                // grant anything else (leather, metal trim, a specific dress material, ...).
                info.rt_reflection = this->rt_reflection_material_matches(drawable.get_material_name(), info.toon_family);
                // ... AND THE OVERLAY CHANNEL, resolved by the loader from the same name and at the same
                // moment, so the runtime never sees a string here either. A non-zero value takes this leaf out
                // of every shading pass and into the overlay one (see `primitive::overlay_kind`).
                info.overlay_kind = drawable.get_overlay_kind();
                // ---- THE TOON MAPS, from the installed lookup (see set_toon_lookup) ----
                // The runtime asks by NAME because the sidecar is keyed by name; it never sees the sidecar.
                // A null lookup leaves `info.toon` empty, which is what a model with no sidecar gets: an empty
                // block rather than a block of white, so a shader finds nothing switched on.
                if (this->toon_lookup_source.texture != nullptr || this->toon_lookup_source.colour != nullptr ||
                    this->toon_lookup_source.scalar != nullptr) {
                    std::string_view const material_name = drawable.get_material_name();
                    for (std::uint32_t lane = 0; lane < static_cast<std::uint32_t>(toon_slot::count); ++lane) {
                        if (this->toon_lookup_source.texture != nullptr) {
                            info.toon.slots[lane] = this->toon_lookup_source.texture(
                                this->toon_lookup_source.parent, material_name, static_cast<toon_slot>(lane));
                        }
                    }
                    // THE COLOURS, from the same name and the same sidecar: a material with no such row keeps the
                    // neutral white `toon_inputs` gave it, which is what "the game states no colour here" has to
                    // look like for a multiply-tint.
                    for (std::uint32_t lane = 0; this->toon_lookup_source.colour != nullptr &&
                                                 lane < static_cast<std::uint32_t>(toon_colour_lane::count);
                         ++lane) {
                        info.toon.colours[lane] = this->toon_lookup_source.colour(
                            this->toon_lookup_source.parent, material_name, static_cast<toon_colour_lane>(lane));
                    }
                    // THE ARTICLE'S TRANSPARENT VARIANT, from the sidecar's blend pair - see
                    // `toon_inputs::alpha_blend` and `toon_lookup::scalar`. `5` / `10` are Unity's `SrcAlpha` /
                    // `OneMinusSrcAlpha`, which is the pair every material in this repository states when it
                    // states one; anything else is left as the opaque overwrite rather than approximated,
                    // because a blend state this port cannot evaluate is not a blend state it should guess.
                    if (this->toon_lookup_source.scalar != nullptr) {
                        float const src =
                            this->toon_lookup_source.scalar(this->toon_lookup_source.parent, material_name, "_SrcBlend", 1.0f);
                        float const dst =
                            this->toon_lookup_source.scalar(this->toon_lookup_source.parent, material_name, "_DstBlend", 0.0f);
                        info.toon.alpha_blend = src == 5.0f && dst == 10.0f;
                    }
                }
            };
            // attach one leaf primitive to @p node (geometry from the next drawable of the stream);
            // returns the created primitive or nullptr if the pipeline is missing
            auto const attach_leaf = [&](scene_tree::scene_node& node, DI& drawable) -> primitive* {
                if (!(drawable != dlast)) {
                    deren::utility::panic(std::source_location::current(),
                                          "internal invariant: drawable stream ended before the node tree did");
                }
                primitive_create_info info = {};
                fill_info(drawable, info);
                // WHETHER THIS IMPORT IS THE FRAME'S SURROUND: one flag for the whole import, stamped on every
                // leaf it creates (see the argument's note). It is a property of the CALL and not of the
                // drawable, which is why the loader has nothing to say about it.
                info.environment = environment;
                // WHICH GAME-TOON CHARACTER HOLDS THIS LEAF: stamped on every primitive this call creates so the
                // shader can index that character's head frame. Zero is the single-character path.
                info.character_index = character_index;
                ++drawable;
                ++result.primitive_count;
                std::unique_ptr<primitive> created = this->create_primitive("pbr", info);
                if (created == nullptr) {
                    return nullptr;
                }
                if (node.primitive_leaf == nullptr) {
                    node.primitive_leaf = std::move(created);
                } else {
                    // a glTF node can carry several primitives; scene_node has one leaf slot, so
                    // extra primitives become identity-local child leaves (world unchanged)
                    scene_tree::scene_node extra;
                    extra.node_name = node.node_name + "/prim";
                    extra.import_instance = node.import_instance;
                    extra.primitive_leaf = std::move(created);
                    (void)node.add_child(std::move(extra));
                }
                return static_cast<primitive*>(node.primitive_leaf ? node.primitive_leaf.get()
                                                                   : node.children.back().primitive_leaf.get());
            };

            // DFS over the loader's node stream, rebuilding parent/child edges with an explicit
            // stack of ancestors: ancestors[d] holds the scene_node at depth d on the path to
            // the current node. The loader emits nodes in DFS pre-order, so when a node arrives
            // at depth d its parent is the ancestor at depth d-1 (pop everything deeper first).
            deren::utility::vessel::vector<scene_tree::scene_node*> ancestors = {}; // ancestors[d] = node at depth d
            for (; nfirst != nlast; ++nfirst) {
                std::size_t const depth = nfirst.get_depth();
                // pop ancestors deeper than the arriving node's parent level (their subtrees are done)
                while (ancestors.size() > depth) {
                    ancestors.pop_back();
                }
                scene_tree::scene_node node;
                node.node_name = deren::utility::vessel::string(nfirst.get_name());
                node.source_index =
                    nfirst.get_source_index(); // asset node index (e.g. glTF): animation targets map onto the tree through it
                node.import_instance = result.import_instance;
                glm::mat4 local = nfirst.get_local_transform();
                if (depth == 0) {
                    local = glm::translate(glm::mat4(1.0f), offset) * local; // scene root gets the offset
                }
                (void)node.set_local_matrix(local);
                // attach under the parent (depth-1), the requested destination parent, or as a new scene root
                if (depth == 0) {
                    if (destination_parent != nullptr) {
                        (void)destination_parent->add_child(std::move(node));
                        ancestors.assign(1, &destination_parent->children.back());
                    } else {
                        (void)this->bound_scene->add_root(std::move(node));
                        ancestors.assign(1, &this->bound_scene->roots.back());
                    }
                } else {
                    if (ancestors.size() != depth) {
                        deren::utility::panic(std::source_location::current(),
                                              "internal invariant: node tree stream: broken ancestor stack");
                    }
                    scene_tree::scene_node* const parent = ancestors[depth - 1];
                    (void)parent->add_child(std::move(node));
                    ancestors.resize(depth + 1);
                    ancestors[depth] = &parent->children.back();
                }
                scene_tree::scene_node* const current = ancestors[depth];
                // consume this node's drawables (the stream is aligned node-for-node)
                std::size_t const drawable_count = nfirst.get_drawable_count();
                for (std::size_t i = 0; i < drawable_count; ++i) {
                    if (attach_leaf(*current, dfirst) == nullptr) {
                        deren::utility::panic(std::source_location::current(),
                                              "environment: failed to import drawable (pipeline 'pbr' missing)");
                    }
                }
            }
            this->bvh_dirty = true; // new leaves attached -> culling BVH must be rebuilt
            result.material_count = this->material_count - materials_before;
            if (this->subtilis_on && (result.subtilis_imported || result.subtilis_fallback_lod0)) {
                auto failures = [&](subtilis::import_failure reason) {
                    return result.subtilis_failures[static_cast<std::size_t>(reason)];
                };
                deren::utility::log(
                    "subtilis import: {} adopted ({} shared), {} LOD0 fallback [wire {}, profile {}, material {}, source {}, "
                    "DAG {}, LOD0-only {}, item {}, table {}]",
                    result.subtilis_imported, result.subtilis_cache_hits, result.subtilis_fallback_lod0,
                    failures(subtilis::import_failure::invalid_payload), failures(subtilis::import_failure::profile_mismatch),
                    failures(subtilis::import_failure::material_not_opaque),
                    failures(subtilis::import_failure::source_mismatch), failures(subtilis::import_failure::invalid_dag),
                    failures(subtilis::import_failure::lod0_only), failures(subtilis::import_failure::capacity_item),
                    failures(subtilis::import_failure::capacity_table));
            }
            // WHAT THE SCENE CUT INTO (docs/mesh_shaders.md step 3): the meshlets a task stage would cull, and how
            // many primitives contributed them. Logged once per import, where the whole scene's numbers exist.
            if (this->meshlet_total != 0u) {
                deren::utility::log("meshlets: {} over {} primitives ({} triangles each at most, object-space spheres)",
                                    this->meshlet_total, this->meshlet_primitives, deren::engine::meshlet_max_triangles);
            }
            return result;
        }
    };

    /**
     * @brief THE ONE SPELLING OF A CONVERTED CREATION SITE'S DESCRIPTOR: the size, the memory intent, the
     *        capabilities, and the bytes that ARE the upload.
     *
     * `initial_bytes` non-empty means "upload these at creation" and empty means "allocate only" - the
     * contract's rule - and it is why the sites that keep a host mapping pass an EMPTY span: the
     * content is what the CALLER then writes through `mapped()`, which is not something the descriptor can
     * know. @p size smaller than @p initial_bytes is refused (a panic) rather than truncated into a buffer
     * nobody asked for.
     * @param size the buffer's byte size
     * @param usage the buffer's usage class
     * @param flags the buffer's usage flags (memory intent, device address, ...)
     * @param initial_bytes the bytes uploaded at creation, or empty for allocate-only
     */
    [[nodiscard]] rhi::buffer_desc make_buffer_desc(std::uint64_t size, rhi::buffer_usage usage, rhi::buffer_flags flags,
                                                    std::span<std::byte const> initial_bytes) noexcept;

    /**
     * @brief create ONE contract buffer, panic on refusal, and hand back its mapping.
     * @param device the core whose CONTRACT FACE creates it (see the note on the definition: the factory is
     *        called through `rhi::api_core&`, never through the concrete class, or the call would emit a
     *        backend symbol into this half)
     * @param usage the buffer's usage class
     * @param flags the buffer's usage flags (memory intent, device address, ...)
     * @param initial_bytes the bytes uploaded at creation, or empty for allocate-only
     * @param what what the resource is called in the failure log
     * @param output receives the CONCRETE OBJECT the factory returns (the manager releases it on
     *        every path out, which is the whole reason it is the output type rather than a bare handle)
     * @param mapped receives `mapped().data()`, or nothing when the pointer is null (the cluster index rows,
     *        which only the GPU ever fills)
     * @note panics when the factory refuses - the same failure mode `init_utils::create_host_buffer` had
     */
    void create_buffer(rhi::api_core& device, rhi::buffer_usage usage, rhi::buffer_flags flags,
                       std::span<std::byte const> initial_bytes, std::string_view what, rhi::unique_object<rhi::buffer>& output,
                       void** mapped);

    /**
     * @brief the per-frame-slot form: create ONE buffer per frame slot of a shape the whole family shares,
     *        appending them to @p outputs and collecting their mappings in slot order.
     * @param device the core whose CONTRACT FACE creates every buffer in the family
     * @param outputs the family; APPENDED to (one handle per slot), so its size is the slot count on return
     * @param usage the buffer's usage class
     * @param flags the buffer's usage flags (memory intent, device address, ...)
     * @param initial_bytes the bytes uploaded at creation, or empty for allocate-only
     * @param what what the resource is called in the failure log
     * @param mapped the mappings to appends to; pass nullptr for a family the host never writes through
     */
    void create_buffers(rhi::api_core& device, deren::utility::vessel::vector<rhi::unique_object<rhi::buffer>>& outputs,
                        rhi::buffer_usage usage, rhi::buffer_flags flags, std::span<std::byte const> initial_bytes,
                        std::string_view what, deren::utility::vessel::vector<void*>* mapped = nullptr);

    /**
     * @brief THE DEVICE ADDRESS OF A CONTRACT BUFFER, through the `device_address` ability.
     * @return 0 when the backend did not announce the ability, or when the buffer was created without
     *         `buffer_flag::device_address` - the ability's two answers, and every call site here asks
     *         for a buffer it created WITH that flag.
     */
    [[nodiscard]] std::uintptr_t buffer_address(rhi::api_core& device, rhi::buffer const& buffer) noexcept;
} // namespace deren::engine
