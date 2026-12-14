// The application renderer's implementation: the two callbacks the runtime asks for, and nothing else. Every branch below is a
// STAGE of this application's frame - the same names the runtime's frame loop uses for its stage structs - and what
// it does is hand that stage's passes the frames only the runtime can build (its recording machinery, and the
// leaf lists/camera it keeps). The per-stage ORDERING RULES that used to run here are the composed graph's now: it
// declares those image hand-offs, so this preamble no longer touches an image.

module;

#include <glm/glm.hpp>
// NO VULKAN HEADER: this demo hands passes their frames and runs the frame's ordering rules - every value it
// touches is the contract's or the renderer's.

module deren.app.renderer;

import deren.vstd;
import deren.utility;
import deren.engine.pass.visibility_raster;  // the visibility buffer's raster pass
import deren.engine.pass.visibility_resolve; // ... and its consumer, the compute resolve
import deren.engine.pass.reflection_denoise; // AMD's reflection denoiser stages

namespace deren::app {

    using deren::engine::runtime;
    namespace pass = deren::engine::pass;

    std::size_t app_renderer::attach(runtime& self) noexcept {
        this->runtime_handle = &self;
        // ---- THE CHAIN, CONSTRUCTED HERE ----
        // The same passes the renderer used to construct for itself, in the order their create step must run in (the
        // chain's order IS that order). THE G-BUFFER DEBUG VIEW COMES FIRST, which used to be a CREATE-ORDER
        // constraint - the passes that read the G-buffer asked the declaration for the G-buffer set's layout while they
        // were being created. That is gone with the layouts: a pass builds only its pipeline now.
        this->chain.emplace<pass::scene_constants_pass>();
        this->chain.emplace<pass::scene_deformation_pass>();
        this->chain.emplace<pass::scene_tables_pass>();
        this->chain.emplace<pass::output_targets_pass>();
        this->chain.emplace<pass::gbuffer_debug_pass>();
        this->chain.emplace<pass::shadow_pass>();
        this->chain.emplace<pass::visibility_raster_pass>();
        // ... and the raster lane's DECLARED CONSUMER: the compute resolve that rebuilds the five G-buffer targets
        // from the ids (v0.4c). It is in the chain only so its pipeline is built at startup; whether a frame records
        // it is the graph lane's decision (and the frame's fallback), exactly like the raster pass above.
        this->chain.emplace<pass::visibility_resolve_pass>();
        this->chain.emplace<pass::scene_pass>();
        this->chain.emplace<pass::transparent_pass>();
        // ... AND THE GAUSSIAN SPLAT CLOUD, whose create step only builds its pipeline (it takes no descriptor
        // separate family): it records between the lighting stage and the blended geometry, and draws nothing
        // at all until the app hands the runtime a cloud to draw.
        this->chain.emplace<pass::gaussian_splatting_pass>();
        // ... and the toon character stage, right after the blended geometry: it re-shades the OPAQUE leaves
        // over the lit frame, at depth-EQUAL, so it must come after the lighting stage that produced what it
        // overwrites and after the blends that composite over the same pixels.
        this->chain.emplace<pass::character_forward_pass>();
        // ... and the toon stage's SECOND rim: a fullscreen additive contour from the depth, right after the
        // surface it outlines and before the resolve, so the anti-aliasing sees it in the frame it belongs to.
        this->chain.emplace<pass::toon_screen_rim_pass>();
        // ... and the GAME chain's depth rim, in the same place of the chain's order: the article's contour above is
        // silenced while the game-shader model draws, so this is the contour that runs instead. They are alternatives
        // at run time (see runtime.post_graph.cpp's lane gate), so their chain order only matters on a frame neither
        // records, where it does not.
        this->chain.emplace<pass::game_toon_depth_rim_pass>();
        // ... and the REWRITTEN chain's rim, in the SAME slot of the chain's order (right after the surface stage
        // it outlines, before the resolve) - the two are alternatives at run time, and their order only matters on
        // a frame neither records, where it does not.
        this->chain.emplace<pass::taa_pass>();
        this->chain.emplace<pass::rt_shadow_pass>();
        this->chain.emplace<pass::rt_reflection_pass>();
        this->chain.emplace<pass::reflection_denoise_pass>(pass::reflection_denoise_stage::reproject);
        this->chain.emplace<pass::reflection_denoise_pass>(pass::reflection_denoise_stage::prefilter);
        this->chain.emplace<pass::reflection_denoise_pass>(pass::reflection_denoise_stage::resolve);
        this->chain.emplace<pass::reflection_denoise_pass>(pass::reflection_denoise_stage::copy_history);
        this->chain.emplace<pass::cluster_pass>();
        this->chain.emplace<pass::deferred_pass>();
        this->chain.emplace<pass::post_composite_pass>();
        // ... the bloom chain: FOUR instances of ONE class, one per level. The LEVEL is what differs - the target it
        // writes, the transition it declares, its extent and the `mode` lane of its push block - and the order IS
        // the chain: each level reads the one before it.
        this->chain.emplace<pass::post_bloom_pass>(0u);
        this->chain.emplace<pass::post_bloom_pass>(1u);
        this->chain.emplace<pass::post_bloom_pass>(2u);
        this->chain.emplace<pass::post_bloom_pass>(3u);
        this->chain.emplace<pass::fxaa_pass>();
        // ... and the RESOLVE, after it: the render chain's display-referred image onto the presented swapchain.
        // It is the frame's LAST writer on the frames the chain runs below the output size, and it is mutually
        // exclusive with the FXAA pass above (see runtime::post_fxaa_active), so the two are alternatives in the
        // frame loop rather than a stack.
        this->chain.emplace<pass::upscale_pass>();
        this->passes = &this->chain;
        // LOOKED UP BY THE NAME THE DECLARATION CARRIES, which is the only key a chain gives: a cast is what turns
        // the declaration's handle into the type whose frame it wants. A pass this build does not have (its
        // declaration missing, or a variant of this app) stays null and is simply never fed.
        this->cluster = this->find<pass::cluster_pass>("cluster");
        this->shadow = this->find<pass::shadow_pass>("shadow");
        this->scene = this->find<pass::scene_pass>("scene");
        this->transparent = this->find<pass::transparent_pass>("transparent");
        this->gaussian = this->find<pass::gaussian_splatting_pass>("gaussian");
        this->character_forward = this->find<pass::character_forward_pass>("character_forward");
        this->toon_screen_rim = this->find<pass::toon_screen_rim_pass>("toon_screen_rim");
        this->game_toon_depth_rim = this->find<pass::game_toon_depth_rim_pass>("game_toon_depth_rim");
        this->rt_shadow = this->find<pass::rt_shadow_pass>("rt_shadow");
        this->rt_reflection = this->find<pass::rt_reflection_pass>("rt_reflection");
        this->deferred = this->find<pass::deferred_pass>("deferred");
        this->taa = this->find<pass::taa_pass>("taa");
        this->gbuffer_debug_pass = this->find<pass::gbuffer_debug_pass>("gbuffer-debug");
        this->composite = this->find<pass::post_composite_pass>("post_composite");
        this->fxaa = this->find<pass::fxaa_pass>("fxaa");
        this->upscale = this->find<pass::upscale_pass>("upscale");

        std::size_t found = 0;
        found += this->cluster != nullptr ? 1u : 0u;
        found += this->shadow != nullptr ? 1u : 0u;
        found += this->scene != nullptr ? 1u : 0u;
        found += this->transparent != nullptr ? 1u : 0u;
        found += this->gaussian != nullptr ? 1u : 0u;
        found += this->character_forward != nullptr ? 1u : 0u;
        found += this->rt_shadow != nullptr ? 1u : 0u;
        found += this->rt_reflection != nullptr ? 1u : 0u;
        found += this->deferred != nullptr ? 1u : 0u;
        found += this->taa != nullptr ? 1u : 0u;
        found += this->gbuffer_debug_pass != nullptr ? 1u : 0u;
        found += this->composite != nullptr ? 1u : 0u;
        found += this->fxaa != nullptr ? 1u : 0u;
        if (found != 17) {
            // NOT a fatal error: this demo is one application's chain, and a build of it that lacks a pass (a
            // shader that did not compile is the usual reason - that pass's create step says why) renders
            // without it. Saying so once at startup is what keeps "the pass did not run" from looking like a
            // rendering bug. NO FORMAT ARGUMENT, and that is not a style choice: `deren::utility::log` with one crashes
            // THIS translation unit's code generation (clang 22.1.8, `EmitBuiltinNewDeleteCall` - a toolchain bug
            // this branch has seen twice).
            deren::utility::log(
                "app_renderer: a pass this demo wires is missing from the chain - it is not fed a frame and will not record");
        }
        // ---- AND HAND IT OVER ----
        // `set_pass_chain` binds this chain into the runtime's frame structure (the stage sequence, the marks,
        // the renderer's work between the stages) and takes this demo's wiring for everything the runtime does not
        // know about those passes: their frames, the stage preambles, the results, the feature table.
        self.set_pass_chain(this->chain, this->wiring());
        // ---- THE TWO HOOKS THE PASSES CARRY, INSTALLED ONCE ----
        // NEITHER IS A PER-FRAME VALUE, which is why neither belongs in a frame any more: the overlay's draw is a
        // property of this renderer and of WHICH pass is the frame's last writer (the composite and the FXAA pass
        // both take it, and each frame's decision says which of them uses it), and the reflection's recording
        // is this application's second signal through the temporal pass's one pipeline. `attach` is where both are
        // known, so they are set here and the frame loop never writes into a pass's frame again.
        if (this->composite != nullptr) {
            this->composite->set_overlay(self.overlay_draw());
        }
        if (this->fxaa != nullptr) {
            this->fxaa->set_overlay(self.overlay_draw());
        }
        // ... and the resolve takes it too: on a frame the render chain is smaller than the output, THIS is the
        // frame's last writer, so the overlay has to be drawn inside its instance (at the OUTPUT extent - the
        // other reason it belongs here and not in the composite, whose instance covers the render extent).
        if (this->upscale != nullptr) {
            this->upscale->set_overlay(self.overlay_draw());
        }
        return found;
    }

