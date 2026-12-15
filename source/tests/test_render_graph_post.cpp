#include "vk_test.h"

#include <array>
#include <memory>
import deren.engine.render_graph.post;
import deren.engine.pass.post;
import deren.engine.pass.fxaa;
import deren.engine.pass.upscale;
import deren.engine.pass;
import deren.engine.runtime;
import deren.engine.scene_tree;
import deren.engine.pass.chain;
import deren.engine.pass.output_targets;
import deren.engine.pass.scene;
import deren.engine.render_resource;
#include "probe_backend.hpp"
namespace rg = deren::engine::render_graph;
namespace post = rg::post;
namespace rhi = deren::promise::rhi;
namespace pass = deren::engine::pass;
struct test_pipeline final : rhi::pipeline {
    static constexpr std::string_view tag = "post test";
    [[nodiscard]] std::string_view get_tag() const noexcept override {
        return tag;
    }
    test_pipeline() = default;
    void release() noexcept override {
    }
};
struct test_composite final : pass::frame_pass {
    test_pipeline pipeline;
    bool pipeline_available = true;
    bool ready() const noexcept override {
        return pipeline_available;
    }
    deren::engine::render_resource::pass_io const& io() const noexcept override {
        return deren::engine::render_resource::post_composite_io;
    }
    pass::behaviour const& behaviour() const noexcept override {
        static pass::behaviour value{};
        return value;
    }
    std::string_view feature() const noexcept override {
        return {};
    }
    void create(pass::pass_context const&) override {
    }
    void on_swapchain_recreated(pass::pass_host const&) override {
    }
    rhi::error record_content(pass::resolved_io const&) noexcept override {
        return rhi::error::ok;
    }
    pass::pipeline_ref named_pipeline(std::string_view name) const noexcept override {
        return name == "post_hdr" ? pass::pipeline_ref{.contract = const_cast<test_pipeline*>(&pipeline)}
                                  : pass::pipeline_ref{};
    }
};
struct test_deferred final : pass::frame_pass {
    test_pipeline pipeline;
    unsigned graph = 0;
    bool fail = false;
    deren::engine::render_resource::pass_io const& io() const noexcept override {
        return deren::engine::render_resource::deferred_io;
    }
    pass::behaviour const& behaviour() const noexcept override {
        static pass::behaviour value{};
        return value;
    }
    std::string_view feature() const noexcept override {
        return {};
    }
    void create(pass::pass_context const&) override {
    }
    void on_swapchain_recreated(pass::pass_host const&) override {
    }
    rhi::error record_content(pass::resolved_io const&) noexcept override {
        ++graph;
        return fail ? rhi::error::operation_failed : rhi::error::ok;
    }
    rhi::pipeline* pipeline_handle() const noexcept override {
        return const_cast<test_pipeline*>(&pipeline);
    }
};
int main() {
    for (bool producer : {false, true}) {
        rg::builder capture_graph;
        auto source = *capture_graph.import_texture({901, 1}, rg::initial_contents::undefined, "radiance source", {},
                                                    rg::resource_state{});
        auto target = *capture_graph.import_buffer({901, 2}, rg::initial_contents::undefined, "radiance staging", {128},
                                                   rg::resource_state{});
        if (producer) {
            CHECK(capture_graph.add_pass("opaque lighting",
                                         std::array<rg::resource_access, 1>{
                                             {{source,
                                               rg::content_access::discard_write,
                                               {},
                                               {rg::resource_usage::color_attachment, rg::pipeline_stage::color_output}}}}));
        }
        auto copied = rg::radiance_capture::append(capture_graph, source, target);
        CHECK(copied);
        if (producer) {
            CHECK(capture_graph.add_pass("later transparent",
                                         std::array<rg::resource_access, 1>{
                                             {{source,
                                               rg::content_access::preserve_write,
                                               {},
                                               {rg::resource_usage::color_attachment, rg::pipeline_stage::color_output}}}},
                                         {true}));
            CHECK(capture_graph.export_resource(source));
        }
        auto compiled = capture_graph.compile({true});
        CHECK(bool(compiled) == producer);
        if (compiled) {
            CHECK(compiled->execution_order.size() == 3);
            CHECK(compiled->execution_order[0] == 0 && compiled->execution_order[1] == 1 && compiled->execution_order[2] == 2);
            auto const* params = compiled->passes[1].parameters.get<rg::radiance_capture::parameters>();
            CHECK(compiled->passes[1].side_effect && params);
            CHECK(params && params->source.scope.usage == rg::resource_usage::transfer_source);
            CHECK(params && params->target.scope.usage == rg::resource_usage::transfer_destination);
        }
    }
    {
        rg::builder combined;
        post::inputs inputs{};
        inputs.hdr = *combined.import_texture({1, 1}, rg::initial_contents::undefined, "upstream", {}, rg::resource_state{});
        inputs.frame = *combined.import_texture({1, 2}, rg::initial_contents::undefined, "output", {}, rg::resource_state{});
        for (unsigned i = 0; i < 4; ++i) {
            inputs.bloom[i] =
                *combined.import_texture({1, 3 + i}, rg::initial_contents::undefined, "level", {}, rg::resource_state{});
        }
        CHECK(combined.add_pass("upstream", std::array<rg::resource_access, 1>{
                                                {{inputs.hdr,
                                                  rg::content_access::discard_write,
                                                  {},
                                                  {rg::resource_usage::color_attachment, rg::pipeline_stage::color_output}}}}));
        auto output = post::append(combined, inputs, {});
        CHECK(output && combined.export_resource(output->color));
        auto plan = combined.compile({true});
        CHECK(plan && plan->execution_order.size() == 6 && plan->outputs.size() == 1);
        CHECK(output && output->composite.index() == 5 && !output->resolve);
    }
    post::description desc{};
    desc.input = {1, 1};
    desc.output = {1, 2};
    desc.ldr = {1, 3};
    for (unsigned i = 0; i < 4; ++i) {
        desc.levels[i] = {1, 4 + i};
    }
    desc.lut = rg::resource_identity{1, 8};
    for (auto resolve : {post::resolve::none, post::resolve::fxaa, post::resolve::upscale}) {
        desc.resolution = resolve;
        for (bool bloom : {false, true}) {
            desc.bloom_enabled = bloom;
            auto graph = post::compile(desc);
            CHECK(graph);
            if (!graph) {
                continue;
            }
            CHECK(graph->execution_order.size() == (resolve == post::resolve::none ? 5 : 6));
            CHECK(graph->outputs.size() == 1);
            auto const* composite = graph->passes[4].parameters.get<post::composite_parameters>();
            CHECK(composite && composite->reads.size() == 6);
            for (unsigned i = 0; i < 4; ++i) {
                CHECK(bloom ? graph->passes[i].parameters.get<post::bloom_parameters>() != nullptr
                            : graph->passes[i].parameters.get<post::clear_parameters>() != nullptr);
            }
            CHECK(graph->barriers.back().after.layout != rg::resource_layout::present);
        }
    }
    desc.output = desc.levels[0];
    CHECK(!post::compile(desc));
    deren::engine::pass::post_composite_pass composite;
    deren::engine::pass::fxaa_pass fxaa;
    deren::engine::pass::upscale_pass upscale;
    // THE RESOLVE'S FILTER IS A STARTUP VALUE THE APP HANDS OVER ([render] upscale). It is pinned here
    // because the app's own mapping is a one-line translation of a spelling into this enum, and the
    // property that must not drift is the pass holding - and reporting - what it was told.
    CHECK(upscale.filter() == deren::engine::pass::upscale_filter::easu); // the shipped default
    upscale.set_filter(deren::engine::pass::upscale_filter::linear);
    CHECK(upscale.filter() == deren::engine::pass::upscale_filter::linear);
    upscale.set_filter(deren::engine::pass::upscale_filter::easu);
    CHECK(upscale.filter() == deren::engine::pass::upscale_filter::easu);
    CHECK(composite.record_content({}) == rhi::error::invalid_argument);
    CHECK(fxaa.record_content({}) == rhi::error::invalid_argument);
    CHECK(upscale.record_content({}) == rhi::error::invalid_argument);
    for (bool present : {false, true}) {
        auto finish = post::compile_finish({1, 2}, present);
        CHECK(finish && finish->barriers.size() == 1);
        if (finish) {
            auto const& state = finish->barriers[0].after;
            CHECK(state.layout == (present ? rg::resource_layout::present : rg::resource_layout::shader_read_only));
            if (present) {
                CHECK(state.stages == rg::pipeline_stage::none && state.access == rg::memory_access::none);
            }
        }
    }
    // ---- THE RUNTIME'S FRAME STATUS ON THE ONE PATH: an ELIGIBLE frame records through the graph and proceeds; an
    //      INELIGIBLE one (active overlay with no pass, no G-buffer pipeline, empty scene frame) records NOTHING and
    //      FAILS. The failure status is the contract the legacy-tail removal left behind, and it is what the
    //      independent review caught missing: returning false without a status meant `end_recording` went on to
    //      transition the swapchain from undefined and present it as `proceed` (an undefined frame).
    for (unsigned mode = 0; mode < 6; ++mode) {
        rhi::create_info options{};
        options.window_width = options.window_height = 16;
        auto core = deren::vk_test::probe_make_core(options, rhi::abi_version, true);
        deren::vk_test::probe_graphics_enabled(*core, true);
        deren::engine::scene_tree::scene scene;
        pass::pass_chain chain;
        chain.emplace<pass::output_targets_pass>();
        auto& scene_pass = chain.emplace<pass::scene_pass>();
        auto& deferred = chain.emplace<test_deferred>();
        deferred.fail = mode == 3;
        chain.emplace<test_composite>();
        for (unsigned i = 0; i < 4; ++i) {
            chain.emplace<pass::post_bloom_pass>(i);
        }
        deren::engine::runtime runtime{core, options};
        CHECK(!runtime.acquire_radiance_image());
        CHECK(runtime.overlay_draw().valid());
        CHECK(runtime.overlay_draw().has_recording && !runtime.overlay_draw().has_recording(runtime.overlay_draw().parent));
        runtime.set_scene(scene);
        deren::engine::runtime::chain_wiring wiring{};
        struct context {
            unsigned mode;
            pass::scene_pass* scene;
        } context{mode, &scene_pass};
        wiring.parent = &context;
        wiring.feature_active = [](void* parent, deren::engine::runtime::feature_facts const& facts, std::string_view name) {
            auto mode = static_cast<struct context*>(parent)->mode;
            return (name == "scene" && facts.gbuffer_pipeline) || (name == "bloom" && facts.bloom) ||
                   (name == "toon_screen_rim" && mode == 1) || (name == "goo_rim" && mode == 2);
        };
        wiring.prepare = [](void* parent, deren::engine::runtime::frame_services const& services, std::string_view stage) {
            if (stage == "scene") {
                auto* context = static_cast<struct context*>(parent);
                context->scene->set_frame(context->mode == 5 ? pass::scene_frame{}
                                                             : services.make_scene_frame(services.parent));
            }
        };
        runtime.set_pass_chain(chain, wiring);
        std::array<uint8_t, 4> shader{3, 2, 35, 7};
        CHECK(runtime.make_gbuffer_pipeline(shader, shader));
        CHECK(runtime.pace_and_acquire() == deren::engine::frame_status::proceed);
        CHECK(runtime.begin_recording() == deren::engine::frame_status::proceed);
        auto before_render = deren::vk_test::probe_rendering_count(*core);
        runtime.prepare_scene_recording();
        auto const recorded = runtime.record_graph();
        // mode 1 activates an overlay feature with no pass: the graph is refused before anything records.
        if (mode == 1) {
            CHECK(deren::vk_test::probe_rendering_count(*core) == before_render);
        }
        if (mode == 4) {
            deren::vk_test::probe_scoped_validation_failure(*core, 0);
        }
        auto const end = runtime.end_recording();
        if (mode == 4) {
            // The validation failure is scoped to the END of the command buffer: the graph itself records,
            // and the frame fails when finalization submits the invalid command stream.
            CHECK(recorded == deren::engine::frame_status::proceed);
            CHECK(end == deren::engine::frame_status::end_recording_failed);
            CHECK(runtime.submit_and_present() == deren::engine::frame_status::submit_failed);
            CHECK(deferred.graph == 1U);
        } else if (mode != 0 && mode != 2) {
            CHECK(recorded == deren::engine::frame_status::recording_failed);
            CHECK(end == deren::engine::frame_status::recording_failed);
            CHECK(runtime.submit_and_present() == deren::engine::frame_status::submit_failed);
            CHECK(deferred.graph == (mode == 3 ? 1U : 0U));
        } else {
            CHECK(recorded == deren::engine::frame_status::proceed);
            CHECK(end == deren::engine::frame_status::proceed);
            CHECK(runtime.submit_and_present() == deren::engine::frame_status::proceed);
            CHECK(deferred.graph == 1);
            CHECK(deren::vk_test::probe_rendering_count(*core) > before_render);
        }
    }
    {
        // NO G-BUFFER PIPELINE AT ALL: there is nothing to record, and the frame is DEFINED rather than failed or
        // presented undefined - the cleared background is the frame's content (the review's MAJOR 1 scenario).
        rhi::create_info options{};
        options.window_width = options.window_height = 16;
        auto core = deren::vk_test::probe_make_core(options, rhi::abi_version, true);
        deren::vk_test::probe_graphics_enabled(*core, true);
        deren::engine::scene_tree::scene scene;
        pass::pass_chain chain;
        chain.emplace<pass::output_targets_pass>();
        chain.emplace<test_composite>();
        deren::engine::runtime runtime{core, options};
        CHECK(runtime.overlay_draw().valid());
        CHECK(runtime.overlay_draw().has_recording && !runtime.overlay_draw().has_recording(runtime.overlay_draw().parent));
        runtime.set_scene(scene);
        runtime.set_pass_chain(chain, {});
        CHECK(runtime.pace_and_acquire() == deren::engine::frame_status::proceed);
        CHECK(runtime.begin_recording() == deren::engine::frame_status::proceed);
        // end_recording() is finalization only: closing before the graph has been recorded is refused.
        CHECK(runtime.end_recording() == deren::engine::frame_status::recording_failed);
        runtime.prepare_scene_recording();
        CHECK(runtime.record_graph() == deren::engine::frame_status::proceed);
        CHECK(runtime.end_recording() == deren::engine::frame_status::proceed);
        CHECK(runtime.submit_and_present() == deren::engine::frame_status::proceed);
    }

    return deren::vk_test::finish("test_render_graph_post");
}
