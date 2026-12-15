/** @file
 * @brief Output-sized G-buffer and HDR resources shared by the scene and post passes.
 * This producer has no recording stage. The chain tracks the generations; host routing and barriers
 * keep their existing behavior. scene_color is an alias, not an allocation request.
 *
 * THE STOCHASTIC PUNCTUAL LIGHTING CHAIN (ml_trace / ml_resolve / ml_history) IS NOT HERE ANY MORE: the feature
 * was removed temporarily, so its three per-swapchain-image targets, their heap slots and their half-resolution
 * extents went with it. Family indices below are therefore the ones the runtime's arrays use, and they shifted
 * (rt_shadow_visibility is 13 now).
 */
module;

export module deren.engine.pass.output_targets;
export import deren.vstd;
export import deren.utility.shared;
import deren.engine.pass;
import deren.engine.render_resource;
import deren.engine.render_layout;
import deren.promise.rhi;

export namespace deren::engine::pass {
    class output_targets_pass final : public frame_pass {
    public:
        static constexpr std::size_t resource_count = 31;

    private:
        deren::utility::vessel::array<bool, resource_count> required = [] {
            deren::utility::vessel::array<bool, resource_count> values{};
            for (std::size_t i = 0; i < 15; ++i) {
                values[i] = true;
            }
            // the reflection target and its denoiser images are always allocated; the feature only gates their writers
            for (std::size_t i = 17; i < resource_count; ++i) {
                values[i] = true;
            }
            return values;
        }();
        bool software_resources_selected = false;
        render_resource::instances::resource_snapshot resource_view;