    void app_renderer::prepare(void* const parent, runtime::frame_services const& services, std::string_view const stage) {
        app_renderer& self = *static_cast<app_renderer*>(parent);
        // THE FLAT RENDER MODE is the one fact the renderer's policy reads about a pass it no longer keeps: a
        // screen-space effect is pointless on such a frame. Published per stage because it is one bool the app
        // can flip between frames.
        if (self.runtime_handle != nullptr && self.deferred != nullptr) {
            self.runtime_handle->set_scene_unlit(self.deferred->unlit());
        }
        // THE FRAMES ONLY THE RUNTIME CAN BUILD are handed over here (see frame_services): the scene, shadow and
        // transparent frames carry the runtime's recording machinery (per-slot secondaries, per-cascade
        // secondaries, the draw-state factory), and the gaussian and character frames carry the leaf lists and the
        // camera the runtime keeps. The ORDERING RULES those stages used to run in this preamble - whose first
        // sample publishes an image - are the composed graph's now (it declares the hand-offs), so nothing here
        // touches an image. Every other frame is the pass's (see frame_pass::prepare_frame).
        if (stage == "shadow") {
            if (self.shadow != nullptr) {
                self.shadow->set_frame(services.make_shadow_frame(services.parent));
            }
        } else if (stage == "scene") {
            if (self.scene != nullptr) {
                self.scene->set_frame(services.make_scene_frame(services.parent));
            }
        } else if (stage == "transparent") {
            if (self.transparent != nullptr) {
                self.transparent->set_frame(services.make_transparent_frame(services.parent));
            }
        } else if (stage == "gaussian") {
            if (self.gaussian != nullptr) {
                if (services.gaussian_timing) {
                    self.gaussian->set_timing(services.gaussian_timing(services.parent));
                }
                auto gpu = services.make_gaussian_gpu_frame
                               ? services.make_gaussian_gpu_frame(services.parent, self.gaussian->gpu_ready())
                               : nullptr;
                if (gpu) {
                    self.gaussian->set_gpu_frame(std::move(gpu));
                } else {
                    self.gaussian->set_frame(services.make_gaussian_frame(services.parent));
                }
            }
        } else if (stage == "character_forward") {
            if (self.character_forward != nullptr) {
                self.character_forward->set_frame(services.make_character_forward_frame(services.parent));
            }
        }
    }

