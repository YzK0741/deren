// ============================================================================
// module: deren.vulkan.core:constructor  - the IMPLEMENTATION PARTITION that builds a core
//
// What is here is the initialisation run that was already one cohesive block in core.cpp: the two
// constructors, the window/instance/surface/device/swapchain/image-view steps, the depth and render
// target creation, the command pool, the sync objects and the timestamp query pool. What is NOT here
// is anything that runs per frame (begin_gpu_timing and its neighbours stayed in core.cpp), the heap
// layout, the pipelines or the queries - those are not construction.
//
// THE TWO IMPORTS ON THIS LINE AND THE glm INCLUDE ARE NOT DECORATION. A partition does NOT see the
// primary interface, and imports are NOT transitive: the declarations come from `import :declarations;`, and
// `utility` (whose log() this code calls) is imported by :declarations NON-exported, so it has to be imported
// again here. The glm include is the one core.cpp explains at length: without it this translation unit
// sees TWO operator new(size_t, align_val_t) declarations under -fno-exceptions with the vendored std
// module and resolves NEITHER.
// ============================================================================
module;

#define GLFW_INCLUDE_VULKAN
// THE WIN32 PLATFORM, for the CALLER-WINDOW path (see init_surface): the contract's opaque window is the
// HWND on this platform since the SHARED flip, and the surface comes from vkCreateWin32SurfaceKHR rather
// than from this image's GLFW copy (whose state a caller-made window cannot belong to). Defined BEFORE the
// Vulkan header reaches this translation unit - glfw3.h includes vulkan.h itself under GLFW_INCLUDE_VULKAN.
#define VK_USE_PLATFORM_WIN32_KHR
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32 // HWND, and the windows.h that names it
#include <GLFW/glfw3native.h>
#include <vulkan/vulkan.h>

// LOAD-BEARING, and it is the same trap app_pipelines.cpp documents at length: with -fno-exceptions and the vendored
// std module, a TU that instantiates deren::utility::vessel::vector sees TWO 'operator new(size_t, align_val_t)' declarations -
// module std's and the textual libc++ copy baked into utility:data_block.pcm - and resolves neither, which is
// "call to operator new is ambiguous" at allocate.h. This file instantiates plenty of deren::utility::vessel::vector (the
// device extension-name list, the descriptor pool sizes), and it began seeing both the moment deren.vulkan.core gained an
// import edge it did not have before: descriptor_heap, whose module carries a textual Vulkan header in its
// global module fragment. Textually including glm here makes clang MERGE the two copies, exactly as it does for
// app_pipelines.cpp and source/engine/animation/controller.cpp. Do not remove this include to "clean up".
#include <glm/glm.hpp>

module deren.vulkan.core:constructor;
import deren.vstd;

import :declarations;
// THE CONTRACT'S CREATION STRUCTURE IS IMPORTED HERE, NOT VIA :declarations: a partition does not see
// the primary interface and imports are NOT transitive (see the banner above), so the delegating
// constructor below - whose parameter is deren::promise::rhi::create_info - needs this edge.
import deren.promise.rhi;
import deren.utility;
import deren.vulkan.core.pipeline;
import :init_utils;
import deren.vulkan.constant_init;

// ============================================================================
// THE ABI GUARD, AND WHY THERE IS NO LONGER A TRANSLATION HERE.
//
// `deren::promise::rhi::create_info` is the contract's ONE creation structure and the backend's
// constructor takes it directly (the renderer's creation parameters
// cross as a POD structure). It used to be two structures plus a `to_backend_create_info()` mapping
// between them - the portable shape and this backend's `core_create_info` - and that pair is
// gone: one structure means one place to add the next field, and the initialisation run below reads
// the boundary's fields directly.
//
// WHAT REMAINS IS THE GUARD, NOT A MAPPING. `struct_size` is the structure's ABI guard
// (rhi.core_desc.cppm's "EVOLUTION" note: fields are only ever APPENDED, never reordered), so a
// value that differs from this build's size means the caller compiled a different shape. The
// conservative answer the guard exists for is taken and logged instead of assumed: the caller's
// structure is treated as TOO SHORT, and a field is copied only when its whole extent lies inside
// the bytes the caller declares. A shorter structure is an older caller; a longer one is a newer
// caller whose appended tail this backend has never heard of - either way only the common prefix is
// read and everything else keeps THIS build's default.
// ============================================================================
namespace {

    // THE APPEND-ONLY GUARD ITSELF LIVES IN core.declarations.cppm (`covered_by`) because the buffer
    // descriptor is read through the same rule in core.api_core.cpp: one implementation of the
    // arithmetic, two callers.

    /// the ABI guard applied to the contract's structure: a default-initialised copy that takes a
    /// field only when the caller's declared size covers it
    deren::promise::rhi::create_info sanitize_create_info(deren::promise::rhi::create_info const& desc) {
        using rhi_create_info = deren::promise::rhi::create_info;

        std::uint32_t const declared = desc.struct_size;
        if (constexpr std::uint32_t known = sizeof(rhi_create_info); declared != known) {
            deren::utility::log(
                "core: the RHI create_info is {} B here and {} B in the caller -> the caller's structure is treated as TOO "
                "SHORT: a field whose whole extent is not inside those {} B keeps this build's default",
                known, declared, declared);
        }

        deren::promise::rhi::create_info options = {};

        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, window_title),
                                      sizeof(rhi_create_info::window_title)) &&
            desc.window_title != nullptr) {
            // A NULL POINTER KEEPS THE DEFAULT rather than being stored: the title is `char const*`
            // (a deren::utility::vessel::string cannot cross the boundary) and a null one is not an empty title but the
            // absence of an answer. The pointer itself is read only until the constructor returns -
            // `init_window` hands it to GLFW, which copies it into the window - so nothing here keeps
            // it: `create_options` stores the pointer and the note on that member says why it is never
            // read again.
            options.window_title = desc.window_title;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, window_width),
                                      sizeof(rhi_create_info::window_width))) {
            options.window_width = desc.window_width;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, window_height),
                                      sizeof(rhi_create_info::window_height))) {
            options.window_height = desc.window_height;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, render_scale),
                                      sizeof(rhi_create_info::render_scale))) {
            options.render_scale = desc.render_scale;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, vsync), sizeof(rhi_create_info::vsync))) {
            options.vsync = desc.vsync;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, validation_layers),
                                      sizeof(rhi_create_info::validation_layers))) {
            options.validation_layers = desc.validation_layers;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, window_visible),
                                      sizeof(rhi_create_info::window_visible))) {
            options.window_visible = desc.window_visible;
        }
        if (deren::vulkan::covered_by(declared, offsetof(rhi_create_info, native_window),
                                      sizeof(rhi_create_info::native_window))) {
            // A CALLER-PROVIDED WINDOW IS BOUND, NEVER CREATED AND NEVER DESTROYED. `void*` is the
            // contract's spelling because the contract does not know what a window system is; for THIS
            // backend it is a GLFWwindow* the caller has already made Vulkan-capable. It is copied
            // through as the contract's `void*` - the constructor below reinterprets it - and the
            // size, title and window_visible fields are IGNORED in that mode, as the field documents.
            //
            // THE CALLER ALSO CONTROLS GLFW'S LIFETIME IN THAT MODE: it initialised GLFW before this core was
            // constructed (the window could not exist otherwise) and it is the caller that terminates it -
            // after this core and its surface are destroyed. This backend therefore does not initialise
            // GLFW on this path and never terminates it on any path.
            options.native_window = desc.native_window;
        }

        return options;
    }

} // namespace

namespace deren::vulkan {
    // core
    core::core()
        : core(deren::promise::rhi::create_info{}) {
    }