    public:
        static constexpr deren::utility::vessel::array ids{
            render_resource::resource_id::hdr,
            render_resource::resource_id::gbuffer_albedo,
            render_resource::resource_id::gbuffer_normal,
            render_resource::resource_id::gbuffer_material,
            render_resource::resource_id::velocity,
            render_resource::resource_id::scene_input,
            render_resource::resource_id::gbuffer_depth,
            render_resource::resource_id::taa_history,
            render_resource::resource_id::ldr,
            render_resource::resource_id::bloom_level0,
            render_resource::resource_id::bloom_level1,
            render_resource::resource_id::bloom_level2,
            render_resource::resource_id::bloom_level3,
            render_resource::resource_id::rt_shadow_visibility,
            render_resource::resource_id::visibility_buffer,
            render_resource::resource_id::software_depth,
            render_resource::resource_id::software_id,
            render_resource::resource_id::rt_reflection,
            render_resource::resource_id::rt_reflection_denoised,
            render_resource::resource_id::rt_reflection_reprojected,
            render_resource::resource_id::rt_reflection_average,
            render_resource::resource_id::rt_reflection_moments,
            render_resource::resource_id::rt_reflection_moments_prefiltered,
            render_resource::resource_id::rt_reflection_moments_history,
            render_resource::resource_id::rt_reflection_surface_history,
            render_resource::resource_id::rt_reflection_depth_history,
            render_resource::resource_id::rt_reflection_average_history,
            render_resource::resource_id::rt_reflection_prefiltered,
            render_resource::resource_id::rt_reflection_denoised_history,
            render_resource::resource_id::rt_reflection_surface_current,
            render_resource::resource_id::rt_reflection_depth_current,
        };
        static constexpr deren::utility::vessel::array heap_slots{
            render_layout::heap_slots::post_color,
            render_layout::heap_slots::gbuffer_albedo,
            render_layout::heap_slots::gbuffer_normal,
            render_layout::heap_slots::gbuffer_material,
            render_layout::heap_slots::gbuffer_velocity,
            render_layout::heap_slots::taa_current,
            render_layout::heap_slots::gbuffer_depth,
            render_layout::heap_slots::taa_history,
            render_layout::heap_slots::display_color,
            render_layout::heap_slots::bloom_l0,
            render_layout::heap_slots::bloom_l0 + render_layout::heap_image_capacity,
            render_layout::heap_slots::bloom_l0 + 2u * render_layout::heap_image_capacity,
            render_layout::heap_slots::bloom_l0 + 3u * render_layout::heap_image_capacity,
            render_layout::heap_slots::rt_visibility,
            render_layout::heap_slots::visibility,
            render_layout::heap_slots::software_depth,
            render_layout::heap_slots::software_id,
            render_layout::heap_slots::rt_reflection,
            render_layout::heap_slots::rt_reflection_denoised,
            render_layout::heap_slots::rt_reflection_reprojected,
            render_layout::heap_slots::rt_reflection_average,
            render_layout::heap_slots::rt_reflection_moments,
            render_layout::heap_slots::rt_reflection_moments_prefiltered,
            render_layout::heap_slots::rt_reflection_moments_history,
            render_layout::heap_slots::rt_reflection_surface_history,
            render_layout::heap_slots::rt_reflection_depth_history,
            render_layout::heap_slots::rt_reflection_average_history,
            render_layout::heap_slots::rt_reflection_prefiltered,
            render_layout::heap_slots::rt_reflection_denoised_history,
            render_layout::heap_slots::rt_reflection_surface_current,
            render_layout::heap_slots::rt_reflection_depth_current,
        };
        static constexpr deren::utility::vessel::array<std::uint32_t, resource_count> storage_slots = [] {
            deren::utility::vessel::array<std::uint32_t, resource_count> slots{};
            slots[13] = render_layout::heap_slots::rt_visibility_storage;
            slots[15] = render_layout::heap_slots::software_depth_storage;
            slots[16] = render_layout::heap_slots::software_id_storage;
            slots[17] = render_layout::heap_slots::rt_reflection_storage;
            slots[18] = render_layout::heap_slots::rt_reflection_denoised_storage;
            slots[19] = render_layout::heap_slots::rt_reflection_reprojected_storage;
            slots[20] = render_layout::heap_slots::rt_reflection_average_storage;
            slots[21] = render_layout::heap_slots::rt_reflection_moments_storage;
            slots[22] = render_layout::heap_slots::rt_reflection_moments_prefiltered_storage;
            slots[23] = render_layout::heap_slots::rt_reflection_moments_history_storage;
            slots[24] = render_layout::heap_slots::rt_reflection_surface_history_storage;
            slots[25] = render_layout::heap_slots::rt_reflection_depth_history_storage;
            slots[26] = render_layout::heap_slots::rt_reflection_average_history_storage;
            slots[27] = render_layout::heap_slots::rt_reflection_prefiltered_storage;
            slots[28] = render_layout::heap_slots::rt_reflection_denoised_history_storage;
            slots[29] = render_layout::heap_slots::rt_reflection_surface_current_storage;
            slots[30] = render_layout::heap_slots::rt_reflection_depth_current_storage;
            return slots;
        }();
        static deren::utility::vessel::array<render_resource::instances::request, resource_count>
        descriptions(render_resource::instances::resource_context const& context) {
            namespace managed = render_resource::instances;
            namespace rhi = deren::promise::rhi;
            deren::utility::vessel::array<managed::request, resource_count> values;
            constexpr deren::utility::vessel::array formats{
                render_layout::hdr_format,
                render_layout::gbuffer_formats[0],
                render_layout::gbuffer_formats[1],
                render_layout::gbuffer_formats[2],
                render_layout::gbuffer_velocity_format,
                render_layout::hdr_format,
                rhi::image_format::depth,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                rhi::image_format::r16_sfloat,
                render_layout::visibility_format,
                rhi::image_format::r32_uint,
                rhi::image_format::r32_uint,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                rhi::image_format::r16g16_sfloat,
                rhi::image_format::r16g16_sfloat,
                rhi::image_format::r16g16_sfloat,
                render_layout::hdr_format,
                rhi::image_format::r32_uint,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                render_layout::hdr_format,
                rhi::image_format::r32_uint,
            };
            for (std::size_t i = 0; i < values.size(); ++i) {
                auto& value = values[i];
                value.id = ids[i];
                value.life = i == 7 ? managed::lifetime::history : managed::lifetime::output_size;
                value.scope = (i == 13 || i >= 17) ? render_resource::resource_scope::per_frame_slot
                                                   : render_resource::resource_scope::per_swapchain_image;
                value.image.extent = context.render_extent;
                if (i >= 9 && i <= 12) {
                    value.image.extent.width = std::max(1u, context.render_extent.width >> (i - 8));
                    value.image.extent.height = std::max(1u, context.render_extent.height >> (i - 8));
                }
                if (i == 20 || i == 26) {
                    // the denoiser's average radiance is a 1/8-resolution image, sampled bilinearly by the stages
                    value.image.extent.width = std::max(1u, (context.render_extent.width + 7u) >> 3);
                    value.image.extent.height = std::max(1u, (context.render_extent.height + 7u) >> 3);
                }
                value.image.format = formats[i];
                value.image.flags =
                    rhi::to_bits(rhi::image_flag::sampled) |
                    rhi::to_bits(i == 6 ? rhi::image_flag::depth_attachment : rhi::image_flag::color_attachment);
                // THE DEPTH-PROBE CAPTURE reads it back (visibility-buffer root-cause measurement: the shared G-buffer
                // depth is copied to host memory on the screenshot frame, see runtime.post_graph.cpp / runtime.readback.cppm).
                // THE TARGETS THE VISIBILITY RESOLVE WRITES AS STORAGE IMAGES (v0.4b): a compute stage cannot use a
                // colour attachment, so these families are created with STORAGE usage as well. Family 0 is included
                // because the scene colour target ALTERNATES between family 5 (the TAA working image) and family 0
                // (the HDR image) - see `runtime::resolve_pass`, which publishes the storage descriptors per frame
                // and knows which one this frame's scene colour is.
                if (i <= 5) {
                    value.image.flags |= rhi::to_bits(rhi::image_flag::storage);
                }
                if (i == 7) {
                    value.image.flags =
                        rhi::to_bits(rhi::image_flag::sampled) | rhi::to_bits(rhi::image_flag::transfer_destination);
                }
                if (i == 13 || i >= 17) {
                    value.image.flags = rhi::to_bits(rhi::image_flag::sampled) | rhi::to_bits(rhi::image_flag::storage);
                }
                if (i >= 15 && i <= 16) {
                    value.image.flags = rhi::to_bits(rhi::image_flag::sampled) | rhi::to_bits(rhi::image_flag::storage) |
                                        rhi::to_bits(rhi::image_flag::transfer_source);
                }
                if (i == 0) {
                    value.image.flags |= rhi::to_bits(rhi::image_flag::transfer_source);
                }
                if (i == 6) {
                    value.image.flags |= rhi::to_bits(rhi::image_flag::transfer_source);
                }
                value.image.debug_name = "managed output target";
            }
            return values;
        }
        // ================================================================================================
        // THE SOFTWARE RASTER'S SURFACE (M4 Task 2; spec §3.2/§4.2/§6.2)
        //
        // WHY THESE FAMILIES ARE OPTIONAL: their ids are visible to the common resource table, but the provider's
        // default selection leaves them out. Runtime enables them only for a software-raster frame, keeping OFF
        // frames allocation-free.
        // ================================================================================================
        /// how many IMAGES this surface declares (the CSR tile-list buffer below is an image-less buffer)
        static constexpr std::uint32_t software_resource_count = 2;
        /// one declaration per software image, so the tests compare DATA instead of re-deriving every field
        struct software_family {
            render_resource::resource_id id = render_resource::resource_id::none;
            std::uint32_t heap_slot = 0u;
            std::uint32_t storage_heap_slot = 0u;
            deren::promise::rhi::image_format format = deren::promise::rhi::image_format::unknown;
            deren::promise::rhi::image_flags flags = 0u;
            render_resource::resource_scope scope = render_resource::resource_scope::per_swapchain_image;
            render_resource::instances::lifetime life = render_resource::instances::lifetime::output_size;
            char const* debug_name = nullptr;
        };
        static constexpr deren::utility::vessel::array software_ids{
            render_resource::resource_id::software_depth,
            render_resource::resource_id::software_id,
        };
        static constexpr deren::utility::vessel::array software_heap_slots{
            render_layout::heap_slots::software_depth,
            render_layout::heap_slots::software_id,
        };
        static constexpr deren::utility::vessel::array software_storage_heap_slots{
            render_layout::heap_slots::software_depth_storage,
            render_layout::heap_slots::software_id_storage,
        };
        /**
         * @brief the two declarations: R32_UINT, frame-sized, sampled AND storage
         *
         * BOTH FLAGS BECAUSE BOTH USES: a compute stage writes them as STORAGE descriptors (no single heap descriptor
         * is both kinds - the same reason `rt_visibility_storage` exists), and the resolve (compute) and the merge
         * (fragment) sample them for the winner rule and for min(hw, sw). The depth image holds a float depth's BIT
         * PATTERN, so R32_UINT is what both the writer and the CPU reference agree on (spec §3.2).
         */
        static constexpr deren::utility::vessel::array<software_family, software_resource_count>
        software_resource_families() noexcept {
            constexpr deren::promise::rhi::image_flags flags =
                deren::promise::rhi::to_bits(deren::promise::rhi::image_flag::sampled) |
                deren::promise::rhi::to_bits(deren::promise::rhi::image_flag::storage) |
                deren::promise::rhi::to_bits(deren::promise::rhi::image_flag::transfer_source);
            return {
                {
                    {
                        .id = render_resource::resource_id::software_depth,
                        .heap_slot = render_layout::heap_slots::software_depth,
                        .storage_heap_slot = render_layout::heap_slots::software_depth_storage,
                        .format = deren::promise::rhi::image_format::r32_uint,
                        .flags = flags,
                        .scope = render_resource::resource_scope::per_swapchain_image,
                        .life = render_resource::instances::lifetime::output_size,
                        .debug_name = "software depth image",
                    },
                    {
                        .id = render_resource::resource_id::software_id,
                        .heap_slot = render_layout::heap_slots::software_id,
                        .storage_heap_slot = render_layout::heap_slots::software_id_storage,
                        .format = deren::promise::rhi::image_format::r32_uint,
                        .flags = flags,
                        .scope = render_resource::resource_scope::per_swapchain_image,
                        .life = render_resource::instances::lifetime::output_size,
                        .debug_name = "software id image",
                    },
                },
            };
        }
        /// THE TWO REQUESTS TASK 4 WILL HAND THE TABLE (one per swapchain image, at the frame's render extent). Kept
        /// beside the declaration so the request and the tested declaration cannot drift apart.
        static deren::utility::vessel::array<render_resource::instances::request, software_resource_count>
        software_descriptions(render_resource::instances::resource_context const& context) {
            namespace managed = render_resource::instances;
            constexpr auto families = software_resource_families();
            deren::utility::vessel::array<managed::request, software_resource_count> values;
            for (std::size_t i = 0; i < values.size(); ++i) {
                auto& value = values[i];
                value.id = families[i].id;
                value.life = families[i].life;
                value.scope = families[i].scope;
                value.image.extent = context.render_extent;
                value.image.format = families[i].format;
                value.image.flags = families[i].flags;
                value.image.debug_name = families[i].debug_name;
            }
            return values;
        }
        /**
         * @brief THE CSR TILE-LIST BUFFER (spec §3.4/§9 Q7): one host-written lane per frame slot
         *
         * Its size is the shared layout's answer for the render extent (header + counts + offsets + the GLOBAL entry
         * budget) times the renderer's frame count, so the one adjustable constant - `software_entry_budget` - moves the
         * buffer with it. It is NOT an image, so it is not part of `software_resource_count`.
         */
        static render_resource::instances::request
        software_tiles_description(render_resource::instances::resource_context const& context) {
            namespace managed = render_resource::instances;
            managed::request value;
            value.id = render_resource::resource_id::software_tiles;
            value.type = managed::kind::buffer;
            value.scope = render_resource::resource_scope::device_wide;
            value.life = managed::lifetime::frame_slot;
            value.buffer.size =
                static_cast<std::uint64_t>(context.frame_slots) *
                render_resource::software_tiles_buffer_bytes(context.render_extent.width, context.render_extent.height);
            value.buffer.usage = deren::promise::rhi::buffer_usage::storage_coherent;
            value.buffer.flags = deren::promise::rhi::to_bits(deren::promise::rhi::buffer_flag::device_address) |
                                 deren::promise::rhi::to_bits(deren::promise::rhi::buffer_flag::transfer_source);
            value.zero_on_create = true;
            return value;
        }
        void select_resources(deren::utility::vessel::array<bool, resource_count> const& selection) noexcept {
            required = selection;
            for (std::size_t i = 17; i < resource_count; ++i) {
                required[i] = true; // the reflection lane and its denoiser images are always allocated
            }
            software_resources_selected = selection[15] || selection[16];
        }
        void select_software_resources(bool const enabled) noexcept {
            required[15] = enabled;
            required[16] = enabled;
            software_resources_selected = enabled;
        }
        void describe_resources(render_resource::instances::resource_context const& context,
                                deren::utility::vessel::vector<render_resource::instances::request>& requests) const override {
            auto const values = descriptions(context);
            for (std::size_t i = 0; i < values.size(); ++i) {
                if (required[i]) {
                    requests.push_back(values[i]);
                }
            }
            if (software_resources_selected) {
                requests.push_back(software_tiles_description(context));
            }
        }
        void bind_resources(render_resource::instances::resource_snapshot const& snapshot) override {
            resource_view = snapshot;
        }
        render_resource::instances::resource_snapshot const& resources() const noexcept {
            return resource_view;
        }
        render_resource::pass_io const& io() const noexcept override {
            static constexpr render_resource::pass_io value{.name = "output_targets"};
            return value;
        }
        deren::engine::pass::behaviour const& behaviour() const noexcept override {
            static constexpr deren::engine::pass::behaviour value{.extent = extent_rule::none, .resync_viewport = false};
            return value;
        }
        std::string_view feature() const noexcept override {
            return {};
        }
        void create(pass_context const&) override {
        }
        void on_swapchain_recreated(pass_host const&) override {
        }
    };
} // namespace deren::engine::pass