    void app_renderer::collect(void* const parent, std::string_view const stage, runtime::frame_results& out) {
        app_renderer& self = *static_cast<app_renderer*>(parent);
        if (stage == "gaussian") {
            out.gaussian_record_error = self.gaussian ? self.gaussian->last_error() : deren::promise::rhi::error::ok;
            return;
        }
        if (stage == "taa") {
            // The camera UBO's `prev_view_proj` is only advanced when the resolve actually wrote a history: a
            // resolve that bailed out (no descriptor set) must not take one.
            out.taa_wrote_history = self.taa != nullptr && self.taa->wrote_history();
        }
    }

    // =================================================================================================
    // THE APP'S KNOBS: the flag half goes to the runtime (its policy), the value half to the pass
    // =================================================================================================
    // The CLAMPS travel with the values (they are the same fact), which is why the argument for each of them now
    // lives in the pass that creates it rather than in the setter below.

    void app_renderer::reset_temporal_history() noexcept {
        if (this->taa) {
            this->taa->reset_history();
        }
    }

    void app_renderer::set_taa(bool const enabled, float const blend_static, float const blend_min) noexcept {
        bool const turned_on = this->runtime_handle != nullptr && this->runtime_handle->set_taa_enabled(enabled);
        if (this->taa == nullptr) {
            return;
        }
        this->taa->set_blend(blend_static, blend_min);
        if (turned_on) {
            // THE PASS's HALF OF THE OFF -> ON EDGE: whether each image's history has anything is the pass's
            // state, and the renderer's half (the matrix history and the jitter index) is what its setter just reset.
            this->taa->reset_history();
        }
    }