    // THE ONE CONSTRUCTION. The contract's structure goes through the ABI guard ONCE, in the member
    // initialiser, and what the run below reads is this core's copy of it: there is no second
    // spelling to translate into, and the initialisation run exists exactly once. The guard is a
    // member initialiser rather than a delegating constructor because the two spellings collapsed
    // into one signature - `core(create_info const&)` is the only constructor left to delegate to.
    core::core(deren::promise::rhi::create_info const& desc)
        : create_options{sanitize_create_info(desc)} {
        bind_views(this->resource, this->command, this->frame);
        // THE RENDER SCALE BEFORE ANYTHING IS CREATED: `init_swap_chain` below sets `frame.swap_chain_extent`,
        // which `render_extent()` multiplies, and `create_depth_resources` is created with the result (the
        // ENGINE's render targets are created with it too, but by the engine, through the contract).
        // Clamped rather than rejected: 1.0 is the historic behaviour and the
        // value a caller writes by omission, a value above 1.0 would ask the render chain for MORE pixels
        // than are presented (a supersample this renderer's resolve does not implement), and a zero or
        // negative scale is an invalid extent rather than a small frame.
        // THE CLAMP IS NOT SPELLED HERE (③-D/E step 2's merged slice): `render_layout::clamp_render_scale`
        // is the ONE place the rule is spelled, because the ENGINE clamps the same value for its render-chain
        // targets and two spellings of "clamped" would size two halves of one frame differently. The log
        // line below stays here: reporting the clamp is the backend's, and the engine has nothing to say
        // at the same point.
        this->render_scale = deren::engine::render_layout::clamp_render_scale(this->create_options.render_scale);
        if (this->render_scale != this->create_options.render_scale) {
            deren::utility::log("core: render_scale {} clamped to {} (the supported range is 0.1 .. 1.0)",
                                this->create_options.render_scale, this->render_scale);
        }
        // Windows are created by the caller. A null handle selects ordinary offscreen images.
        this->device.window = nullptr;
        init_instance();
        if (this->create_options.native_window != nullptr) {
            init_surface();
        }
        init_device_and_queue();
        init_swap_chain();
        init_image_views();
        create_depth_resources();
        frame.color_format = frame.swap_chain_image_format;
        // (NO create_render_targets() HERE ANY MORE - ③-D/E A1.7: the render chain's targets are created by
        // the engine through the contract, in runtime::create_render_chain_targets() right after this core
        // exists. The backend is left with the swapchain and the forward path's depth, which is what it creates.)
        // (no create_command_pool() here: every command buffer creates its pool now - see
        // core::make_command_buffer / deren::vulkan::vk_command_buffer)
        create_samplers(); // the shared samplers a declaration picks by hint
        create_sync_objects();
        create_timestamp_query_pool(); // GPU pass timings (a no-op on devices that cannot timestamp)

        this->device.vma.init(this->device.instance, this->device.logical_device, this->device.physical_device,
                              this->device.graphics_queue_handle, this->device.graphics_queue_family_index);
        this->register_cleanup([this] { this->device.vma.destroy(); });

        // ---- THE DESCRIPTOR HEAP (VK_EXT_descriptor_heap), created HERE because this is the first point at which
        //      the allocator exists: the heap is two buffers, the extension asks for ONE heap for the
        //      application's lifetime (binding a new one costs a pipeline flush), and every pass reads the
        //      descriptors in it. A failure - no entry points, an allocation, an address that misses the required
        //      alignment - logs and leaves the renderer without a binding model, which is what the false return
        //      means: the heap is the only one it has, so it cannot render without it.
        if (this->resource.descriptor_heap_limits.max_resource_size != 0) {
            if (this->resource.descriptor_heaps.init(this->device.vma, this->device.logical_device,
                                                     this->resource.descriptor_heap_limits)) {
                // ---- THE SLOT GRID, RESERVED FIRST BECAUSE ITS BASE IS FIXED (see core.cppm's heap_slots), and
                //      that is the whole reason it comes before the blocks below: a heap-native shader bakes
                //      `array[heap_slots_x + i]`, so slot 0 has to land at 1 MiB on every device. The cursor
                //      starts at the implementation's reserved window (94 KiB here), so the distance up to 1 MiB
                //      is reserved first - alignment-1 bookkeeping inside this allocator, not an API constraint -
                //      and the grid is then reserved with the stride as its alignment, which is what a descriptor
                //      write needs.
                constexpr VkDeviceSize grid_base_bytes = static_cast<VkDeviceSize>(heap_slot_base) * heap_slot_stride;
                constexpr VkDeviceSize grid_bytes = static_cast<VkDeviceSize>(heap_slot_count) * heap_slot_stride;
                // The RESOURCE grid needs the 64 B stride; the SAMPLER grid is a separate heap with its fixed
                // base (64 KiB - the API caps that heap at 128 KiB, so it cannot use the resource grid's 1 MiB)
                // and the device's sampler stride. Both are CHECKED rather than assumed, because a device
                // that missed either would make the shaders' baked base indices address the wrong descriptors -
                // and that is silent in validation, which is why the heap path is refused instead.
                bool const descriptors_fit =
                    this->resource.descriptor_heaps.limits().buffer_descriptor_size <= heap_slot_stride &&
                    this->resource.descriptor_heaps.limits().image_descriptor_size <= heap_slot_stride &&
                    this->resource.descriptor_heaps.limits().sampler_descriptor_size <= heap_sampler_stride &&
                    this->resource.descriptor_heaps.limits().sampler_reserved_with_embedded <=
                        static_cast<VkDeviceSize>(heap_sampler_base) * heap_sampler_stride;
                if (descriptors_fit) {
                    // ALIGN_UP IS THE WHOLE MECHANISM: the cursor starts at the implementation's reserved window
                    // (94 KiB on this device, logged here), and reserving the grid with 1 MiB as its ALIGNMENT
                    // puts slot 0 at 1 MiB in one step. The first version reserved the distance up to 1 MiB and
                    // then the grid; it landed at the window instead, which is the measured reason this is one
                    // call rather than two - a filler reservation is a second thing that can silently not happen.
                    this->resource.heap_grid_offset =
                        this->resource.descriptor_heaps.reserve_bytes(grid_bytes, grid_base_bytes);
                    deren::utility::log(
                        "descriptor heap: the reserved window ends at {} B, so the grid's 1 MiB base is {} B away",
                        this->resource.descriptor_heaps.usable_offset(), grid_base_bytes);
                }
                if (descriptors_fit && this->resource.heap_grid_offset == grid_base_bytes) {
                    deren::utility::log("descriptor heap: slot grid at {} ({} slots x {} B; textures {} materials {} tlas {} "
                                        "camera {} light {} clusters {}/{} gbuffer {} env {} lut {})",
                                        this->resource.heap_grid_offset, heap_slot_count, heap_slot_stride,
                                        heap_slots::textures - heap_slot_base, heap_slots::materials - heap_slot_base,
                                        heap_slots::tlas - heap_slot_base, heap_slots::scene_camera - heap_slot_base,
                                        heap_slots::scene_light - heap_slot_base, heap_slots::cluster_counts - heap_slot_base,
                                        heap_slots::cluster_indices - heap_slot_base,
                                        heap_slots::gbuffer_albedo - heap_slot_base, heap_slots::env_cube - heap_slot_base,
                                        heap_slots::brdf_lut - heap_slot_base);
                } else {
                    deren::utility::log("descriptor heap: NO slot grid (base {} B, expected {} B, descriptors {} {} {} B "
                                        "against the {} B stride), so the heap stays unused",
                                        this->resource.heap_grid_offset, grid_base_bytes,
                                        this->resource.descriptor_heaps.limits().buffer_descriptor_size,
                                        this->resource.descriptor_heaps.limits().image_descriptor_size,
                                        this->resource.descriptor_heaps.limits().sampler_descriptor_size,
                                        static_cast<std::uint64_t>(heap_slot_stride));
                    this->resource.heap_grid_offset = VK_WHOLE_SIZE;
                }
                // THE LAYOUT, reserved once and published (see core.cppm): the runtime WRITES the contents, the
                // pipeline builders build the mappings, and both read these two numbers rather than computing their
                // The one way this design has of being wrong without anything saying so.
                // Reserve the private texture-group range before any dynamic descriptors.
                if (resource.heap_grid_offset != VK_WHOLE_SIZE) {
                    constexpr VkDeviceSize base = static_cast<VkDeviceSize>(texture_group_state::table_slot) * 64u;
                    if (auto const offset = resource.descriptor_heaps.reserve_bytes(2049u * 64u, base); offset == base) {
                        resource.texture_groups.reserved_offset = offset;
                    }
                }
                this->resource.heap_texture_array_offset =
                    this->resource.descriptor_heaps.reserve(scene_texture_capacity, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
                this->resource.heap_material_table_offset =
                    this->resource.descriptor_heaps.reserve(1u, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
                deren::utility::log("descriptor heap: layout reserved (texture array at {}, material table at {})",
                                    this->resource.heap_texture_array_offset, this->resource.heap_material_table_offset);

                // THE SAMPLERS COME LAST BECAUSE THE HEAP DID NOT EXIST WHEN THEY WERE MADE: create_samplers()
                // ran earlier in this constructor and kept the create infos (core.cppm's resource.shared_sampler_infos),
                // and a heap sampler descriptor IS such a create info - the driver creates the sampler inside the
                // heap, exactly as it creates a view inside a heap image descriptor. Six of them, on the SAMPLER
                // heap's grid, in the order source/shaders/heap_slots.glsl names them.
                if (descriptors_fit) {
                    constexpr VkDeviceSize sampler_grid = static_cast<VkDeviceSize>(heap_sampler_base) * heap_sampler_stride;
                    std::uint32_t written = 0;
                    for (std::uint32_t index = 0; index < this->resource.shared_sampler_infos.size(); ++index) {
                        VkSamplerCreateInfo const& info = this->resource.shared_sampler_infos[index];
                        if (info.sType != VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO) {
                            continue; // a sampler that never got created is not written, and validation would say so
                        }
                        if (this->resource.descriptor_heaps.write_samplers(sampler_grid + index * heap_sampler_stride,
                                                                           std::span<VkSamplerCreateInfo const>(&info, 1))) {
                            ++written;
                        }
                    }
                    deren::utility::log("descriptor heap: {} shared samplers written to the sampler grid at {}", written,
                                        sampler_grid);
                }
            } else {
                deren::utility::log("descriptor heap: not created; the heap is the only binding model this renderer has, so it "
                                    "cannot render without it");
            }
        }

        // ---- S2 BATCH 2: THE CONTRACT'S VIEWS, THE FRAME'S COMMAND BUFFERS, THE READ-BACK RELEASE --
        //
        // THE FRAME'S PRIMARY COMMAND BUFFERS ARE ALLOCATED HERE NOW (they moved out of the runtime:
        // see core.declarations.cppm). The SHAPE is unchanged - one primary per frame slot, allocated
        // once and reused every frame - and the runtime still begins, ends and submits them; what
        // changed is who creates the RAII objects, which is what lets `begin_commands()` hand out the
        // frame's list.
        this->frame.commands_view.parent = this;
        this->command.scoped_sync.parent = this;
        this->frame.frame_resources.parent = this;
        this->frame.frame_image_view.parent = this;
        this->frame.readback_slot_view.parent = this;
        // THE FRAME FACE'S VIEWS (abi 13) - the `parent` field is SET HERE, in the constructor, on purpose: a view
        // handed out with a null `parent` dereferences null on its first call (the `resource.address_view`
        // lesson, measured by the spike as 2 FAILs before anything else could look at it).
        this->frame.frames_view.parent = this;
        this->frame.profiler_view.parent = this;
        this->frame.presentation_surface.parent = this;
        this->resource.heap_view.parent = this;
        this->resource.descriptor_space_view.parent = this;
        this->resource.address_view.parent = this;
        this->resource.sorting_view.parent = this;
        this->command.completion_view.parent = this;
        this->command.timing_view.parent = this;
        this->command.checkpoint_view.parent = this;
        this->frame.async_presentation_view.parent = this;
        this->resource.host_copy_view.parent = this;
        // THE DEVICE-CAPABILITY VIEW READS THIS CORE'S CACHED FACTS, so it needs its `parent` set exactly as the views
        // above do - and the omission is not silent: with a null `parent` every method answers its zero/false default,
        // which gated the MESH path off (measured: 'pipeline pbr has no mesh stage to build from' - the vertex
        // form is gone, so the app cannot start at all).
        this->device.capabilities_view.parent = this;
        this->resource.shader_groups_view.parent = this;
        this->frame.frame_command_buffers.reserve(static_cast<std::size_t>(frame.frames_in_flight));
        for (std::int32_t slot = 0; slot < frame.frames_in_flight; ++slot) {
            // EACH ONE BRINGS its POOL: make_command_buffer() creates a pool per buffer (see
            // deren::vulkan::vk_command_buffer), so the per-slot primaries share no command pool - and
            // the cleanup below, which empties this vector while the device is idle, destroys those
            // pools too.
            this->frame.frame_command_buffers.push_back(this->make_command_buffer());
        }
        // THE VIEWS THAT NAME DEVICE MEMORY HAVE TO BE EMPTIED BEFORE THE DEVICE GOES AWAY, and that is
        // what this cleanup is for: `vk_command_buffer` frees itself through the device and its pool,
        // and `vk_buffer` through VMA's allocator - do_cleanup() destroys both from the destructor
        // BODY, i.e. before any member destructor runs. do_cleanup() is LIFO and this is the LAST
        // cleanup registered in this constructor, so it runs FIRST.
        this->register_cleanup([this] {
            this->frame.frame_command_buffers.clear();
            this->frame.readback_slot_buffer.reset();
            this->frame.readback_slot_handle = VK_NULL_HANDLE;
            this->frame.readback_slot_mapped = nullptr;
            this->frame.readback_slot_size = 0;
        });
        // ---- THE ABILITY INVARIANT, CHECKED AT STARTUP (batch-1 spec §4.3, gate G2) -----------------
        // `abilities()` may only report a bit whose `query_extension()` answers with an object of that
        // kind: "reported but not retrievable" and "retrievable but not reported" are both backend bugs,
        // and both are NAMED startup failures here rather than log lines - a broken invariant is not a
        // missing device feature. This backend ANNOUNCES SEVERAL ABILITIES, so the loop runs on a
        // non-empty set and every announced bit's `query_extension(kind)` must answer with an object of
        // that kind (see core.api_core.cpp) - a bit without its object refuses to start.
        // The test half of the same gate is check_core_contract() in source/tests/test_dynamic_link.cpp.
        for (deren::promise::rhi::extension_kind const kind : deren::promise::rhi::all_extension_kinds()) {
            bool const announced = deren::promise::rhi::has_ability(this->core::abilities(), kind);
            deren::promise::rhi::extension const* ability = this->core::query_extension(kind);
            bool const serves = ability != nullptr && ability->kind() == kind;
            if (announced != serves) {
                deren::utility::log(
                    "rhi: abilities() and query_extension() disagree about extension_kind {} (announced {}, answers {})",
                    static_cast<std::uint32_t>(kind), announced, serves);
                deren::utility::panic("rhi: abilities()/query_extension() are inconsistent");
            }
        }
    };

    core::~core() {
        this->core::wait_idle();
        this->frame.present_worker.reset();
        if (command.completion_timeline != VK_NULL_HANDLE) {
            vkDestroySemaphore(this->device.logical_device, command.completion_timeline, nullptr);
        }
        frame.commands_view.group_refs.clear();
        frame.commands_view.resource_refs.clear();
        frame.commands_view.lazy_refs.clear();
        resource.lazy_descriptors.clear();
        frame.commands_view.secondary_refs.clear();
        resource.texture_groups.cache.clear();
        resource.texture_groups.dummy_view.reset();
        resource.texture_groups.dummy_image.reset();
        resource.texture_groups.records.reset();
        this->do_cleanup();
    }

    void core::init_instance() noexcept {
        VkApplicationInfo app_info = {};
        app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app_info.pApplicationName = "deren"; // must agree with project() in CMakeLists.txt and the window title
        // version injected by CMake (project(VERSION) in CMakeLists.txt) - the single source
        app_info.applicationVersion = VK_MAKE_VERSION(DEREN_VERSION_MAJOR, DEREN_VERSION_MINOR, DEREN_VERSION_PATCH);
        app_info.pEngineName = "";
        app_info.engineVersion = VK_MAKE_VERSION(DEREN_VERSION_MAJOR, DEREN_VERSION_MINOR, DEREN_VERSION_PATCH);
        app_info.apiVersion = VK_API_VERSION_1_3;

        VkInstanceCreateInfo create_info = {};
        create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        create_info.pApplicationInfo = &app_info;

        // Only windowed rendering needs WSI extensions. No GLFW calls are needed here.
        deren::utility::vessel::vector<char const*> extensions;
        if (this->create_options.native_window != nullptr) {
            extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
            extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
        }

        // validation layers + debug messenger: runtime switch from create_options (app_config's
        // [render] validation_layers; Debug defaults on, Release off - both overridable)
        bool const enable_validation = this->create_options.validation_layers;

        if (enable_validation) {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            deren::utility::log("add debug extension: {}", VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }

        // print all extensions
        deren::utility::log("required instance extension ({}):", extensions.size());
        for (auto const& ext : extensions) {
            deren::utility::log("  - {}", ext);
        }

        create_info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        create_info.ppEnabledExtensionNames = extensions.data();
        // enable validation_layers
        deren::utility::vessel::vector<char const*> validation_layers;

        if (enable_validation) {
            validation_layers = {
                "VK_LAYER_KHRONOS_validation",
            };

            // Check validation layer support
            if (check_validation_layer_support(validation_layers)) {
                create_info.enabledLayerCount = static_cast<std::uint32_t>(validation_layers.size());
                create_info.ppEnabledLayerNames = validation_layers.data();
                deren::utility::log("validation layers enabled ( {} )", validation_layers.size());
                for (auto const& layer : validation_layers) {
                    deren::utility::log("  - {}", layer);
                }
            } else {
                deren::utility::log("warning: VK_LAYER_KHRONOS_validation disabled");
                create_info.enabledLayerCount = 0;
            }
        } else {
            deren::utility::log("validation layers disabled (config [render] validation_layers = false)");
            create_info.enabledLayerCount = 0;
        }

        if (VkResult result = vkCreateInstance(&create_info, nullptr, &this->device.instance); result != VK_SUCCESS) {
            // Provide more detailed error info
            deren::utility::vessel::string error_msg = "can not create vulkan instance, error code is: ";
            switch (result) {
            case VK_ERROR_OUT_OF_HOST_MEMORY:
                error_msg += "VK_ERROR_OUT_OF_HOST_MEMORY";
                break;
            case VK_ERROR_OUT_OF_DEVICE_MEMORY:
                error_msg += "VK_ERROR_OUT_OF_DEVICE_MEMORY";
                break;
            case VK_ERROR_INITIALIZATION_FAILED:
                error_msg += "VK_ERROR_INITIALIZATION_FAILED";
                break;
            case VK_ERROR_LAYER_NOT_PRESENT:
                error_msg += "VK_ERROR_LAYER_NOT_PRESENT";
                break;
            case VK_ERROR_EXTENSION_NOT_PRESENT:
                error_msg += "VK_ERROR_EXTENSION_NOT_PRESENT";
                break;
            case VK_ERROR_INCOMPATIBLE_DRIVER:
                error_msg += "VK_ERROR_INCOMPATIBLE_DRIVER";
                break;
            default:
                error_msg += deren::utility::vessel::to_string(static_cast<std::int32_t>(result));
                break;
            }
            deren::utility::panic(error_msg);
        }
        deren::utility::log("instance init succeeded");
        deren::utility::log("instance handler is 0x{:x}", reinterpret_cast<std::uint64_t>(this->device.instance));

        // register instance destruction first, then the messenger cleanup INSIDE the
        // validation branch below: cleanup runs LIFO, so the messenger (when created) is
        // destroyed before the instance it belongs to
        this->register_cleanup([this] { vkDestroyInstance(this->device.instance, nullptr); });

        if (enable_validation) {
            // get function pointer
            auto vkCreateDebugUtilsMessengerEXT = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(this->device.instance, "vkCreateDebugUtilsMessengerEXT"));
            auto vkDestroyDebugUtilsMessengerEXT = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(this->device.instance, "vkDestroyDebugUtilsMessengerEXT"));

            if ((vkCreateDebugUtilsMessengerEXT == nullptr) || (vkDestroyDebugUtilsMessengerEXT == nullptr)) {
                deren::utility::panic("Failed to get debug utils function pointers");
            }
            VkDebugUtilsMessengerCreateInfoEXT debug_info = {};
            debug_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
            debug_info.messageSeverity =
                VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
                VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            debug_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                     VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                     VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            debug_info.pfnUserCallback = debug_callback;
            debug_info.pUserData = nullptr;

            if (vkCreateDebugUtilsMessengerEXT(this->device.instance, &debug_info, nullptr, &this->device.debug_messenger) !=
                VK_SUCCESS) {
                deren::utility::error("create debug messenger failed");
            } else {
                deren::utility::log("create debug messenger succeeded");
            }
            this->register_cleanup([vkDestroyDebugUtilsMessengerEXT, this] {
                vkDestroyDebugUtilsMessengerEXT(this->device.instance, this->device.debug_messenger, nullptr);
            });
        }
    }

    void core::init_surface() noexcept {
        if (this->create_options.native_window == nullptr) {
            deren::utility::panic("surface creation requires a window created by the caller");
        }
        VkWin32SurfaceCreateInfoKHR const info{
            .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
            .pNext = nullptr,
            .flags = 0,
            .hinstance = static_cast<HINSTANCE>(GetModuleHandleW(nullptr)),
            .hwnd = static_cast<HWND>(this->create_options.native_window),
        };
        if (vkCreateWin32SurfaceKHR(this->device.instance, &info, nullptr, &this->device.surface) != VK_SUCCESS) {
            deren::utility::panic("can not init surface (vkCreateWin32SurfaceKHR on the caller's HWND)");
        }
        register_cleanup([this] { vkDestroySurfaceKHR(this->device.instance, this->device.surface, nullptr); });
    }

    void core::init_device_and_queue() noexcept {
        this->device.physical_device = pick_suitable_device(this->device.instance, this->device.surface);

        // Collect device capabilities: one query through the feature/property pNext chains (see device_capabilities)
        device_capabilities capabilities;
        capabilities.query(this->device.physical_device);
        print_device_capabilities(capabilities);
        // keep the plain properties around (limits such as timestampPeriod drive renderer
        // decisions like the GPU pass timings) - the capabilities query already fetched them
        this->device.device_properties = capabilities.properties_2.properties;

        // 与选卡共用检查，尤其保证 descriptor heap 的着色器依赖也可用。
        auto const missing = capabilities.renderer_missing_requirements();
        if (!missing.empty()) {
            for (char const* requirement : missing) {
                deren::utility::error("Selected GPU is missing required capability: {}", requirement);
            }
            deren::utility::panic("Selected GPU no longer satisfies renderer requirements");
        }

        device_creation_info creation_info;

        creation_info.queue_families = find_queue_families(this->device.physical_device, this->device.surface);

        // Spelled as a string rather than the header macro so the build does not depend on how new the
        // Vulkan headers are; it is only ever pushed when the device advertises it.
        constexpr char const* fifo_latest_ready_extension = "VK_EXT_present_mode_fifo_latest_ready";

        if (this->create_options.native_window != nullptr) {
            creation_info.extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        }
        VkPhysicalDeviceSubgroupProperties subgroup{};
        subgroup.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
        VkPhysicalDevicePushDescriptorPropertiesKHR push{};
        push.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR;
        subgroup.pNext = &push;
        VkPhysicalDeviceProperties2 sort_properties = make_properties_2(&subgroup);
        vkGetPhysicalDeviceProperties2(this->device.physical_device, &sort_properties);
        constexpr VkSubgroupFeatureFlags required_ops = VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT |
                                                        VK_SUBGROUP_FEATURE_ARITHMETIC_BIT | VK_SUBGROUP_FEATURE_SHUFFLE_BIT;
        this->resource.gpu_sorting_available =
            check_device_extension_support(
                this->device.physical_device,
                deren::utility::vessel::vector<char const*>{VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME}) &&
            capabilities.features_1_3.synchronization2 && push.maxPushDescriptors >= 7u &&
            (subgroup.subgroupSize == 32u || subgroup.subgroupSize == 64u) &&
            (subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0u &&
            (subgroup.supportedOperations & required_ops) == required_ops &&
            this->device.device_properties.limits.maxComputeSharedMemorySize >= 20u * 1024u &&
            this->device.device_properties.limits.maxComputeWorkGroupInvocations >= 512u &&
            this->device.device_properties.limits.maxComputeWorkGroupSize[0] >= 512u;
        if (this->resource.gpu_sorting_available) {
            creation_info.extensions.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
        }

        // VK_EXT_present_mode_fifo_latest_ready is asked for only when the device has it, so the
        // extension is never enabled blindly and the present mode that needs it is only ever chosen
        // from the surface's list (see choose_swap_present_mode).
        if (this->create_options.native_window != nullptr &&
            check_device_extension_support(this->device.physical_device,
                                           deren::utility::vessel::vector<char const*>{fifo_latest_ready_extension})) {
            creation_info.extensions.push_back(fifo_latest_ready_extension);
        }

        // Ray tracing is optional and opt-in per feature, not per build: the extensions are enabled
        // when the device has them, and the two feature structs are already in the pNext chain from
        // the capabilities query - query() leaves them out when either feature is missing, so
        // "enabled" and "available" cannot disagree. A device without them runs the raster paths
        // exactly as before, with ray_query_available false and the RT features refusing to turn on.
        if (capabilities.ray_query_available) {
            constexpr deren::utility::vessel::array<char const*, 3> ray_tracing_extensions = {
                VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                VK_KHR_RAY_QUERY_EXTENSION_NAME,
                VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME, // required by the AS extension itself
            };
            for (char const* extension : ray_tracing_extensions) {
                creation_info.extensions.push_back(extension);
            }
        }
        // The RT pipeline and its maintenance1 features, then the micromap: each name is pushed only when
        // the capability query proved BOTH the extension and its feature, so an enabled extension and an
        // available feature cannot disagree (the rule the ray-query block above follows).
        if (capabilities.ray_tracing_pipeline_available) {
            constexpr deren::utility::vessel::array<char const*, 2> ray_tracing_pipeline_extensions = {
                VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
                VK_KHR_RAY_TRACING_MAINTENANCE_1_EXTENSION_NAME,
            };
            for (char const* extension : ray_tracing_pipeline_extensions) {
                creation_info.extensions.push_back(extension);
            }
        }
        if (capabilities.opacity_micromap_available) {
            creation_info.extensions.push_back(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
        }
        // ... and the descriptor heap, which is independent of all of the above: it changes how BINDINGS are
        // stored (descriptors in a buffer the application writes) rather than how rays are traced. Its feature
        // struct is the first extension link in the query chain for the same reason, and it is pushed here on
        // the same rule - the capability query proved both the extension and its feature.
        if (capabilities.descriptor_heap_available) {
            // ITS DEPENDENCY FIRST, because the heap is not a legal enabled extension without one of the two
            // (VUID-vkCreateDevice-ppEnabledExtensionNames-01387). The capability query resolved which of them
            // this device has and made the heap unavailable when it has neither, so this cannot push a name the
            // device does not support.
            creation_info.extensions.push_back(capabilities.descriptor_heap_extension_name);
            // ... and the heap's shaders' dependency, without which no `descriptor_heap` declaration can be
            // turned into a shader module at all (see the capability layer): the extension whose SPIR-V declares
            // untyped pointers.
            creation_info.extensions.push_back(capabilities.untyped_pointers_dependency);
            creation_info.extensions.push_back(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
        }
        // ... and mesh shaders, the other independent extension: it replaces the VERTEX stage with a MESH
        // stage (and, where the device has one, adds a TASK stage), so it neither needs nor is needed by
        // anything above. Its feature struct is the second independent link in the query chain on the same
        // rule - pushed only when the query proved both the extension and the meshShader feature, so an
        // enabled extension and an available feature cannot disagree. No dependency name is pushed with it:
        // VK_EXT_mesh_shader's dependencies (VK_KHR_spirv_1_4, VK_VERSION_1_2) are both satisfied by the 1.3
        // device this renderer creates, unlike the heap's pair.
        if (capabilities.mesh_shader_available) {
            creation_info.extensions.push_back(VK_EXT_MESH_SHADER_EXTENSION_NAME);
        }
        // GENERAL 布局是强制要求，上面的共用检查已确认扩展与功能均可用。
        creation_info.extensions.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);

        // 自有图像上传/读回同样要求 host image copy，GENERAL 的两个方向均已检查。
        // Swapchain 读回仍使用 copy command，因为其图像没有 HOST_TRANSFER usage。
        creation_info.extensions.push_back(VK_EXT_HOST_IMAGE_COPY_EXTENSION_NAME);

        if (!check_device_extension_support(this->device.physical_device, creation_info.extensions)) {
            deren::utility::panic("Required device extensions not supported");
        }

        // Features go through the pNext chain (device_capabilities query result, incl. all 1.1/1.2/1.3 supported features)
        creation_info.pNext = capabilities.device_pnext();

        auto const [device, graphics_family_index, present_family_index, graphics_queue, present_queue] =
            create_logical_device(this->device.physical_device, creation_info); // NOLINT(*-misplaced-const)

        this->device.logical_device = device;

        // ---- MESH SHADERS: the capability half (docs/mesh_shaders.md). The extension is enabled above only when
        //      the feature is there, so `mesh_shader_available` and "the feature struct is in the device chain" are
        //      the same fact; the dispatch command is an EXTENSION command the loader's import library does not
        //      export (`vkCmdDrawMeshTasksEXT` is an undefined symbol if called directly), which is why it is
        //      resolved here through vkGetDeviceProcAddr. Null means the extension is absent.
        this->device.mesh_shader_available = capabilities.mesh_shader_available;
        this->device.buffer_int64_atomics_available = capabilities.features_2.features.shaderInt64 == VK_TRUE &&
                                                      capabilities.features_1_2.shaderBufferInt64Atomics == VK_TRUE;
        this->device.task_shader_available =
            capabilities.mesh_shader_available && capabilities.mesh_shader_features.taskShader == VK_TRUE;
        if (this->device.mesh_shader_available) {
            this->device.mesh_dispatch =
                reinterpret_cast<PFN_vkCmdDrawMeshTasksEXT>(vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksEXT"));
            // the indirect twin comes from the same extension and is resolved the same way; it answers null
            // independently, and the dispatch path treats that as "no indirect route" rather than as an error
            this->device.mesh_dispatch_indirect = reinterpret_cast<PFN_vkCmdDrawMeshTasksIndirectEXT>(
                vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksIndirectEXT"));
        }

        // ---- THE RAY-TRACING LAUNCH: the same rule and the same shape as the mesh commands above. It is the
        //      extension entry point the recording face's `command_buffer::trace_rays` records through (abi 24),
        //      and it is resolved ONCE here rather than per launch - so a device without the ray-tracing pipeline
        //      extension answers null and the verb records nothing (see the member's note).
        this->device.ray_trace_launch =
            reinterpret_cast<PFN_vkCmdTraceRaysKHR>(vkGetDeviceProcAddr(device, "vkCmdTraceRaysKHR"));

        // ---- THE ACCELERATION-STRUCTURE ENTRY POINTS (tier-1 since abi 26): the same rule and the same shape
        //      again, and they are resolved HERE rather than per create/build for the same reason the mesh
        //      commands are - one lookup at startup, and a null answers "this device cannot" at every call site
        //      instead of a per-call lookup that could fail quietly. A device without VK_KHR_acceleration_structure
        //      leaves all five null, `create_acceleration_structure` refuses by name, and the two recording verbs
        //      answer `unsupported`.
        if (capabilities.ray_query_available) {
            this->device.acceleration_structure_create = reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device, "vkCreateAccelerationStructureKHR"));
            this->device.acceleration_structure_destroy = reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device, "vkDestroyAccelerationStructureKHR"));
            this->device.acceleration_structure_build_sizes = reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>(
                vkGetDeviceProcAddr(device, "vkGetAccelerationStructureBuildSizesKHR"));
            this->device.acceleration_structure_address = reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>(
                vkGetDeviceProcAddr(device, "vkGetAccelerationStructureDeviceAddressKHR"));
            this->device.acceleration_structure_build = reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>(
                vkGetDeviceProcAddr(device, "vkCmdBuildAccelerationStructuresKHR"));
            // "THE EXTENSION IS ENABLED" HAS TO MEAN ALL FIVE ARE CALLABLE (the rule host image copy states
            // above): the extension is what the backend ENABLED at startup, so a name that does not resolve is
            // a startup fact worth naming rather than a create-time surprise.
            if (this->device.acceleration_structure_create == nullptr ||
                this->device.acceleration_structure_destroy == nullptr ||
                this->device.acceleration_structure_build_sizes == nullptr ||
                this->device.acceleration_structure_address == nullptr ||
                this->device.acceleration_structure_build == nullptr) {
                deren::utility::panic("VK_KHR_acceleration_structure is enabled but a separate one five entry points did not "
                                      "resolve through vkGetDeviceProcAddr");
            }
        }

        // ---- THE MICROMAP ENTRY POINTS (tier-1 since abi 27): the same shape, gated on the capability the
        //      backend already computed (VK_EXT_opacity_micromap), and resolved here for the same reason - one
        //      lookup at startup, and a null answers "this device cannot" at both call sites.
        if (capabilities.opacity_micromap_available) {
            this->device.micromap_create =
                reinterpret_cast<PFN_vkCreateMicromapEXT>(vkGetDeviceProcAddr(device, "vkCreateMicromapEXT"));
            this->device.micromap_destroy =
                reinterpret_cast<PFN_vkDestroyMicromapEXT>(vkGetDeviceProcAddr(device, "vkDestroyMicromapEXT"));
            this->device.micromap_build_sizes =
                reinterpret_cast<PFN_vkGetMicromapBuildSizesEXT>(vkGetDeviceProcAddr(device, "vkGetMicromapBuildSizesEXT"));
            this->device.micromap_build =
                reinterpret_cast<PFN_vkCmdBuildMicromapsEXT>(vkGetDeviceProcAddr(device, "vkCmdBuildMicromapsEXT"));
            if (this->device.micromap_create == nullptr || this->device.micromap_destroy == nullptr ||
                this->device.micromap_build_sizes == nullptr || this->device.micromap_build == nullptr) {
                deren::utility::panic("VK_EXT_opacity_micromap is enabled but a separate one four entry points did not resolve "
                                      "through vkGetDeviceProcAddr");
            }
        }

        // ---- HOST IMAGE COPY: the same shape as the mesh commands above (extension entry points fetched
        //      through vkGetDeviceProcAddr, because the loader's import library does not export them) - and
        //      the OPPOSITE POLICY: VK_EXT_host_image_copy is required, so a name that does not resolve is a
        //      NAMED STARTUP FAILURE rather than a quiet switch to another mechanism. BOTH directions are
        //      resolved here and checked: `vkCopyImageToMemoryEXT` (image -> host) and `vkCopyMemoryToImageEXT`
        //      (host -> image, the texture upload path), because "the extension is enabled" has to mean both
        //      are callable. See docs/host_image_copy.md.
        this->device.host_image_copy_available = capabilities.host_image_copy_available;
        this->device.copy_image_to_memory =
            reinterpret_cast<PFN_vkCopyImageToMemoryEXT>(vkGetDeviceProcAddr(device, "vkCopyImageToMemoryEXT"));
        this->device.copy_memory_to_image =
            reinterpret_cast<PFN_vkCopyMemoryToImageEXT>(vkGetDeviceProcAddr(device, "vkCopyMemoryToImageEXT"));
        if (this->device.copy_image_to_memory == nullptr) {
            deren::utility::panic(
                "VK_EXT_host_image_copy is enabled but vkCopyImageToMemoryEXT did not resolve through vkGetDeviceProcAddr");
        }
        if (this->device.copy_memory_to_image == nullptr) {
            deren::utility::panic(
                "VK_EXT_host_image_copy is enabled but vkCopyMemoryToImageEXT did not resolve through vkGetDeviceProcAddr");
        }
        // ... and the allocator gets it, because THE IMAGE UPLOAD IS THAT CALL: vma.cppm's
        // host_image_upload() copies each mip from the caller's memory into the image with it (the image
        // carries VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT for exactly that reason). Handing the resolved
        // pointer down keeps the capability check in ONE place - here, before anything is uploaded.
        this->device.vma.set_host_image_copy(this->device.copy_memory_to_image);

        // ---- THE DESCRIPTOR HEAP's LIMITS, recorded here and not created here: the heap's buffers come from the
        //      ALLOCATOR, and vma.init() runs at the END of the constructor (after every init_* step), so a
        //      create_buffer at this point is a call on an uninitialised allocator - which is an access violation
        //      with no log line, no validation message and no allocation error. The capabilities are in scope
        //      here and nowhere later, so this copies the numbers and the constructor does the creation.
        if (capabilities.descriptor_heap_available) {
            auto const& heap = capabilities.descriptor_heap_properties;
            this->resource.descriptor_heap_limits = heap_limits{
                .max_resource_size = heap.maxResourceHeapSize,
                .max_sampler_size = heap.maxSamplerHeapSize,
                .resource_alignment = heap.resourceHeapAlignment,
                .sampler_alignment = heap.samplerHeapAlignment,
                .resource_reserved = heap.minResourceHeapReservedRange,
                .sampler_reserved_with_embedded = heap.minSamplerHeapReservedRangeWithEmbedded,
                .buffer_descriptor_size = static_cast<std::uint32_t>(heap.bufferDescriptorSize),
                .image_descriptor_size = static_cast<std::uint32_t>(heap.imageDescriptorSize),
                .sampler_descriptor_size = static_cast<std::uint32_t>(heap.samplerDescriptorSize),
                .max_push_data = static_cast<std::uint32_t>(heap.maxPushDataSize),
                .max_embedded_samplers = heap.maxDescriptorHeapEmbeddedSamplers,
            };
        }
        this->device.graphics_queue_handle = graphics_queue;
        this->device.present_queue_handle = present_queue;
        this->device.graphics_queue_family_index = graphics_family_index;
        this->device.present_queue_family_index = present_family_index;

        // What the device ended up with, for the passes that need it (see the members: the ray-traced
        // paths are skipped rather than broken on a device without them).
        this->device.ray_query_available = capabilities.ray_query_available;
        this->device.ray_tracing_pipeline_available = capabilities.ray_tracing_pipeline_available;
        this->device.opacity_micromap_available = capabilities.opacity_micromap_available;
        this->device.acceleration_structure_properties = capabilities.acceleration_structure_properties;
        this->device.opacity_micromap_properties = capabilities.opacity_micromap_properties;
        this->device.ray_tracing_pipeline_properties = capabilities.ray_tracing_pipeline_properties;

        deren::utility::log("device and queue init succeeded");

        register_cleanup([this] {
            if (this->device.logical_device != VK_NULL_HANDLE) {
                vkDestroyDevice(this->device.logical_device, nullptr);
            }
        });
    }

    void core::init_swap_chain() noexcept {
        if (this->create_options.native_window == nullptr) {
            this->frame.swap_chain_image_format = VK_FORMAT_B8G8R8A8_SRGB;
            this->frame.swap_chain_extent = {static_cast<std::uint32_t>(std::max(1, this->create_options.window_width)),
                                             static_cast<std::uint32_t>(std::max(1, this->create_options.window_height))};
            this->frame.swapchain_transfer_src_supported = true;
            this->frame.swap_chain_images.resize(deren::promise::rhi::max_frames_in_flight);
            deren::utility::vessel::vector<VkDeviceMemory> allocations(this->frame.swap_chain_images.size());
            for (std::size_t i = 0; i < allocations.size(); ++i) {
                VkImageCreateInfo info{};
                info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
                info.imageType = VK_IMAGE_TYPE_2D;
                info.format = this->frame.swap_chain_image_format;
                info.extent = {this->frame.swap_chain_extent.width, this->frame.swap_chain_extent.height, 1};
                info.mipLevels = info.arrayLayers = 1;
                info.samples = VK_SAMPLE_COUNT_1_BIT;
                info.tiling = VK_IMAGE_TILING_OPTIMAL;
                info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (vkCreateImage(this->device.logical_device, &info, nullptr, &frame.swap_chain_images[i]) != VK_SUCCESS) {
                    deren::utility::panic("failed to create offscreen image");
                }
                VkMemoryRequirements requirements{};
                vkGetImageMemoryRequirements(this->device.logical_device, frame.swap_chain_images[i], &requirements);
                VkMemoryAllocateInfo allocation{};
                allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                allocation.allocationSize = requirements.size;
                allocation.memoryTypeIndex = find_memory_type(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                              this->device.physical_device);
                if (vkAllocateMemory(this->device.logical_device, &allocation, nullptr, &allocations[i]) != VK_SUCCESS ||
                    vkBindImageMemory(this->device.logical_device, frame.swap_chain_images[i], allocations[i], 0) !=
                        VK_SUCCESS) {
                    deren::utility::panic("failed to allocate offscreen image memory");
                }
            }
            register_cleanup([this, allocations] {
                for (auto image : frame.swap_chain_images) {
                    vkDestroyImage(this->device.logical_device, image, nullptr);
                }
                for (auto memory : allocations) {
                    vkFreeMemory(this->device.logical_device, memory, nullptr);
                }
            });
            deren::utility::log("offscreen: {} created images, no window, surface or swapchain",
                                frame.swap_chain_images.size());
            return;
        }
        auto const [capabilities, formats, present_modes] =
            query_swap_chain_support(this->device.physical_device, this->device.surface);

        // Add checks:
        if (formats.empty() || present_modes.empty()) {
            deren::utility::panic("Swap chain not adequately supported");
        }

        auto const [format, color_space] = choose_swap_surface_format(formats);
        VkPresentModeKHR const present_mode = choose_swap_present_mode(present_modes, this->create_options.vsync);
        {
            char const* name = "other";
            if (present_mode == present_mode_fifo_latest_ready) {
                name = "fifo-latest-ready";
            } else if (present_mode == VK_PRESENT_MODE_MAILBOX_KHR) {
                name = "mailbox";
            } else if (present_mode == VK_PRESENT_MODE_FIFO_KHR) {
                name = "fifo";
            } else if (present_mode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                name = "immediate";
            }
            // Logged because it decides whether the fps counter can be believed: with a vsync mode the
            // presented rate is the display's, not the renderer's.
            deren::utility::log("swapchain: present mode {} (vsync {}, {} modes offered)", name, this->create_options.vsync,
                                present_modes.size());
        }

        // `create_options`' dedicated window size is passed as the fallback extent: this is the size init_window
        // asked glfwCreateWindow for two calls up, and it is what choose_swap_extent uses when the surface
        // leaves the extent to the application AND the window reports no framebuffer (a hidden or not yet
        // mapped window can). See that function: the value is the caller's, not one invented there.
        ::deren::promise::rhi::image_extent const extent = choose_swap_extent(
            capabilities, this->device.window, this->create_options.window_width, this->create_options.window_height);

        std::uint32_t image_count = capabilities.minImageCount + 1;

        if (capabilities.maxImageCount > 0 && image_count > capabilities.maxImageCount) {
            image_count = capabilities.maxImageCount;
        }

        image_count = std::max(image_count, capabilities.minImageCount);

        VkSwapchainCreateInfoKHR create_info = {};
        create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        create_info.surface = this->device.surface;

        create_info.minImageCount = image_count;
        create_info.imageFormat = format;
        create_info.imageColorSpace = color_space;
        create_info.imageExtent = VkExtent2D{.width = extent.width, .height = extent.height};
        create_info.imageArrayLayers = 1;
        create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        // The F12 screenshot read-back copies FROM a swapchain image (vkCmdCopyImageToBuffer), which
        // requires the image to have been created with TRANSFER_SRC usage
        // (VUID-vkCmdCopyImageToBuffer-srcImage-00186). Ask for it when the surface supports it -
        // imageUsage has to stay a subset of the surface's supportedUsageFlags - and remember the
        // answer so the screenshot path can disable itself instead of performing an illegal copy on a
        // surface that does not.
        this->frame.swapchain_transfer_src_supported =
            (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
        if (this->frame.swapchain_transfer_src_supported) {
            create_info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        } else {
            deren::utility::log("swapchain: surface does not support VK_IMAGE_USAGE_TRANSFER_SRC_BIT - screenshots disabled");
        }
        // ---- AND THE SURFACE FACT ABOUT HOST_TRANSFER, RECORDED AND NOT BRANCHED ON. A swapchain image's
        //      usage must be a subset of the surface's supportedUsageFlags
        //      (VUID-VkSwapchainCreateInfoKHR-imageUsage-01276), and `vkCopyImageToMemoryEXT` needs its
        //      source image created with VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT - so where that bit is
        //      absent (every surface this renderer has been run on; the raw vulkaninfo output is in the
        //      batch report), a host copy of a swapchain image is impossible and the read-back uses the
        //      copy command (recorded inside the frame, before the present transition - see
        //      the read-back copy in runtime.frames.cppm's end_recording). That is a property of the
        //      SURFACE, not a capability the
        //      backend may require, so it selects nothing at run time: one line RECORDS which mechanism
        //      the read-back uses, and there is only one.
        if ((capabilities.supportedUsageFlags & VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT) == 0) {
            deren::utility::log("swapchain: the surface does not list VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT, so the read-back "
                                "uses vkCmdCopyImageToBuffer "
                                "(the host image copy serves the images this renderer creates itself)");
        }

        queue_family_indices const indices = find_queue_families(this->device.physical_device, this->device.surface);
        if (!indices.compute_family || !indices.graphics_family || !indices.present_family) {
            deren::utility::panic("find queue family index failed");
        }

        std::uint32_t const queue_family_indices[] = {indices.graphics_family.value(), indices.present_family.value()};

        if (indices.graphics_family != indices.present_family) {
            create_info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            create_info.queueFamilyIndexCount = 2;
            create_info.pQueueFamilyIndices = queue_family_indices;
        } else {
            create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            create_info.queueFamilyIndexCount = 0;     // Optional
            create_info.pQueueFamilyIndices = nullptr; // Optional
        }

        create_info.preTransform = capabilities.currentTransform;
        create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        create_info.presentMode = present_mode;
        create_info.clipped = VK_TRUE;
        create_info.oldSwapchain = VK_NULL_HANDLE;

        if (vkCreateSwapchainKHR(this->device.logical_device, &create_info, nullptr, &this->frame.swap_chain) != VK_SUCCESS) {
            deren::utility::panic("failed to create swap chain!");
        }

        vkGetSwapchainImagesKHR(this->device.logical_device, this->frame.swap_chain, &image_count, nullptr);
        // THE PROMISE `rhi::max_swapchain_images` MAKES IS KEPT HERE, LOUDLY (③-D/E item A1): a driver that
        // reports more images than the contract promises would make every caller's per-image array too
        // small, and the engine sizes those as plain C++ arrays. So this REFUSES - it does not clamp and it
        // does not resize past the constant. The named message carries both numbers and the reason, because
        // the fix is a contract decision (the abi-17 `swapchain::image_count()` route), not a retry.
        if (image_count > deren::promise::rhi::max_swapchain_images) {
            deren::utility::panic(
                std::source_location::current(),
                "swapchain: the driver reports {} images but rhi::max_swapchain_images promises at most {} - "
                "the engine's per-image arrays are sized by the contract's number, so this backend cannot serve "
                "that swapchain (clamping is not an option: the images exist). Change the contract's bound "
                "(and every array sized by it) or take the abi-17 swapchain::image_count() route",
                image_count, deren::promise::rhi::max_swapchain_images);
        }
        this->frame.swap_chain_images.resize(image_count);
        vkGetSwapchainImagesKHR(this->device.logical_device, this->frame.swap_chain, &image_count,
                                this->frame.swap_chain_images.data());
        deren::utility::log("swapchain: {} images (requested {}), {} frame slots", image_count, create_info.minImageCount,
                            deren::promise::rhi::max_frames_in_flight);

        this->frame.swap_chain_image_format = format;
        this->frame.swap_chain_extent = extent;

        register_cleanup([this] {
            if (frame.swap_chain != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(this->device.logical_device, frame.swap_chain, nullptr);
                frame.swap_chain = VK_NULL_HANDLE;
            }
        });
    }

    void core::init_image_views() noexcept {

        this->frame.swap_chain_image_views.resize(this->frame.swap_chain_images.size());
        for (std::size_t i = 0; i < this->frame.swap_chain_images.size(); i++) {
            VkImageViewCreateInfo const create_info =
                make_image_view_info(this->frame.swap_chain_images[i], frame.swap_chain_image_format, VK_IMAGE_VIEW_TYPE_2D,
                                     VK_IMAGE_ASPECT_COLOR_BIT, 1, 1);
            if (vkCreateImageView(this->device.logical_device, &create_info, nullptr, &this->frame.swap_chain_image_views[i]) !=
                VK_SUCCESS) {
                deren::utility::panic("failed to create image views!");
            }
        }
        register_cleanup([this] {
            for (auto const& image_view : this->frame.swap_chain_image_views) {
                vkDestroyImageView(this->device.logical_device, image_view, nullptr);
            }
            this->frame.swap_chain_image_views.clear();
        });
    }

    void core::create_depth_image(VkImage& image, VkDeviceMemory& image_memory, VkImageView& image_view) const noexcept {
        // Use the swapchain size stored in the class
        auto const& extent = this->render_extent();
        auto const width = extent.width;
        auto const height = extent.height;

        // 1. Create images
        VkImageCreateInfo image_info = {};
        image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.extent = {width, height, 1};
        image_info.mipLevels = 1;
        image_info.arrayLayers = 1;
        image_info.format = this->frame.depth_attachment_format;
        image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
        image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image_info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        if (vkCreateImage(this->device.logical_device, &image_info, nullptr, &image) != VK_SUCCESS) {
            // No vkDestroyImage on this path: `image` is the caller's out-parameter and vkCreateImage
            // leaves it untouched when it fails, so destroying it here would pass a handle that was
            // never created.
            deren::utility::panic("failed to create depth image!");
        }

        // 2. Allocate memory
        VkMemoryRequirements mem_requirements;
        vkGetImageMemoryRequirements(this->device.logical_device, image, &mem_requirements);

        VkMemoryAllocateInfo alloc_info = {};
        alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        alloc_info.allocationSize = mem_requirements.size;
        alloc_info.memoryTypeIndex = find_memory_type(mem_requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                      this->device.physical_device);

        if (vkAllocateMemory(this->device.logical_device, &alloc_info, nullptr, &image_memory) != VK_SUCCESS) {
            deren::utility::panic("failed to allocate depth image memory!");
        }

        vkBindImageMemory(this->device.logical_device, image, image_memory, 0);

        // 3. Create image views
        VkImageViewCreateInfo const view_info = make_image_view_info(image, this->frame.depth_attachment_format,
                                                                     VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 1);

        if (vkCreateImageView(this->device.logical_device, &view_info, nullptr, &image_view) != VK_SUCCESS) {
            deren::utility::panic("failed to create depth image view!");
        }
    }

    void core::create_depth_resources() noexcept {

        frame.depth_attachment_format = find_depth_format(this->device.physical_device);

        // First test whether the depth format is valid
        if (frame.depth_attachment_format == VK_FORMAT_UNDEFINED) {
            deren::utility::panic("can't find supported depth format");
        }

        // Single-sampled, always: the scene renders into a 1x G-buffer whose depth is its, and
        // this main depth image is what the no-G-buffer fallback instance (and nothing else) uses.
        // There is no sample count to resolve here - the [render] msaa setting went with the forward
        // path, which was its only consumer.

        frame.depth_images.resize(frame.swap_chain_image_views.size());
        frame.depth_image_views.resize(frame.swap_chain_image_views.size());
        frame.depth_image_memories.resize(frame.swap_chain_image_views.size()); // make sure memory is allocated

        for (std::size_t i = 0; i < frame.swap_chain_image_views.size(); i++) {
            // Call create_depth_image directly, but make sure the arguments are correct
            create_depth_image(frame.depth_images[i], frame.depth_image_memories[i], frame.depth_image_views[i]);
        }

        register_cleanup([this] {
            for (auto const& view : frame.depth_image_views) {
                vkDestroyImageView(this->device.logical_device, view, nullptr);
            }
            for (auto const& image : frame.depth_images) {
                vkDestroyImage(this->device.logical_device, image, nullptr);
            }
            for (auto const& memory : frame.depth_image_memories) {
                vkFreeMemory(this->device.logical_device, memory, nullptr);
            }
            frame.depth_image_views.clear();
            frame.depth_images.clear();
            frame.depth_image_memories.clear();
        });
    }

    // ---- THE RENDER TARGETS THE BACKEND NO LONGER CREATES (③-D/E A1.7) ---------------------------------
    // `create_render_targets()` and the three raw target-image helpers that stood here
    // (`create_target_image`, `create_target_image_3d`, `create_target_image_cube`) are gone: every target
    // they allocated is created by the ENGINE now, through the contract, at the frame's render extent or at
    // a size derived from it (`runtime::create_render_chain_targets`, released and rebuilt per generation).
    // They went with the LAST caller - the furnace environment cube in A1.6 - and no caller was left for any
    // of them, which is the same 'dead code is deleted, not left' rule the earlier boundary batches followed.
    // The backend's depth path (`create_depth_image` / `create_depth_resources`) is NOT one of them: the
    // forward path's depth image is the backend's and still created here.

    void core::create_sync_objects() {
        // Per frame slot: one BINARY image-available semaphore (vkAcquireNextImageKHR requires
        // binary) + one TIMELINE semaphore that replaces the old per-slot fences and counts
        // completed submissions. vkQueuePresentKHR also requires a binary wait, but present may
        // run on a separate queue, so the present-ready gates are ONE BINARY PER SWAPCHAIN IMAGE
        // (an image is only re-acquired after its present finished, which keeps the per-image
        // gate safe across queues).
        frame.image_available_semaphores.resize(frame.frames_in_flight);
        frame.present_ready_semaphores.resize(frame.swap_chain_images.size());
        frame.frame_done_semaphores.resize(frame.frames_in_flight);
        frame.frame_done_values.assign(frame.frames_in_flight, 0);

        VkSemaphoreTypeCreateInfo timeline_type = make_timeline_semaphore_type_info();
        VkSemaphoreCreateInfo binary_info = make_binary_semaphore_info();

        for (std::size_t i = 0; i < frame.frames_in_flight; ++i) {
            if (vkCreateSemaphore(this->device.logical_device, &binary_info, nullptr, &frame.image_available_semaphores[i]) !=
                VK_SUCCESS) {
                deren::utility::panic("failed to create image-available semaphore");
            }
            VkSemaphoreCreateInfo timeline_info = binary_info;
            timeline_info.pNext = &timeline_type;
            if (vkCreateSemaphore(this->device.logical_device, &timeline_info, nullptr, &frame.frame_done_semaphores[i]) !=
                VK_SUCCESS) {
                deren::utility::panic("failed to create frame-done timeline semaphore");
            }
        }
        for (auto& semaphore : frame.present_ready_semaphores) {
            if (vkCreateSemaphore(this->device.logical_device, &binary_info, nullptr, &semaphore) != VK_SUCCESS) {
                deren::utility::panic("failed to create present-ready semaphore");
            }
        }

        register_cleanup([this] {
            for (auto const& semaphore : frame.image_available_semaphores) {
                vkDestroySemaphore(this->device.logical_device, semaphore, nullptr);
            }
            for (auto const& semaphore : frame.present_ready_semaphores) {
                vkDestroySemaphore(this->device.logical_device, semaphore, nullptr);
            }
            for (auto const& semaphore : frame.frame_done_semaphores) {
                vkDestroySemaphore(this->device.logical_device, semaphore, nullptr);
            }
        });
    }

    void core::create_timestamp_query_pool() noexcept {
        // Two device facts decide whether pass timings are possible: how wide the timestamp
        // counter of a graphics queue is (timestampValidBits - a family that cannot write
        // timestamps reports 0) and how long one tick takes (timestampPeriod, ns/tick).
        std::uint32_t family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(this->device.physical_device, &family_count, nullptr);
        deren::utility::vessel::vector<VkQueueFamilyProperties> families(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(this->device.physical_device, &family_count, families.data());
        if (this->device.graphics_queue_family_index < families.size()) {
            this->frame.timestamp_valid_bits = families[this->device.graphics_queue_family_index].timestampValidBits;
            this->command.synchronization_queue_flags = families[this->device.graphics_queue_family_index].queueFlags;
        }
        this->frame.timestamp_period_ns = this->device.device_properties.limits.timestampPeriod;

        if (this->frame.timestamp_valid_bits == 0 || this->frame.timestamp_period_ns <= 0.0f) {
            deren::utility::log("gpu timing: unavailable on this queue ({} valid bits, {} ns/tick) - pass timings are off",
                                this->frame.timestamp_valid_bits, static_cast<double>(this->frame.timestamp_period_ns));
            return;
        }

        VkQueryPoolCreateInfo const pool_info = make_query_pool_info(
            VK_QUERY_TYPE_TIMESTAMP, static_cast<std::uint32_t>(frame.frames_in_flight) * gpu_timing_mark_capacity); // NOLINT
        if (vkCreateQueryPool(this->device.logical_device, &pool_info, nullptr, &this->frame.timestamp_query_pool) !=
            VK_SUCCESS) {
            deren::utility::log("gpu timing: timestamp query pool creation failed - pass timings are off");
            this->frame.timestamp_query_pool = VK_NULL_HANDLE;
            return;
        }
        this->frame.gpu_timing_supported = true;
        deren::utility::log("gpu timing: {} marks/frame available ({} ns/tick, {} valid bits)", gpu_timing_mark_capacity,
                            static_cast<double>(this->frame.timestamp_period_ns), this->frame.timestamp_valid_bits);

        register_cleanup([this] {
            if (this->frame.timestamp_query_pool != VK_NULL_HANDLE) {
                vkDestroyQueryPool(this->device.logical_device, this->frame.timestamp_query_pool, nullptr);
            }
        });
    }
} // namespace deren::vulkan
