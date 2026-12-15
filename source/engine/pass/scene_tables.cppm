/**
 * @file source/engine/pass/scene_tables.cppm
 * @brief Shared scene tables and packed mesh command/culling storage, declared by the passchain.
 */
module;

#include <glm/glm.hpp>
export module deren.engine.pass.scene_tables;
export import deren.vstd;
export import deren.utility.shared;
import deren.engine.pass;
import deren.engine.render_resource;
import deren.engine.primitive;
import deren.engine.meshlet;
import deren.engine.visibility;
import deren.engine.subtilis.cut;
import deren.engine.render_layout;
import deren.promise.rhi;
export namespace deren::engine::pass {
    class scene_tables_pass final : public frame_pass {
        deren::utility::vessel::array<bool, 11> required{true, true, true, true, true, true, true, true, true, true, true};
        render_resource::instances::resource_snapshot resource_view;

    public:
        static constexpr std::size_t resource_count = 11;
        static constexpr deren::utility::vessel::array ids{
            render_resource::resource_id::material_table,         render_resource::resource_id::instance_table,
            render_resource::resource_id::toon_colour_table,      render_resource::resource_id::toon_lane_table,
            render_resource::resource_id::toon_rig_table,         render_resource::resource_id::meshlet_table,
            render_resource::resource_id::mesh_indirect_commands, render_resource::resource_id::meshlet_statistics,
            render_resource::resource_id::meshlet_culled_table,   render_resource::resource_id::visibility_items,
            render_resource::resource_id::subtilis_cut_items,
        };
        static constexpr deren::utility::vessel::array heap_slots{
            render_layout::heap_slots::materials,
            render_layout::heap_slots::instance_transforms,
            render_layout::heap_slots::toon_colours,
            render_layout::heap_slots::toon_lanes,
            render_layout::heap_slots::toon_rig,
            render_layout::heap_slots::meshlets,
            0u,
            render_layout::heap_slots::meshlet_stats,
            render_layout::heap_slots::meshlet_culled,
            render_layout::heap_slots::visibility_items,
            0u,
        };
        static deren::utility::vessel::array<render_resource::instances::request, resource_count>
        descriptions(render_resource::instances::resource_context const& context) {
            namespace managed = render_resource::instances;
            namespace rhi = deren::promise::rhi;
            deren::utility::vessel::array<std::uint64_t, resource_count> const sizes{
                static_cast<std::uint64_t>(material_capacity) * sizeof(material_record),
                static_cast<std::uint64_t>(instance_capacity) * sizeof(glm::mat4),
                static_cast<std::uint64_t>(material_capacity) * static_cast<std::uint64_t>(toon_colour_lane::count) *
                    sizeof(glm::vec4),
                static_cast<std::uint64_t>(material_capacity) * toon_lane_blocks * sizeof(glm::uvec4),
                sizeof(toon_rig),
                static_cast<std::uint64_t>(meshlet_capacity) * sizeof(meshlet),
                static_cast<std::uint64_t>(context.frame_slots) * 4u * meshlet_capacity * rhi::mesh_task_command_size,
                static_cast<std::uint64_t>(context.frame_slots) * 16u * sizeof(std::uint32_t),
                static_cast<std::uint64_t>(context.frame_slots) * meshlet_capacity * sizeof(meshlet),
                static_cast<std::uint64_t>(context.frame_slots) * deren::engine::visibility::id_item_capacity *
                    sizeof(deren::engine::visibility::draw_item),
                static_cast<std::uint64_t>(context.frame_slots) * deren::engine::subtilis::cut_frame_bytes(),
            };
            deren::utility::vessel::array<managed::request, resource_count> values;
            for (std::size_t i = 0; i < values.size(); ++i) {
                auto& value = values[i];
                value.id = ids[i];
                value.type = managed::kind::buffer;
                value.scope = render_resource::resource_scope::device_wide;
                value.life = i < 6 ? managed::lifetime::scene : managed::lifetime::frame_slot;
                value.buffer.size = sizes[i];
                value.buffer.usage = rhi::buffer_usage::storage_coherent;
                value.buffer.flags = rhi::to_bits(rhi::buffer_flag::device_address) |
                                     ((i == 6 || i == 10) ? rhi::to_bits(rhi::buffer_flag::storage) : 0u) |
                                     (i == 6 ? rhi::to_bits(rhi::buffer_flag::indirect) : 0u);
                value.zero_on_create = true;
            }
            return values;
        }
        void select_resources(deren::utility::vessel::array<bool, resource_count> const& selected) noexcept {
            required = selected;
        }
        void describe_resources(render_resource::instances::resource_context const& context,
                                deren::utility::vessel::vector<render_resource::instances::request>& requests) const override {
            auto const values = descriptions(context);
            for (std::size_t i = 0; i < values.size(); ++i) {
                if (required[i]) {
                    requests.push_back(values[i]);
                }
            }
        }
        void bind_resources(render_resource::instances::resource_snapshot const& snapshot) override {
            resource_view = snapshot;
        }
        render_resource::instances::resource_snapshot const& resources() const noexcept {
            return resource_view;
        }
        render_resource::pass_io const& io() const noexcept override {
            static constexpr render_resource::pass_io value{.name = "scene_tables"};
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