    void app_renderer::set_gbuffer_channel(std::int32_t const channel) noexcept {
        if (this->gbuffer_debug_pass != nullptr) {
            this->gbuffer_debug_pass->set_channel(channel);
        }
    }

    void app_renderer::set_radiance_capture(bool enabled) noexcept {
        if (this->deferred) {
            this->deferred->set_radiance_capture(enabled);
        }
    }

    void app_renderer::set_unlit(bool const unlit) noexcept {
        if (this->deferred != nullptr) {
            this->deferred->set_unlit(unlit);
        }
        // ... and the renderer's policy reads it (see set_scene_unlit): publish it here as well as per stage, so
        // a toggle that arrives between two frames is not one frame late.
        if (this->runtime_handle != nullptr) {
            this->runtime_handle->set_scene_unlit(unlit);
        }
    }

    void app_renderer::set_upscale_filter(std::string_view const name) noexcept {
        // ONE MAPPING from the config's spelling to the pass's filter, here and nowhere else. EASU is the
        // fallback for an empty or unrecognised value, and the unrecognised case is LOGGED rather than silently
        // absorbed: a config key that appears to select a filter while the frame is produced by another one is
        // exactly the kind of dead setting this repository deletes instead of documenting.
        pass::upscale_filter filter = pass::upscale_filter::easu;
        if (name == "linear") {
            filter = pass::upscale_filter::linear;
        } else if (!name.empty() && name != "easu") {
            deren::utility::log(
                "app_renderer: [render] upscale = \"{}\" is not a filter this renderer has (linear, easu); using easu", name);
        }
        if (this->upscale != nullptr) {
            this->upscale->set_filter(filter);
        }
    }

    void app_renderer::set_ssao(bool const enabled, float const radius, float const intensity,
                                std::uint32_t const samples) noexcept {
        // CPU-side only (the same rule as the other render-mode knobs): the values are pushed with the lighting stage
        // each frame, so they are safe to change mid-run. THE VALUES AND THEIR CLAMPS ARE THE PASS'S (see
        // deferred_pass::set_ssao); the diagnostic below is about the SESSION rather than about the pass, which is
        // why it asks the runtime's registry and reports through the runtime's once-per-session logger.
        if (this->deferred != nullptr) {
            this->deferred->set_ssao(enabled, radius, intensity, samples);
        }
        if (enabled && this->runtime_handle != nullptr && !this->runtime_handle->feature_active("deferred")) {
            this->runtime_handle->warn_missing_feature(
                "ssao",
                "screen-space AO has no effect: the G-buffer pass or its lighting stage was not created (see the startup log)");
        }
    }

    // =================================================================================================
    // THE FEATURE TABLE (moved out of runtime::active_features / feature_active / feature_available)
    // =================================================================================================
    // Every substitution below is the same one: `this-><runtime member>` became a FIELD of the facts the runtime
    // hands over, and `this->pass_ready("name")` became a question to the typed reference this demo found - so the
    // composition is unchanged and the two inputs it is made of now sit alone sides of the seam.

    bool app_renderer::feature_active(void* const parent, runtime::feature_facts const& facts, std::string_view const name) {
        app_renderer& self = *static_cast<app_renderer*>(parent);
        // the composed answers, each read by more than one branch below
        bool const gbuffer_debug = facts.gbuffer_debug && facts.gbuffer_pipeline && self.gbuffer_debug_pass != nullptr &&
                                   self.gbuffer_debug_pass->ready();
        bool const shaded_scene =
            !gbuffer_debug && self.deferred != nullptr && self.deferred->ready() && facts.gbuffer_pipeline;
        // THE FLAT RENDER FLAG AND THE SSAO SWITCH LIVE IN THE LIGHTING PASS (they are its parameters), so the table
        // ASKS it - the same shape the other "ask the pass" answers below use. One copy of each
        // value, and the pass that pushes them is the one that creates them.
        bool const unlit = self.deferred != nullptr && self.deferred->unlit();
        bool const character_shading =
            facts.character_forward_pending && self.character_forward != nullptr && self.character_forward->ready();

        // THE TWO GATES THAT USED TO BE THE FIRST LINE OF A RESOLVER. Both passes were "always active" before S3,
        // with the renderer's resolver returning false to skip them; the skip is the same, but the question now has
        // one name and one answer. What is NOT in these answers is the OTHER half of those old gates - whether this
        // frame's target generation exists: that is what the resource table already says, so a frame whose images
        // are not there fails the pass's resolution. Two mechanisms, two questions.
        if (name == "scene") {
            return facts.gbuffer_pass;
        }
        if (name == "transparent") {
            return facts.transparent_pending;
        }
        if (name == "gaussian") {
            // THE SPLAT STAGE'S GATE, and it is deliberately the pass being ready AND a cloud being set: without
            // a cloud the stage would resolve its targets and record nothing, and the frozen capture scenarios
            // must not see even that. The asset half is the runtime's answer (`gaussian_active`), so the gate
            // cannot drift from what the frame's snapshot would contain.
            return self.gaussian != nullptr && self.gaussian->ready() && self.runtime_handle != nullptr &&
                   self.runtime_handle->gaussian_active();
        }
        if (name == "character_forward") {
            // THE RUNTIME'S COMPOSED PREDICATE (the knob AND this frame's opaque leaf list, see
            // feature_facts::character_forward_pending) AND the pass being ready. This ONE gate answers for the
            // SURFACE pass; the screen-space rim asks under its name below, because the rewritten toon chain
            // must not wear that contour as well as the Goo rim (see `toon_screen_rim_pass::feature`).
            return character_shading;
        }
        if (name == "toon_screen_rim") {
            // THE SAME PREDICATE AS THE STAGE ABOVE PLUS "THE REWRITTEN CHAIN IS NOT THE ONE DRAWING" - and that
            // second half is the separate whole reason this is a name.
            //
            // WHY THE REWRITTEN CHAIN MUST SILENCE IT: this pass is a fullscreen ADDITIVE contour (the article's
            // second rim, `toon_screen_rim.slang`), and the chain the rewrite follows has no such contour - its
            // screen-space piece is `DepthRim`, which step 2 defers. Left running with `goo_toon` on, the frame
            // would carry the article's contour AND the reference's rim, which is the same "two rims" defect
            // step 2 suppresses inside `toon_diffuse`, one stage over.
            //
            // THE GAME-SHADER MODEL IS THE SECOND REFERENCE CHAIN and its inline rim (`ZmdToonMain.hlsl:343-370`)
            // is the author's rim, so the article's contour must be off under it for the same "two rims"
            // reason - and the separate game chain now has a contour to put in its place: the dedicated
            // `game_toon_depth_rim` pass, which `runtime::set_toon_screen_rim` configures for the profile-on path
            // and whose post-graph lane is gated on this same `game_toon_active()` predicate.
            //
            // IT USED TO BE COMPUTED AND LEFT UNUSED HERE (`[[maybe_unused]]`), which is precisely the "two rims"
            // defect the paragraph above describes: with `[render] game_toon = true` the article's contour kept
            // drawing on the game-shaded character. It is now the last term of the answer.
            bool const game_toon_active = self.runtime_handle != nullptr && self.runtime_handle->game_toon_active();
            return facts.character_forward_pending && self.toon_screen_rim != nullptr && self.toon_screen_rim->ready() &&
                   !game_toon_active;
        }
        if (name == "gbuffer-debug") {
            return gbuffer_debug;
        }
        if (name == "taa") {
            return facts.taa && self.taa != nullptr && self.taa->ready() && shaded_scene;
        }
        if (name == "fxaa") {
            return facts.fxaa;
        }
        if (name == "upscale") {
            // THE RUNTIME'S COMPOSED PREDICATE (`post_upscale_active`: the render chain is smaller than the
            // output AND the pass built its pipeline), relayed exactly as `fxaa` is - the runtime is what knows
            // the render scale and the pass registry, and this object is what knows the chain. Nothing of the
            // pass's is added here: its `ready()` half is already inside the fact, so the record step's gate and
            // the composite's target choice cannot disagree about whether the resolve runs.
            return facts.upscale;
        }
        if (name == "shadow") {
            // Flat deferred lighting skips shadows, but the character re-shade
            // still samples them. Keep the producer live while that consumer runs;
            // otherwise camera refits publish new matrices over stale shadow maps.
            return facts.shadow && self.shadow != nullptr && self.shadow->ready() && (!unlit || character_shading);
        }
        if (name == "rt_shadow") {
            // THE PASS'S GATE, in full: the knob and the extension PLUS "this frame's structure is built for the
            // slot". The second half is a FACT rather than a resource-table entry because an acceleration structure
            // is not a `resolved_binding` - it has a device address and no view, buffer or image.
            return facts.rt_shadow && self.rt_shadow != nullptr && self.rt_shadow->ready() && facts.structures_ready;
        }
        if (name == "rt_reflection") {
            // The reflection pass shares the shadow's structure gate: a reflection ray has nothing to hit until
            // this frame's acceleration structure for the slot exists, and the pass's pipeline must exist.
            return facts.rt_reflection && self.rt_reflection != nullptr && self.rt_reflection->ready() &&
                   facts.structures_ready;
        }
        if (name == "clustered") {
            // Same argument as the shadow's: flat shading reads no light list, and with no active punctual light
            // there is nothing to sort in the first place.
            return facts.clustered && self.cluster != nullptr && self.cluster->ready() && facts.punctual_lights > 0.5f &&
                   !unlit;
        }
        if (name == "ssao") {
            return self.deferred != nullptr && self.deferred->ssao_enabled() && shaded_scene; // shader-side gate
        }
        if (name == "bloom") {
            return facts.bloom && self.composite != nullptr && self.composite->ready() && !gbuffer_debug;
        }
        if (name == "deferred") {
            // THE LIGHTING STAGE'S GATE, and it is deliberately the SAME predicate the frame loop's branch uses:
            // the record step asks this before resolving the pass, and the frame loop asks it before recording the stage,
            // so one answer means the two cannot disagree about whether the lighting runs this frame.
            return facts.deferred_lit;
        }
        if (name == "unlit") {
            return unlit;
        }
        return false;
    }

    bool app_renderer::feature_available(void* const parent, runtime::feature_facts const& facts, std::string_view const name) {
        // "CAN this feature run at all this session", which the overlay's menu and `log_feature_status()` ask - the
        // different question from `feature_active` above, and the one whose absent branch was a bound bug (the SSAO
        // group was never offered because `deferred` answered false).
        app_renderer& self = *static_cast<app_renderer*>(parent);
        if (name == "gbuffer-debug") {
            return facts.gbuffer_pipeline && self.gbuffer_debug_pass != nullptr && self.gbuffer_debug_pass->ready();
        }
        if (name == "deferred") {
            return self.deferred != nullptr && self.deferred->ready();
        }
        if (name == "taa") {
            return self.taa != nullptr && self.taa->ready();
        }
        if (name == "fxaa") {
            return self.fxaa != nullptr && self.fxaa->ready();
        }
        if (name == "character_forward") {
            // CAN it run at all, which is a different question from whether it is on: the overlay offers the
            // switch only when the chain has the pass AND the renderer registered the pipeline it binds. That
            // second half is the one that can be false - the pipeline needs the mesh stage, so a device without
            // VK_EXT_mesh_shader creates none - and an offered switch that would do nothing is exactly the bug
            // this function's header records.
            return self.character_forward != nullptr && self.character_forward->ready() && self.runtime_handle != nullptr &&
                   self.runtime_handle->character_forward_ready();
        }
        if (name == "shadow") {
            return self.shadow != nullptr && self.shadow->ready();
        }
        if (name == "clustered") {
            return self.cluster != nullptr && self.cluster->ready();
        }
        if (name == "visibility") {
            // CAN the visibility buffer run at all: both passes exist AND built their pipelines (the raster needs
            // VK_EXT_mesh_shader, and the resolve a compute pipeline the device refused only for a shader error).
            // The two typed pointers are the runtime's (this demo does not create them): whether the path is ON is the
            // switch, and whether THIS frame takes it is the admission verdict - three questions, three answers.
            return self.runtime_handle != nullptr && self.runtime_handle->visibility_available();
        }
        return false;
    }

    // =================================================================================================

    void app_renderer::recreated([[maybe_unused]] void* const parent) {
        // This demo keeps no separate descriptor family: every pass in the chain retires its, which the
        // record step does through recreate_stage, so there is nothing left here to reset.
    }

} // namespace deren::app
