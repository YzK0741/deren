module;

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdio.h>

// THE GUI PLUGIN'S BOUNDARY (plan X2): `create_info`, `api_type` and `overlay` live in a header the plugin
// and the host share. In the GLOBAL MODULE FRAGMENT because the header declares `GLFWwindow` itself and pulls
// standard headers in - inside the module purview it would make the module redeclare names the global module
// already has (the trap the plugin's file records).

module deren.engine.runtime;
import deren.vstd;
import deren.utility.shared;
import deren.engine.subtilis;
import deren.engine.subtilis.upload;
import deren.engine.subtilis.builder;
import deren.engine.subtilis.selection;

import deren.promise.gui;

import deren.engine.profiling;
import deren.engine.pipelines;
import deren.engine.render_resource;
import deren.engine.render_resource.shared;
import deren.engine.pass.buffer_storage;
import deren.engine.pass.toon_screen_rim;
import deren.engine.pass.game_toon_depth_rim; // the game chain's depth rim (see set_toon_screen_rim)
import deren.engine.pass.software_visibility;
import deren.engine.pass.software_merge;

import deren.utility;
import deren.engine.frame_constants; // one frame's shared constants (see update_frame_constants)
import deren.engine.pipelines;       // make_graphics_pipeline: the contract factory the named pipelines build through
import deren.engine.meshlet;         // the meshlet split (docs/mesh_shaders.md step 3): pure CPU, built at upload
import deren.engine.lighting.environment_controls;
import deren.engine.gui_loader;          // load_gui: resolves deren_gui_<api>.dll by name (plan X2)
import deren.engine.visibility;          // the draw-item record the visibility lane writes (the cull reads its model)
import deren.engine.visibility.software; // M4 Task 1: the CPU subpixel criterion/tile binning (capture-only probe)
import deren.engine.visibility.hzb;      // the CPU reference + the phase-B byte-exact scene gate (§9.2)
import deren.engine.pass.hzb_build;      // the HZB header lane's host-side byte count (the cull probe's copies)
import deren.engine.pass.hzb_cull;       // the phase-B item/results layout the host writes and reads back

namespace deren::engine {
    // ---- runtime_detail::graphics_queue_family_of: ONE QUESTION TO THE BACKEND -------------------------
    //
    // WHAT STOOD HERE, AND WHY IT IS GONE: this walked the device's queue families, fetched each graphics
    // family's queue with `vkGetDeviceQueue` and compared it against the escape's queue handle, in order to
    // RECOVER a family index the backend had chosen for itself (`init_utils.cppm` takes the first family with
    // `VK_QUEUE_GRAPHICS_BIT`, queue index 0). The argument for the walk was that it needed no contract addition
    // - and the contract has since grown the shape that answers it directly (`device_capabilities::
    // graphics_queue_family()`, answered from the backend's `graphics_queue_family_index`), so the engine
    // asks that instead of re-deriving it, and this TU keeps no Vulkan surface at all.
    //
    // THE PANIC THE WALK ENDED WITH IS NOW THE BACKEND'S BUSINESS: a device whose queue handle cannot be
    // found through its family list is a broken invariant, and the backend is the object that can see it.
    namespace runtime_detail {
        std::uint32_t graphics_queue_family_of(rhi::api_core& face) noexcept {
            rhi::device_capabilities* const capabilities = rhi::query_extension<rhi::device_capabilities>(face);
            if (capabilities == nullptr) {
                deren::utility::panic(std::source_location::current(),
                                      "contract violation: runtime: the backend does not serve device_capabilities, so the "
                                      "graphics queue's family cannot be asked for");
            }
            return capabilities->graphics_queue_family();
        }
    } // namespace runtime_detail

    void runtime::write_rt_structure_binding(rhi::acceleration_structure const* const tlas, uint32_t const frame_slot) const {
        // Publish this frame slot's structure object. The descriptor space validates its provenance
        // and resolves the native address/range; runtime knows only the shader-facing slot.
        if (!contract_descriptor_ready(this->rhi_face()) || tlas == nullptr) {
            return;
        }
        if (!contract_write_descriptor_structure(this->rhi_face(), deren::engine::render_layout::heap_slots::tlas + frame_slot,
                                                 *tlas)) {
            deren::utility::log("descriptor heap: the top level structure did not reach grid slot {}",
                                deren::engine::render_layout::heap_slots::tlas + frame_slot);
        }

        // ... AND THE INSTANCE TABLE, which is rebuilt WITH the structures and whose slot is the same event's: the
        // descriptor is an address range at heap_slots::mask_instances + frame slot, and the capacity is the
        // structures module's to know (instance_table_size).
        //
        // IT ARRIVES AS A CONTRACT HANDLE (`instance_table_buffer()`), which is what lets the address come from
        // the `device_address` ability instead of `vkGetBufferDeviceAddress` on a handle this side had to narrow
        // out of the escape - the same path every other converted site takes. The pointer is REFERENCED from the
        // structure's slot (see that accessor's note): it is read here and nothing keeps it.
        if (rhi::buffer const* const instance_table = this->structures.instance_table_buffer(frame_slot);
            instance_table != nullptr) {
            if (!this->write_heap_buffer(*instance_table, deren::engine::render_layout::heap_slots::mask_instances + frame_slot,
                                         this->structures.instance_table_size(frame_slot),
                                         rhi::descriptor_type::storage_buffer)) {
                deren::utility::log("descriptor heap: the instance table did not reach grid slot {}",
                                    deren::engine::render_layout::heap_slots::mask_instances + frame_slot);
            }
        }
    }

    frame_status runtime::poll_events(bool default_keyboard) {
        if (this->create_options.native_window == nullptr) {
            return frame_status::proceed;
        }
        GLFWwindow* window = static_cast<GLFWwindow*>(this->create_options.native_window);

        // The standalone window keeps its default shortcuts. Editors route keys through their own focus.
        glfwPollEvents();
        if (default_keyboard && glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        if (glfwWindowShouldClose(window)) {
            return frame_status::closed;
        }

        // F1 toggles the debug overlay (edge-triggered: holding the key toggles once). When the
        // overlay was never initialized ([gui] show = false at startup) the first press enables
        // it on demand, so the key also brings the ui back after a disable.
        bool const f1_down = glfwGetKey(window, GLFW_KEY_F1) == GLFW_PRESS;
        if (f1_down && !this->gui_toggle_down) {
            if (this->debug_overlay == nullptr || !this->debug_overlay->is_active()) {
                this->debug_gui_shown = this->enable_debug_gui();
            } else {
                this->debug_gui_shown = !this->debug_gui_shown;
            }
            deren::utility::log("gui overlay: {}", this->debug_gui_shown ? "shown (F1 to hide)" : "hidden (F1 to show)");
        }
        this->gui_toggle_down = f1_down;

        // F12 requests a screenshot (edge-triggered); the caller consumes the request and saves
        // the capture (runtime::consume_screenshot_request + acquire_current_frame_image)
        bool const f12_down = glfwGetKey(window, GLFW_KEY_F12) == GLFW_PRESS;
        if (f12_down && !this->screenshot_key_down) {
            this->screenshot_requested = true;
            deren::utility::log("screenshot requested (F12)");
        }
        this->screenshot_key_down = f12_down;

        if (default_keyboard) {
            // ARROW KEYS PAN THE CAMERA. LEFT/RIGHT strafe along the camera's right vector, UP/DOWN rise and
            // fall along WORLD up, and both translate `camera.target` - the point the eye orbits - so the rig
            // slides without the view rotating (the arithmetic lives in orbit_camera_pan_delta,
            // source/backends/vulkan/primitive, next to the orbit sphere it is derived from). UP/DOWN is world up rather than
            // the view direction on purpose: the view-direction version pushed the eye toward the subject and
            // read as a zoom, not as the up/down slide the keys promise.
            // Unlike F1/F12 this is a CONTINUOUS input: the step is speed x elapsed time sampled off
            // glfwGetTime, so the pan speed does not depend on the frame rate. There is deliberately no gui
            // guard here - the debug overlay captures the MOUSE only (gui_content exposes wants_mouse), so
            // nothing in it competes for the arrows; if a keyboard-capturing widget ever appears, the guard
            // belongs here, next to the "gui priority over the camera" rule the mouse callbacks follow.
            double const now = glfwGetTime();
            double const elapsed = this->camera.last_pan_time > 0.0 ? now - this->camera.last_pan_time : 0.0;
            this->camera.last_pan_time = now; // sampled every frame, so a key released for a while does not bank a jump
            float const strafe = (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS ? 1.0f : 0.0f) -
                                 (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS ? 1.0f : 0.0f);
            float const rise = (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS ? 1.0f : 0.0f) -
                               (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS ? 1.0f : 0.0f);
            bool const pan_fast =
                glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
            glm::vec3 const pan = orbit_camera_pan_delta(this->camera.yaw, this->camera.distance, strafe, rise,
                                                         static_cast<float>(elapsed), pan_fast);
            if (pan != glm::vec3(0.0f)) { // no arrow held (or a zero step) leaves the target UNTOUCHED, byte for byte
                this->camera.target += pan;
            }
        }

        // Minimized: skip this frame (acquiring from an invalidated / 0-sized swapchain would
        //    fail); the restore transition is handled by recreate_if_minimized()
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) == GLFW_TRUE) {
            this->was_minimized = true;
            return frame_status::skipped;
        }
        return frame_status::proceed;
    }

    void runtime::release_frame_swapchain_views() noexcept {
        // THE WAIT IS PART OF THE RELEASE: a view this runtime made over a presentation image must not be
        // destroyed while a submitted command buffer still references it, and the frame these were made
        // for may be in flight. `wait_idle()` is the contract's fence for that (the same call the
        // destructor makes before it frees anything) and this is a rebuild path, not a frame path.
        bool any = false;
        for (auto const& view : this->frame_swapchain_views) {
            any = any || static_cast<bool>(view);
        }
        if (any) {
            this->rhi_face().wait_idle();
        }
        // `unique_object`'s assignment drops the reference, which for an `core::image_view` is
        // `vkDestroyImageView` - the destruction the contract's release rules promise.
        this->frame_swapchain_views = {};
    }

    void runtime::recreate_if_minimized() {
        if (this->was_minimized) {
            this->was_minimized = false;
            deren::utility::log("window restored, recreating swapchain");
            // Only a generation that was ACTUALLY rebuilt invalidates the per-image state. A deferred
            // recreate (the window came back with a 0x0 drawable size) keeps every image the frame loop
            // is still using, so resetting here would throw the temporal histories away for nothing - and a
            // minimize/restore would then pay for two re-convergences instead of one.
            // THE REBUILD GOES THROUGH THE CONTRACT (abi 14): the swapchain is the presentation
            // surface's behaviour, and `not_ready` is the deferred state above - not a failure.
            // THE ENGINE'S VIEWS OF THOSE IMAGES GO FIRST (③-D/E step 2): the rebuild destroys the
            // images, and a view of an image that is gone must not exist while it happens.
            this->release_frame_swapchain_views();
            rhi::swapchain* const surface = this->rhi_face().frames->frame_swapchain();
            if (surface != nullptr && surface->recreate() == rhi::error::ok) {
                this->on_swapchain_recreated();
            }
        }
    }

    void runtime::on_swapchain_recreated() {
        // The backend has drained the presentation call before replacing the generation. An
        // out-of-date answer for that retired generation must not rebuild the new one again.
        if (this->pending_present.valid() &&
            this->pending_present.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            rhi::error const result = this->pending_present.get();
            if (result == rhi::error::ok || result == rhi::error::out_of_date) {
                this->pending_present = {};
            }
        }
        // THE GENERATION'S SIZES FIRST: a rebuild is exactly when the presentation extent can move,
        // so the engine re-reads it from the contract (`frame_swapchain()->extent()`) and recomputes
        // the render extent the rest of this function's work is sized by. Nothing was rebuilt on the
        // deferred path, which is why this function is only called when `recreate()` answered `ok`.
        this->refresh_frame_extents();
        // THE ENGINE'S PER-IMAGE TARGETS ARE REBUILT HERE (③-D/E A1.1): the backend's `recreate()` no
        // longer touches the TAA history pair, so the engine releases the previous generation and creates
        // the new one - before any pass is told, because the resource table and every heap descriptor name
        // these images. The extent read just above is the new generation's, which is what they are sized by.
        this->create_render_chain_targets();
        // The swapchain generation changed: every per-image target was destroyed and rebuilt, so
        // every descriptor set that pointed at the old views must be replaced before it is used
        // again. Both per-image set families (the post chain's and the G-buffer path's) are dropped
        // with their pools, and the next recorded frame allocates FRESH sets from a fresh pool.
        // That is the only safe way to rebind them here:
        //  - a pool must not be destroyed while any recorded command buffer names its sets
        //    (VUID-vkDestroyDescriptorPool-descriptorPool-00303), and the per-slot frame command
        //    buffers stay recorded between frames - so the pool is RETIRED (destroyed with the
        //    runtime) instead, and
        //  - a set must not be updated while a frame that uses it is pending
        //    (VUID-vkUpdateDescriptorSets-None-03047), and with two frames in flight the other slot's
        //    frame can still be running - a freshly allocated set is referenced by nothing, so
        //    allocating instead of updating sidesteps that entirely.
        if (this->debug_overlay != nullptr) {
            this->debug_overlay->on_swapchain_recreated();
        }
        // NOTHING OF THIS CLASS IS RETIRED HERE ANY MORE: the G-buffer and post descriptor families it used to
        // retire are gone with the sets (every stage reaches its images through the heap, whose slots name images
        // rather than sets), so the only per-generation state left is the PASSES' - and they are told below.
        if (this->frame_wiring.recreated != nullptr) {
            this->frame_wiring.recreated(this->frame_wiring.parent);
        }
        // AND THE PASSES ARE TOLD, by the record step rather than by a hand-kept list. That is the hazard this layer was
        // built to remove: a pass that keeps per-generation state cannot be missed, because it is not this function
        // that remembers - `recreate_stage` calls every pass in the stage, and a pass added to one is covered.
        {
            pass::stage const taa_stage = {.name = "taa", .passes = this->taa_pass};
            [[maybe_unused]] pass::run_report const taa_recreated = pass::recreate_stage(taa_stage, this->make_pass_host());
            // THE STAGES ADDED SINCE THIS LIST WAS WRITTEN, and now one call per chain: a pass whose per-image
            // first-use state describes a GENERATION is owed another first-use batch by a swapchain recreation.
            // Leaving a pass out of this list is invisible until someone resizes the window - exactly the hazard
            // `recreate_stage` exists to remove, which is why the fix is this call and not a second hand-kept
            // flag in the host. The chains make "all of them" the default instead of a list someone has to
            // remember to extend.
        }
        // Every swapchain image's history died with the old generation (and its size may have
        // changed): forget the matrices, so the next frame for each image starts a new accumulation
        // instead of blending in a misaligned one. (WHETHER a history has anything in it is the TAA pass's
        // state, and the call above is what cleared it.)
        constexpr std::size_t image_count = static_cast<std::size_t>(rhi::max_swapchain_images);
        this->image_view_proj.assign(image_count, this->current_ubo.view_proj_unjittered);
        // The per-image first-use state of the passes in a chain is the PASS's, and the recreate_stage call
        // above is what told each of them its first-use batch - which is why there is no host flag for it any
        // more (the renderer asks the pass).
        //
        // Every OTHER per-image flag is the generation reset, and it is the very function the constructor
        // calls for generation 0: this list used to be hand-kept in two places (the G-buffer depth flag, the
        // motion-vector flag, the G-buffer target flags, the GI accumulation and the furnace cube), and the
        // two copies had already drifted. `image_view_proj` above stays out of it, because it needs a camera
        // snapshot (current_ubo) - which only this call site and set_taa's off -> on edge have.
        this->reset_image_generation_state();
    }

    int32_t runtime::default_task_pool_width() noexcept {
        uint32_t const hw = std::thread::hardware_concurrency();
        // A QUARTER of the hardware threads, not a half: the measurement and its negative result
        // live on the member declaration (the boundary ruling moved this policy to the host side;
        // the backend's init_utils no longer recommends thread counts).
        return static_cast<int32_t>(hw == 0 ? 2u : std::max(1u, hw / 4u));
    }

    void runtime::refresh_frame_extents() noexcept {
        // THE PRESENTATION EXTENT COMES FROM THE CONTRACT: `swapchain::extent()` is the size the
        // backend's images have (it does not pre-multiply any scale - that is a renderer decision).
        rhi::swapchain* const surface = this->rhi_face().frames->frame_swapchain();
        rhi::image_extent const output = surface != nullptr ? surface->extent() : rhi::image_extent{};
        this->output_extent = rhi::image_extent{output.width, output.height};
        // ... and the frame's resolution is that EXTENT times this engine's scale, ROUNDED to
        // nearest rather than truncated: at half scale the floor would take a pixel off an odd output
        // width ON TOP of the halving, and both the images and the passes have to agree on the
        // number, so there is one formula and it is this one. A zero extent is not a small frame, it
        // is an invalid one, so every axis clamps to at least one - the same formula `core::render_extent()`
        // applied while the engine named it.
        auto const scaled = [this](uint32_t const axis) {
            uint32_t const value =
                static_cast<uint32_t>(std::llround(static_cast<double>(axis) * static_cast<double>(this->render_scale)));
            return value == 0u ? 1u : value; // a zero extent is not a small frame, it is an invalid one
        };
        this->render_extent_value = rhi::image_extent{scaled(output.width), scaled(output.height)};
    }

    bool runtime::gpu_timings_available() const noexcept {
        // 读归引擎 THROUGH THE FACE: the profiler's one answer for "this device cannot timestamp" is
        // `unsupported`, and it answers that BEFORE any index check (see gpu_profiler_view's
        // get_stage_info) - so this predicate is the capability itself, not a guess from a report
        // that happens to be empty. The engine used to read `core::gpu_timing_available()` directly.
        rhi::gpu_profiler* const profiler = this->rhi_face().frames->profiler();
        return profiler != nullptr && profiler->get_stage_info(0, nullptr, nullptr) != rhi::error::unsupported;
    }

    void runtime::gpu_mark(gpu_mark_id const mark) noexcept {
        if (!this->gpu_timings_enabled) {
            return;
        }
        // THE MARK GOES THROUGH THE FRAME'S RECORDING VIEW (abi 14): `command_buffer` is where the
        // timing range and its marks live now, and the backend performs both the POSITIONAL check (an
        // out-of-order index is refused by name - the read of `gpu_timing_marks` this function used
        // to make is gone with it) and the choice of WHICH PIPELINE STAGE the timestamp resolves at (a
        // measurement detail of the query pool, so the engine no longer names a VkPipelineStageFlagBits
        // here at all). No list means no frame in flight: nothing to record into, and the frame's
        // marks are written only inside a recording window anyway.
        rhi::command_buffer* const commands = this->rhi_face().frames->begin_commands();
        if (commands == nullptr) {
            return;
        }
        uint32_t const mark_index = static_cast<uint32_t>(mark);
        // THE MARK CARRIES ITS STAGE'S NAME, as static text from this engine's label table (the
        // `window_title` rule): stage i is the interval mark i OPENS (mark i -> mark i + 1), which is
        // exactly the row gpu_timing_labels[i] names - the profiler face reports the frame
        // self-described, and the engine's stage vocabulary never entered the contract. The frame's
        // last mark (frame_end) opens no stage and carries an empty name.
        rhi::error const marked = commands->mark_gpu_timing(
            mark_index, mark_index < gpu_timing_labels.size() ? gpu_timing_labels[mark_index].name : std::string_view{});
        if (marked == rhi::error::ok) {
            ++this->gpu_marks_written;
        }
        if (marked != rhi::error::ok) {
            // The verb answers, and the answer is on the record: a refused mark (a device that
            // cannot timestamp, or an out-of-order index) would mislabel the pass report, so it is
            // reported here rather than silently skipped.
            deren::utility::log("runtime: GPU timing mark {} was refused ({}) - the pass report is mislabeled", mark_index,
                                static_cast<std::uint32_t>(marked));
        }
    }

    void runtime::gpu_mark_through(gpu_mark_id const last) noexcept {
        if (!this->gpu_timings_enabled) {
            return;
        }
        for (std::uint32_t index = this->gpu_marks_written; index <= static_cast<std::uint32_t>(last) && index < gpu_mark_count;
             ++index) {
            std::uint32_t const before = this->gpu_marks_written;
            this->gpu_mark(static_cast<gpu_mark_id>(index));
            if (this->gpu_marks_written == before) {
                return; // refused (not our slot, no list, out of order): do not spin
            }
        }
    }

    void runtime::cpu_stage_timing(void* const context, std::string_view const name, double const milliseconds) noexcept {
        auto& self = *static_cast<runtime*>(context);
        self.core_face.record_stage_time("cpu." + std::string(name), milliseconds);
    }

    void runtime::collect_gpu_timings() {
        // 读归引擎: the backend LATCHED this slot's completed frame inside wait_and_acquire() (the
        // position that made the old read_gpu_timings call correct); the contract's profiler face
        // reports the latched frame. Durations come back in NANOSECONDS - the display layer converts.
        rhi::gpu_profiler& profiler = *this->rhi_face().frames->profiler();
        std::uint32_t const stages = profiler.stage_count();
        if (stages < 2) {
            return; // nothing measured in that submission (the first frames, or a failed recording)
        }
        // Stage i is the interval between mark i and mark i + 1, which is the pass gpu_timing_labels[i]
        // names: the marks are written in gpu_mark_id order on every frame, and a pass that did not
        // record left two adjacent marks behind, so its interval reads ~0. The frame's LAST mark opens
        // no stage (get_stage_info answers not_ready for it), hence the - 1.
        uint32_t const intervals = std::min(stages - 1, static_cast<uint32_t>(gpu_timing_labels.size()));
        std::uint32_t measured = 0;
        deren::utility::vessel::array<double, gpu_mark_count - 1u> sample{};
        for (uint32_t interval = 0; interval < intervals; ++interval) {
            std::uint64_t duration_ns = 0;
            if (profiler.get_stage_info(interval, nullptr, &duration_ns) != rhi::error::ok) {
                break; // a read-back failure answers device_lost: report what measured, nothing fake
            }
            double const interval_ms = static_cast<double>(duration_ns) * 1.0e-6; // ns -> ms
            this->gpu_timing_sum[interval] += interval_ms;
            this->gpu_timing_total[interval] += interval_ms;
            this->core_face.record_stage_time("gpu." + std::string(gpu_timing_labels[interval].name), interval_ms);
            sample[interval] = interval_ms;
            ++measured;
        }
        this->gpu_timing_marks_measured = measured;
        if (measured == 0) {
            return; // the same no-data early return the raw VkResult path had: no window accounting
        }
        ++this->gpu_timing_total_frames; // a measured frame, for the shutdown average
        if (auto const* path = std::getenv("DEREN_GAUSSIAN_BENCHMARK")) {
            if (!this->gaussian_benchmark.is_open()) {
                this->gaussian_benchmark.open(path);
                this->gaussian_benchmark << "sample,frame_ms,cpu_prepare_ms";
                for (auto const& label : gpu_timing_labels) {
                    this->gaussian_benchmark << ',' << label.name;
                }
                this->gaussian_benchmark << '\n';
            }
            if (measured == gpu_timing_labels.size()) {
                auto const slot = static_cast<std::size_t>(this->frame_ring().position());
                this->gaussian_benchmark << ++this->gaussian_benchmark_rows << ',' << this->gaussian_frame_wall_ms[slot] << ','
                                         << this->gaussian_cpu_prepare_ms[slot];
                for (auto const duration : sample) {
                    this->gaussian_benchmark << ',' << duration;
                }
                this->gaussian_benchmark << '\n';
            }
        }
        if (this->gpu_timing_window_frames++ == 0) {
            this->gpu_timing_window_start = std::chrono::steady_clock::now();
        }
        double const window_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - this->gpu_timing_window_start).count();
        if (window_seconds < GPU_TIMING_WINDOW_SECONDS) {
            return;
        }
        uint32_t const window_frames = this->gpu_timing_window_frames;

        // window complete: report the means (the label keeps reading the running mean, so this only
        // snapshots and resets) and start over
        double total = 0.0;
        deren::utility::vessel::string report =
            deren::utility::vessel::format("gpu pass timings (avg of {} frames over {:.2f} s):", window_frames, window_seconds);
        // Name the measured stages: positional numbers made a toon interval
        // look like TAA time. Keep the once-per-window update and fixed-width
        // values, with two named stages per line. The log lists every stage.
        deren::utility::vessel::string label = "gpu (1s, ms):";
        uint32_t visible_intervals = 0;
        for (uint32_t interval = 0; interval < intervals; ++interval) {
            double const mean = this->gpu_timing_sum[interval] / static_cast<double>(window_frames);
            report += deren::utility::vessel::format(" {} {:.2f} ms |", gpu_timing_labels[interval].name, mean);
            if (mean >= 0.01) {
                label += deren::utility::vessel::format("{}{} {:>5.2f}", visible_intervals++ % 2 == 0 ? "\n" : " | ",
                                                        gpu_timing_labels[interval].name, mean);
            }
            total += mean; // GPU intervals have no sub-phases: every mark interval counts once
            this->gpu_timing_sum[interval] = 0.0;
        }
        this->gpu_timing_window_frames = 0;
        this->gpu_timing_window_start = std::chrono::steady_clock::now();
        report += deren::utility::vessel::format(" total {:.2f} ms", total);
        this->gpu_timing_report_label = label + deren::utility::vessel::format("\n     total {:>5.2f} ms", total);
        deren::utility::log("{}", report);
    }

    deren::utility::vessel::string runtime::gpu_timing_summary() const {
        if (!this->gpu_timings_enabled) {
            return "gpu timings: off";
        }
        if (!this->gpu_timings_available()) {
            return "gpu timings: unavailable on this device";
        }
        if (this->gpu_timing_report_label.empty()) {
            return "gpu timings: collecting...";
        }
        // The last COMPLETED window's report, not a per-frame running mean: the overlay line is a
        // text layout, and a text layout that changes every frame is a UI that twitches (see the
        // report construction above). It refreshes once per GPU_TIMING_WINDOW frames, which is also
        // what the log line reports - so the overlay and the log always agree.
        return this->gpu_timing_report_label;
    }

    void runtime::log_gpu_timing_average() const {
        if (!this->gpu_timings_enabled || this->gpu_timing_total_frames == 0) {
            return;
        }
        double total = 0.0;
        deren::utility::vessel::string report =
            deren::utility::vessel::format("gpu pass timings (session avg of {} frames):", this->gpu_timing_total_frames);
        for (uint32_t interval = 0; interval < this->gpu_timing_marks_measured && interval < gpu_timing_labels.size();
             ++interval) {
            double const mean = this->gpu_timing_total[interval] / static_cast<double>(this->gpu_timing_total_frames);
            report += deren::utility::vessel::format(" {} {:.2f} ms |", gpu_timing_labels[interval].name, mean);
            total += mean;
        }
        report += deren::utility::vessel::format(" total {:.2f} ms", total);
        deren::utility::log("{}", report);
        if (this->shadow_caster_sample_frames != 0) {
            double const frames = static_cast<double>(this->shadow_caster_sample_frames);
            report = deren::utility::vessel::format("shadow caster leaves (avg of {} prepared frames, submitted/candidates):",
                                                    this->shadow_caster_sample_frames);
            uint32_t const cascades = std::clamp(this->shadow_cascades, 1u, deren::engine::max_shadow_cascades);
            for (uint32_t cascade = 0; cascade < cascades; ++cascade) {
                report +=
                    deren::utility::vessel::format(" cascade {} {:.1f}/{:.1f} |", cascade + 1,
                                                   static_cast<double>(this->shadow_caster_submitted_total[cascade]) / frames,
                                                   static_cast<double>(this->shadow_caster_candidate_total) / frames);
            }
            deren::utility::log("{}", report);
        }
    }

    bool runtime::enable_debug_gui() {
        if (this->create_options.native_window == nullptr) {
            return false;
        }
        // THE PLUGIN IS LOADED ON DEMAND (plan X2): the GUI lives in `deren_gui_<api>.dll`, resolved BY NAME
        // through the loader, so the engine has no link-time dependency on it at all - and this is the one
        // place that decides which API it asks for (the renderer this runtime drives).
        if (this->debug_overlay != nullptr && this->debug_overlay->is_active()) {
            return true;
        }
        // THE OVERLAY RECORDS ITS OWN SEGMENTS (gui abi 5): the runtime creates its two mergeable targets and the
        // plugin records ImGui into one per frame; the recorded segment is executed by the frame right after the
        // final-writer pass's instance ends (dynamic rendering; the backend is initialized with it).
        rhi::api_core& vk = this->core_face;
        deren::gui::create_info info = {};
        info.api = deren::gui::api_type::vulkan;
        info.window = static_cast<GLFWwindow*>(this->create_options.native_window);
        info.main_context = vk.main_context();
        // THE OVERLAY'S RECORDING TARGETS (gui abi 5): two mergeable segments, created through the
        // contract and handed over. The plugin records ImGui into one per frame and returns it, and the frame
        // executes it inside the rendering instance. Two of them = one per frame-slot parity; the frame ring
        // waits its slot before recording, so alternating reuse is safe.
        info.recording_targets[0] = vk.commands->make_mergeable_command_buffer(rhi::command_buffer_desc{});
        info.recording_targets[1] = vk.commands->make_mergeable_command_buffer(rhi::command_buffer_desc{});
        if (!info.recording_targets[0] || !info.recording_targets[1]) {
            deren::utility::log("gui overlay: the backend refused the overlay's recording targets");
            return false;
        }
        this->debug_overlay = deren::engine::load_gui(info);
        if (this->debug_overlay == nullptr) {
            deren::utility::log(
                "gui overlay: no plugin answered (the loader's line says which step failed) - the overlay stays off");
            return false;
        }
        return this->debug_overlay->is_active();
    }

    bool runtime::debug_gui_wants_mouse() const noexcept {
        return this->debug_gui_shown && this->debug_overlay != nullptr && this->debug_overlay->is_active() &&
               this->debug_overlay->wants_mouse();
    }

    deren::gui::overlay&
    runtime::debug_gui() noexcept { // NOLINT(readability-make-member-function-const): returns the mutable overlay handle.
        // A DEFAULT-CONSTRUCTED PLACEHOLDER WOULD BE A LIE: `enable_debug_gui()` is the one creator, and a
        // caller that reaches this WITHOUT it has a bug the contract cannot paper over - so a null plugin is a
        // named panic (the app's order guarantees it, and `debug_gui_wants_mouse` above is the guarded path
        // every frame-time caller uses).
        if (this->debug_overlay == nullptr) {
            deren::utility::panic(
                std::source_location::current(),
                "contract violation: runtime::debug_gui() was called before enable_debug_gui() brought the plugin up");
        }
        return *this->debug_overlay;
    }

    std::expected<void, deren::utility::vessel::string>
    runtime::make_pipeline(std::string_view pipeline_name, std::span<uint8_t const> fragment_shader_code,
                           std::span<uint8_t const> const mesh_vertex_shader_code,
                           std::span<uint8_t const> const meshlet_shader_code) {
        using fail = std::unexpected<deren::utility::vessel::string>;
        // ---- THE VERTEX FORM IS GONE (docs/mesh_shaders.md step 4): a named geometry pipeline is built from a MESH
        // stage, so the mesh module is REQUIRED and its absence or refusal is an error - there is no vertex pipeline
        // left to be a complete answer. The meshlet form is optional and preferred when it exists.
        bool const want_mesh = !mesh_vertex_shader_code.empty() && this->evaluate_mesh_shaders(nullptr);
        {
            // unique lock around the duplicate check + registry append: a concurrent reader
            // (recording worker) must never observe a half-inserted map / name table
            std::unique_lock const lock(this->access_mutex);
            if (this->mesh_pipelines.contains(pipeline_name)) {
                return fail(deren::utility::vessel::string("pipeline '") + deren::utility::vessel::string(pipeline_name) +
                            "' already exists");
            }
        }
        if (!want_mesh) {
            return fail(deren::utility::vessel::string("pipeline '") + deren::utility::vessel::string(pipeline_name) +
                        "' has no mesh stage to build from, and its vertex form is gone (docs/mesh_shaders.md step 4)");
        }
        // GPU pipeline creation is expensive and touches no shared registry state: build it
        // OUTSIDE the lock so a reader is never blocked by shader compilation.
        //
        // BUILT FROM THE DEVICE, not through `core::make_pipeline`: that entry point is the old style - it
        // reached into the core for the flat scene layout, the surface format and the depth format, which is
        // exactly what a caller that is not the runtime (a pass, whose create step has a device and its
        // layout) cannot do. The four facts are read here instead, and they are the ones that entry point used,
        // so this is a re-expression: same layout, same formats, same single-sampled pipeline.
        deren::utility::vessel::array<rhi::image_format, 1> const color_formats = {this->swap_chain_image_format};
        // ... AND THE BLEND STATE, which the old entry point got from the convenience overload: the FORWARD
        // pipelines' convention is src-alpha blending (alpha is coverage, and an opaque draw's alpha of one
        // reduces the blend math to the source colour), while the span-based form's default is "overwrite".
        // Omitting it is not a no-op - the gate caught it as a changed scenario, and this is why the conversion
        // is a re-expression rather than a rewrite.
        constexpr deren::utility::vessel::array<rhi::blend_mode, 1> blend_attachments = {rhi::blend_mode::alpha};
        // ---- THE MESH FORM, which IS the pipeline now (docs/mesh_shaders.md step 4): built before the registry
        //      insert, cached with the same two viewport values its draws need (begin_pipeline re-emits them and
        //      update_pass_geometry resyncs every registered pipeline once per frame), and a failure is the CALLER's
        //      - the vertex pipeline that used to absorb a refusal does not exist any more.
        std::optional<pipelines::pipeline_handle> mesh_result = std::nullopt;
        {
            auto built =
                pipelines::make_graphics_pipeline(this->rhi_face(), std::span<rhi::image_format const>(color_formats),
                                                  rhi::image_format::depth, mesh_vertex_shader_code, fragment_shader_code, 1u,
                                                  /*depth_test=*/true, 0.0f, 0.0f, 0.0f,
                                                  std::span<rhi::blend_mode const>(blend_attachments), rhi::shader_stage::mesh);
            if (built) {
                // the two cached values every named pipeline needs (begin_pipeline re-emits them, and
                // update_pass_geometry resyncs every registered pipeline once per frame)
                built->viewport = rhi::viewport{.x = 0.0f,
                                                .y = 0.0f,
                                                .width = static_cast<float>(this->render_extent().width),
                                                .height = static_cast<float>(this->render_extent().height),
                                                .min_depth = 0.0f,
                                                .max_depth = 1.0f};
                built->scissor = rhi::rect{.offset_x = 0,
                                           .offset_y = 0,
                                           .width = (this->render_extent()).width,
                                           .height = (this->render_extent()).height};
                mesh_result = std::move(*built);
            } else {
                // NO FALLBACK LEFT (docs/mesh_shaders.md step 4): the caller sees this as the pipeline's failure
                return fail("pipeline '" + deren::utility::vessel::string(pipeline_name) + "': the mesh stage was refused (" +
                            deren::utility::vessel::string(built.error()) + ")");
            }
        }
        std::optional<pipelines::pipeline_handle> meshlet_result = std::nullopt;
        if (want_mesh && !meshlet_shader_code.empty()) {
            // THE MESHLET FORM (docs/mesh_shaders.md step 3): the same fragment stage again, with the entry that
            // reads one meshlet per workgroup out of the heap table and culls it against the camera. Built exactly
            // like the mesh form - it IS a mesh stage - and a refusal leaves the mesh form as the answer, which is
            // why this is a third entry rather than a replacement.
            auto built =
                pipelines::make_graphics_pipeline(this->rhi_face(), std::span<rhi::image_format const>(color_formats),
                                                  rhi::image_format::depth, meshlet_shader_code, fragment_shader_code, 1u,
                                                  /*depth_test=*/true, 0.0f, 0.0f, 0.0f,
                                                  std::span<rhi::blend_mode const>(blend_attachments), rhi::shader_stage::mesh);
            if (built) {
                built->viewport = rhi::viewport{.x = 0.0f,
                                                .y = 0.0f,
                                                .width = static_cast<float>(this->render_extent().width),
                                                .height = static_cast<float>(this->render_extent().height),
                                                .min_depth = 0.0f,
                                                .max_depth = 1.0f};
                built->scissor = rhi::rect{.offset_x = 0,
                                           .offset_y = 0,
                                           .width = (this->render_extent()).width,
                                           .height = (this->render_extent()).height};
                meshlet_result = std::move(*built);
            } else {
                deren::utility::log("pipeline '{}': no meshlet form ({}), so its leaves stay on the mesh pipeline",
                                    pipeline_name, built.error());
            }
        }
        {
            std::unique_lock const lock(this->access_mutex);
            // THE MESH FORM IS THE PIPELINE (docs/mesh_shaders.md step 4): there is no vertex entry in the registry
            // for a geometry name any more, so a session that binds by name finds this one, or the meshlet one, or
            // nothing at all - and `set_default_pipeline` answers the same question the same way.
            if (mesh_result.has_value()) {
                this->mesh_pipelines.emplace(pipeline_name, std::move(*mesh_result));
                deren::utility::log("SUCCESS: pipeline '{}' created with a MESH form (its leaves are dispatched)",
                                    pipeline_name);
            }
            if (meshlet_result.has_value()) {
                this->meshlet_pipelines.emplace(pipeline_name, std::move(*meshlet_result));
                deren::utility::log(
                    "SUCCESS: pipeline '{}' created with a MESHLET form (one workgroup per meshlet, camera-culled)",
                    pipeline_name);
            }
            if (this->default_pipeline_name.empty()) {
                this->default_pipeline_name = pipeline_name; // first pipeline is the implicit default
            }
        }
        return {};
    }

    // ---- THE VISIBILITY RASTER PIPELINE (visibility-buffer v0.3b scaffolding) -------------------------
    std::expected<void, deren::utility::vessel::string>
    runtime::make_visibility_pipeline(std::span<std::uint8_t const> const mesh_code,
                                      std::span<std::uint8_t const> const fragment_code) {
        if (this->visibility_pipeline.has_value()) {
            return {}; // already built for this device
        }
        if (mesh_code.empty() || fragment_code.empty()) {
            return std::unexpected(
                deren::utility::vessel::string("visibility pipeline: the app supplied no mesh or fragment module"));
        }
        // THE TARGET SHAPE IS THE DECLARATION'S, not the forward family's: one R32_UINT colour target (the
        // visibility buffer itself), the shared depth image, NO blending (integer targets cannot blend), the
        // depth test ON, and LESS_OR_EQUAL - the comparison the G-buffer pass uses, so an equal-depth tie
        // resolves to the same triangle the old path would have kept.
        constexpr deren::utility::vessel::array<rhi::image_format, 1> color_formats = {
            deren::engine::render_layout::visibility_format};
        auto built =
            pipelines::make_graphics_pipeline(this->rhi_face(), std::span<rhi::image_format const>(color_formats),
                                              rhi::image_format::depth, mesh_code, fragment_code, 1u,
                                              /*depth_test=*/true, 0.0f, 0.0f, 0.0f, std::span<rhi::blend_mode const>{},
                                              rhi::shader_stage::mesh, rhi::depth_compare::less_or_equal, "visibility");
        if (!built) {
            return std::unexpected(built.error());
        }
        this->visibility_pipeline = std::move(*built);
        deren::utility::log(
            "SUCCESS: visibility pipeline created (mesh stage, one r32_uint target, depth-tested, no blending)");
        return {};
    }

    std::expected<pipelines::pipeline_handle, deren::utility::vessel::string>
    runtime::build_toon_family_pipeline(std::span<uint8_t const> const first_stage_code,
                                        std::span<uint8_t const> const fragment_code, rhi::blend_mode const mode,
                                        rhi::depth_compare const compare, char const* const what) const {
        // ONE HDR colour target, the depth ROLE (the backend picks the device's format), the depth TEST
        // with the WRITE left as per-draw dynamic state, single-sampled, and the caller's blend mode and
        // compare operator - the recipes the three former core members carried, now at one call.
        constexpr deren::utility::vessel::array<rhi::image_format, 1> formats = {rhi::image_format::r16g16b16a16_sfloat};
        deren::utility::vessel::array<rhi::blend_mode, 1> const blends = {mode};
        auto built = pipelines::make_graphics_pipeline(this->rhi_face(), std::span<rhi::image_format const>(formats),
                                                       rhi::image_format::depth, first_stage_code, fragment_code, 1u, true,
                                                       0.0f, 0.0f, 0.0f, std::span<rhi::blend_mode const>(blends),
                                                       rhi::shader_stage::mesh, compare, what);
        if (built) {
            // the fullscreen viewport/scissor default the frame path re-syncs on every swapchain recreation
            built->viewport = rhi::viewport{.x = 0.0f,
                                            .y = 0.0f,
                                            .width = static_cast<float>(this->render_extent().width),
                                            .height = static_cast<float>(this->render_extent().height),
                                            .min_depth = 0.0f,
                                            .max_depth = 1.0f};
            built->scissor = rhi::rect{
                .offset_x = 0, .offset_y = 0, .width = (this->render_extent()).width, .height = (this->render_extent()).height};
        }
        // 工厂的错误文本属于 built；返回拥有文本的 string，避免 string_view 随局部对象失效。
        return built;
    }

    std::expected<void, deren::utility::vessel::string> runtime::make_character_forward_pipeline(
        std::string_view const pipeline_name, std::span<uint8_t const> const fragment_shader_code,
        std::span<uint8_t const> const mesh_vertex_shader_code, std::span<uint8_t const> const meshlet_shader_code) {
        using fail = std::unexpected<deren::utility::vessel::string>;
        if (fragment_shader_code.empty()) {
            return fail(deren::utility::vessel::string("character-forward pipeline '") +
                        deren::utility::vessel::string(pipeline_name) + "': no fragment stage was given");
        }
        // The mesh stage is REQUIRED, exactly as it is for every other geometry pipeline (docs/mesh_shaders.md
        // step 4): the vertex path is gone, so a name without a mesh module has no complete answer.
        bool const want_mesh = !mesh_vertex_shader_code.empty() && this->evaluate_mesh_shaders(nullptr);
        {
            std::unique_lock const lock(this->access_mutex);
            if (this->mesh_pipelines.contains(pipeline_name) || this->meshlet_pipelines.contains(pipeline_name)) {
                return fail(deren::utility::vessel::string("pipeline '") + deren::utility::vessel::string(pipeline_name) +
                            "' already exists");
            }
        }
        if (!want_mesh) {
            return fail(deren::utility::vessel::string("character-forward pipeline '") +
                        deren::utility::vessel::string(pipeline_name) +
                        "' has no mesh stage to build from, and its vertex form is gone (docs/mesh_shaders.md step 4)");
        }
        // GPU pipeline creation outside the lock, for the reason make_pipeline gives: a recording worker must
        // never be blocked by shader compilation.
        std::optional<pipelines::pipeline_handle> mesh_result = std::nullopt;
        {
            auto built = this->build_toon_family_pipeline(mesh_vertex_shader_code, fragment_shader_code, rhi::blend_mode::alpha,
                                                          rhi::depth_compare::equal, "character-forward pipeline");
            if (!built) {
                return fail("character-forward pipeline '" + deren::utility::vessel::string(pipeline_name) +
                            "': the mesh stage was refused (" + deren::utility::vessel::string(built.error()) + ")");
            }
            mesh_result = std::move(*built);
        }
        std::optional<pipelines::pipeline_handle> meshlet_result = std::nullopt;
        if (!meshlet_shader_code.empty()) {
            // A refusal here leaves the mesh form as the answer rather than failing the call - the same
            // relationship the named forward pipelines have between their two forms.
            auto built = this->build_toon_family_pipeline(meshlet_shader_code, fragment_shader_code, rhi::blend_mode::alpha,
                                                          rhi::depth_compare::equal, "character-forward meshlet pipeline");
            if (built) {
                meshlet_result = std::move(*built);
            } else {
                deren::utility::log(
                    "character-forward pipeline '{}': no meshlet form ({}), so its leaves stay on the mesh pipeline",
                    pipeline_name, built.error());
            }
        }
        {
            std::unique_lock const lock(this->access_mutex);
            this->mesh_pipelines.emplace(pipeline_name, std::move(*mesh_result));
            deren::utility::log("SUCCESS: character-forward pipeline '{}' created with a MESH form (one HDR target, blending "
                                "off, depth compare EQUAL, depth write held off)",
                                pipeline_name);
            if (meshlet_result.has_value()) {
                this->meshlet_pipelines.emplace(pipeline_name, std::move(*meshlet_result));
                deren::utility::log(
                    "SUCCESS: character-forward pipeline '{}' created with a MESHLET form (one workgroup per meshlet)",
                    pipeline_name);
            }
            // NOTE: `default_pipeline_name` is deliberately NOT set here, even when it is empty. This pipeline
            // is only valid inside the character-forward pass's instance (it declares ONE colour attachment),
            // so making it the runtime default would let a default-semantics leaf elsewhere be drawn by it -
            // the same hazard the G-buffer pipeline is kept out of the registry for.
        }
        return {};
    }

    std::expected<void, deren::utility::vessel::string>
    runtime::make_overlay_pipeline(std::string_view const pipeline_name, std::span<uint8_t const> const fragment_shader_code,
                                   std::span<uint8_t const> const mesh_vertex_shader_code,
                                   std::span<uint8_t const> const meshlet_shader_code) {
        using fail = std::unexpected<deren::utility::vessel::string>;
        if (fragment_shader_code.empty()) {
            return fail(deren::utility::vessel::string("overlay pipeline '") + deren::utility::vessel::string(pipeline_name) +
                        "': no fragment stage was given");
        }
        // The mesh stage is REQUIRED, exactly as it is for the toon and forward families (docs/mesh_shaders.md
        // step 4): the vertex geometry path is gone, so a name without a mesh module has no complete answer.
        bool const want_mesh = !mesh_vertex_shader_code.empty() && this->evaluate_mesh_shaders(nullptr);
        {
            std::unique_lock const lock(this->access_mutex);
            if (this->mesh_pipelines.contains(pipeline_name) || this->meshlet_pipelines.contains(pipeline_name)) {
                return fail(deren::utility::vessel::string("pipeline '") + deren::utility::vessel::string(pipeline_name) +
                            "' already exists");
            }
        }
        if (!want_mesh) {
            return fail(deren::utility::vessel::string("overlay pipeline '") + deren::utility::vessel::string(pipeline_name) +
                        "' has no mesh stage to build from, and its vertex form is gone (docs/mesh_shaders.md step 4)");
        }
        // GPU pipeline creation outside the lock, for the reason make_pipeline gives: a recording worker must
        // never be blocked by shader compilation.
        std::optional<pipelines::pipeline_handle> mesh_result = std::nullopt;
        {
            auto built =
                this->build_toon_family_pipeline(mesh_vertex_shader_code, fragment_shader_code, rhi::blend_mode::multiply,
                                                 rhi::depth_compare::less_or_equal, "overlay pipeline");
            if (!built) {
                return fail("overlay pipeline '" + deren::utility::vessel::string(pipeline_name) +
                            "': the mesh stage was refused (" + deren::utility::vessel::string(built.error()) + ")");
            }
            mesh_result = std::move(*built);
        }
        std::optional<pipelines::pipeline_handle> meshlet_result = std::nullopt;
        if (!meshlet_shader_code.empty()) {
            // A refusal here leaves the mesh form as the answer rather than failing the call - the same
            // relationship both other families have between their two forms. The overlay meshes are two to nine
            // meshlets apiece, so the meshlet form is a small win here and its absence costs nothing.
            auto built = this->build_toon_family_pipeline(meshlet_shader_code, fragment_shader_code, rhi::blend_mode::multiply,
                                                          rhi::depth_compare::less_or_equal, "overlay meshlet pipeline");
            if (built) {
                meshlet_result = std::move(*built);
            } else {
                deren::utility::log("overlay pipeline '{}': no meshlet form ({}), so its leaves stay on the mesh pipeline",
                                    pipeline_name, built.error());
            }
        }
        {
            std::unique_lock const lock(this->access_mutex);
            this->mesh_pipelines.emplace(pipeline_name, std::move(*mesh_result));
            deren::utility::log("SUCCESS: overlay pipeline '{}' created with a MESH form (one HDR target, dst = src * dst, "
                                "depth compare LESS_OR_EQUAL, depth write held off)",
                                pipeline_name);
            if (meshlet_result.has_value()) {
                this->meshlet_pipelines.emplace(pipeline_name, std::move(*meshlet_result));
                deren::utility::log("SUCCESS: overlay pipeline '{}' created with a MESHLET form (one workgroup per meshlet)",
                                    pipeline_name);
            }
            // NOTE: `default_pipeline_name` is deliberately NOT set here, for the reason
            // make_character_forward_pipeline gives: this pipeline declares ONE colour attachment and the
            // multiply blend, so a default-semantics leaf anywhere else drawn by it would be multiplied into the
            // frame by a mask texture that has nothing to do with it.
        }
        return {};
    }

    std::expected<void, deren::utility::vessel::string>
    runtime::make_outline_pipeline(std::string_view const pipeline_name, std::span<uint8_t const> const fragment_shader_code,
                                   std::span<uint8_t const> const mesh_vertex_shader_code,
                                   std::span<uint8_t const> const meshlet_shader_code) {
        using fail = std::unexpected<deren::utility::vessel::string>;
        if (fragment_shader_code.empty()) {
            return fail(deren::utility::vessel::string("outline pipeline '") + deren::utility::vessel::string(pipeline_name) +
                        "': no fragment stage was given");
        }
        // The mesh stage is REQUIRED, exactly as it is for the toon, forward and overlay families
        // (docs/mesh_shaders.md step 4): the vertex geometry path is gone, so a name without a mesh module has no
        // complete answer. It is doubly required here: pushing a hull's vertices outward in clip space is the
        // MESH stage's job (`pbr.slang`'s outline entry), so an outline without it would be the surface drawn a
        // second time.
        bool const want_mesh = !mesh_vertex_shader_code.empty() && this->evaluate_mesh_shaders(nullptr);
        {
            std::unique_lock const lock(this->access_mutex);
            if (this->mesh_pipelines.contains(pipeline_name) || this->meshlet_pipelines.contains(pipeline_name)) {
                return fail(deren::utility::vessel::string("pipeline '") + deren::utility::vessel::string(pipeline_name) +
                            "' already exists");
            }
        }
        if (!want_mesh) {
            return fail(deren::utility::vessel::string("outline pipeline '") + deren::utility::vessel::string(pipeline_name) +
                        "' has no mesh stage to build from, and its vertex form is gone (docs/mesh_shaders.md step 4)");
        }
        // GPU pipeline creation outside the lock, for the reason make_pipeline gives: a recording worker must
        // never be blocked by shader compilation.
        std::optional<pipelines::pipeline_handle> mesh_result = std::nullopt;
        {
            auto built =
                this->build_toon_family_pipeline(mesh_vertex_shader_code, fragment_shader_code, rhi::blend_mode::opaque,
                                                 rhi::depth_compare::less_or_equal, "outline pipeline");
            if (!built) {
                return fail("outline pipeline '" + deren::utility::vessel::string(pipeline_name) +
                            "': the mesh stage was refused (" + deren::utility::vessel::string(built.error()) + ")");
            }
            mesh_result = std::move(*built);
        }
        std::optional<pipelines::pipeline_handle> meshlet_result = std::nullopt;
        if (!meshlet_shader_code.empty()) {
            // A refusal here leaves the mesh form as the answer rather than failing the call - the same
            // relationship the other families have between their two forms. Every leaf that carries an outline
            // width is still drawn by the mesh form, so the absence of a meshlet form costs throughput, not
            // correctness.
            auto built = this->build_toon_family_pipeline(meshlet_shader_code, fragment_shader_code, rhi::blend_mode::opaque,
                                                          rhi::depth_compare::less_or_equal, "outline meshlet pipeline");
            if (built) {
                meshlet_result = std::move(*built);
            } else {
                deren::utility::log("outline pipeline '{}': no meshlet form ({}), so its leaves stay on the mesh pipeline",
                                    pipeline_name, built.error());
            }
        }
        {
            std::unique_lock const lock(this->access_mutex);
            this->mesh_pipelines.emplace(pipeline_name, std::move(*mesh_result));
            deren::utility::log("SUCCESS: outline pipeline '{}' created with a MESH form (one HDR target, opaque blend, depth "
                                "compare LESS_OR_EQUAL, depth write held off, front faces culled per draw)",
                                pipeline_name);
            if (meshlet_result.has_value()) {
                this->meshlet_pipelines.emplace(pipeline_name, std::move(*meshlet_result));
                deren::utility::log("SUCCESS: outline pipeline '{}' created with a MESHLET form (one workgroup per meshlet)",
                                    pipeline_name);
            }
            // NOTE: `default_pipeline_name` is deliberately NOT set here, for the reason
            // make_overlay_pipeline gives: this pipeline declares ONE colour attachment and an opaque blend, so a
            // default-semantics leaf anywhere else drawn by it would be painted as A separate unlit hull in place
            // the shaded surface.
        }
        return {};
    }

    void runtime::set_default_pipeline(std::string_view const pipeline_name) {
        std::unique_lock const lock(this->access_mutex);
        if (this->mesh_pipelines.contains(pipeline_name) || this->meshlet_pipelines.contains(pipeline_name)) {
            this->default_pipeline_name = pipeline_name;
        }
    }

    void runtime::set_shadow_map_size(uint32_t const size) noexcept {
        // Startup-only: everything that consumes the size (the layered image + its views + the
        // descriptor, the depth pass rendering instance, the pipeline viewport, the light UBO texel
        // size and the fit) is built from it when the scene block is first created, so a change after
        // that cannot take effect - say so instead of pretending otherwise.
        if (this->pass_ready("shadow") || !this->shadow_images.empty()) {
            deren::utility::log("runtime: set_shadow_map_size({}) ignored - the shadow resources already exist (set it before "
                                "the scene import)",
                                size);
            return;
        }
        uint32_t clamped = std::clamp(size, 256u, 8192u);
        uint32_t rounded = 256u;
        while (rounded * 2u <= clamped) {
            rounded *= 2u;
        }
        if (rounded != size) {
            deren::utility::log("runtime: shadow map size {} -> {} (clamped to 256..8192 and rounded to a power of two)", size,
                                rounded);
        }
        this->shadow_map_size = rounded;
        ++this->shadow_content_version; // a new map size reallocates the images: every slot must render again
    }

    runtime::feature_facts runtime::make_feature_facts() const noexcept {
        // EVERY FIELD IS THE RENDERER'S (see the struct's docs): its pipelines, its frame's content, the device,
        // the knobs that its policy also reads. What a PASS answers about itself is deliberately absent - the
        // pass chain asks them.
        return feature_facts{
            .gbuffer_pass = this->gbuffer_pass_active(),
            .deferred_lit = this->deferred_lit_active(),
            .rt_shadow = this->rt_shadows_active(),
            .rt_reflection = this->rt_reflections_active(),
            .fxaa = this->post_fxaa_active(),
            // THE RESOLVE'S ATOM (see `post_upscale_active`): below render_scale 1.0 and with its pipeline
            // built, this pass is the frame's last writer - and that is also what makes `post_fxaa_active` false
            // on those frames, so the two atoms are the two halves of one exclusion rather than two switches.
            .upscale = this->post_upscale_active(),
            .gbuffer_debug = this->gbuffer_debug,
            .shadow = this->shadow_enabled && this->shadows_enabled,
            .clustered = this->clustered_lights,
            .taa = this->taa_on,
            .bloom = this->bloom_intensity > 0.0f,
            .transparent_pending = !this->frame_transparent.empty(),
            // THE TOON STAGE'S GATE, and it is the knob AND the frame's content for the same reason `.shadow`
            // is the checkbox and `enable_shadows()`: a frame with no opaque geometry has no surface for the
            // pass to re-shade, and a scene with no toon character must not pay for the stage at all. When it
            // is false the pass's `feature()` answers inactive and the record step never resolves its declaration -
            // which is exactly what keeps the fourteen capture-gate scenarios byte-identical while it is off.
            //
            // EITHER LEAF LIST ACTIVATES IT, and the overlay half is not a formality: a character whose only
            // remaining geometry this frame is the article's two masks (an extreme close-up can cull everything
            // else) still has something for the pass to multiply, and a gate that only looked at the character
            // leaves would drop it. `frame_character` rather than `frame_visible`, because only leaves routed to
            // the character stage are re-shaded; a scene with PBR-only geometry must not activate the pass.
            .character_forward_pending =
                this->character_forward_on && (!this->frame_character.empty() || !this->frame_overlay.empty()),
            .gbuffer_pipeline = this->gbuffer_pipeline_mesh.has_value() || this->gbuffer_pipeline_meshlet.has_value(),
            .structures_ready = this->structures.ready() && this->structures.handle(this->frame_ring().position()) != nullptr,
            .furnace = this->furnace,
            .punctual_lights = this->light_state->light_count.x,
        };
    }

    runtime::render_features runtime::active_features() const noexcept {
        // THE TABLE IS THE CHAIN WIRING'S NOW (see chain_wiring::feature_active): this renderer reports the facts and
        // asks. With no wiring set every feature is off, which is the same "no wiring, no frames" answer the stage
        // hooks give - a frame that records nothing.
        render_features f;
        if (this->frame_wiring.feature_active == nullptr) {
            return f;
        }
        feature_facts const facts = this->make_feature_facts();
        auto const ask = [this, &facts](std::string_view const name) {
            return this->frame_wiring.feature_active(this->frame_wiring.parent, facts, name);
        };
        f.unlit = ask("unlit");
        f.gbuffer_debug = ask("gbuffer-debug");
        f.shadow = ask("shadow");
        f.rt_shadow = ask("rt_shadow");
        f.rt_reflection = ask("rt_reflection");
        f.clustered = ask("clustered");
        f.taa = ask("taa");
        f.ssao = ask("ssao");
        f.bloom = ask("bloom");
        f.fxaa = ask("fxaa");
        // ... and the resolve, asked the same way: `post_upscale_active` is an ATOM of the facts above and the
        // wiring's table relays it (see render_start_demo::feature_active), so the composed answer and the one the
        // frame's target choice reads are the same composition rather than two.
        f.upscale = ask("upscale");
        f.transparent = ask("transparent");
        return f;
    }

    bool runtime::feature_active(std::string_view const name) const noexcept {
        if (this->frame_wiring.feature_active == nullptr) {
            return false;
        }
        return this->frame_wiring.feature_active(this->frame_wiring.parent, this->make_feature_facts(), name);
    }

    void runtime::warn_missing_feature(std::string_view const key, deren::utility::vessel::string const& message) {
        // Only meaningful once the startup is complete: the app applies the config to the runtime
        // BEFORE the pipelines exist (main sets the toggles, chores then creates the pipelines), so
        // warning there would claim "TAA has no effect" one line above "TAA pipeline
        // created". The scene's resources exist once the first frame has called `prepare_scene_resources`,
        // after application setup has had the opportunity to create optional pipelines.
        if (this->cluster_count_buffers.empty()) {
            return;
        }
        // At most once per feature per session: main() mirrors the overlay's state into the runtime
        // every frame, so an unconditional log here would print once per FRAME - which is how a
        // diagnostics feature turns into log spam.
        for (deren::utility::vessel::string const& seen : this->warned_features) {
            if (seen == key) {
                return;
            }
        }
        this->warned_features.emplace_back(key);
        deren::utility::log("gui: {}", message);
    }

    void runtime::set_gbuffer_debug(bool const enabled) noexcept {
        this->gbuffer_debug = enabled;
        if (enabled && ((!this->gbuffer_pipeline_mesh.has_value() && !this->gbuffer_pipeline_meshlet.has_value()) ||
                        !this->pass_ready("gbuffer-debug"))) {
            this->warn_missing_feature(
                "gbuffer-debug", "the G-buffer debug view has no effect: its pipelines were not created (see the startup log)");
        }
    }

    bool runtime::feature_available(std::string_view const name) const noexcept {
        // THE CHAIN WIRING'S ANSWER, for the same reason the table above is: "can this feature run at all this
        // session" is composed from the passes that exist and the renderer's facts, and the wiring that receives the
        // passes is the one that knows both. The overlay asks it to decide what to offer and `log_feature_status()` prints it.
        if (this->frame_wiring.feature_available == nullptr) {
            return false;
        }
        return this->frame_wiring.feature_available(this->frame_wiring.parent, this->make_feature_facts(), name);
    }

    void runtime::log_feature_status() const {
        // One line naming every optional feature, so "why does this switch do nothing?" is answerable
        // from the log alone. `on` means the pipeline exists and the feature CAN run; whether it is
        // currently switched on is the overlay's and the config's business.
        deren::utility::log("features: gbuffer-debug={} taa={} fxaa={} shadow={} clustered-lights={} visibility-buffer={}",
                            this->feature_available("gbuffer-debug") ? "on" : "UNAVAILABLE",
                            this->feature_available("taa") ? "on" : "UNAVAILABLE",
                            this->feature_available("fxaa") ? "on" : "UNAVAILABLE",
                            this->feature_available("shadow") ? "on" : "UNAVAILABLE",
                            this->feature_available("clustered") ? "on" : "UNAVAILABLE",
                            this->feature_available("visibility") ? "on" : "UNAVAILABLE");
        if ((!this->gbuffer_pipeline_mesh.has_value() && !this->gbuffer_pipeline_meshlet.has_value()) ||
            !this->pass_ready("deferred")) {
            deren::utility::log("features: the G-buffer pass or its lighting stage was not created, so NO SCENE IS DRAWN this "
                                "session (see the startup log's 'deferred lighting disabled' line)");
        }
    }

    void runtime::set_max_fps(double const fps) noexcept {
        double const clamped = fps > 0.0 ? fps : 0.0;
        // The demo calls this every frame to mirror the GUI, so an unchanged value must be a no-op:
        // re-arming the deadline here would push it back to the epoch on every frame and the limiter
        // would never wait for anything (which is exactly what the first version did).
        if (clamped == this->max_fps) {
            return;
        }
        this->max_fps = clamped;
        this->next_frame_deadline = {}; // re-arm: the first frame after a change never waits
        if (this->max_fps > 0.0) {
            deren::utility::log("runtime: frame rate limited to {:.1f} fps", this->max_fps);
        } else {
            deren::utility::log("runtime: frame rate limit removed (uncapped)");
        }
    }

    deren::utility::vessel::string runtime::cpu_timing_summary() const {
        return this->cpu_timings.summary();
    }

    // `set_unlit` IS GONE (the demo's now): it was a pure forwarder to the lighting pass's flag, and the
    // renderer's features ask the PASS for it through `active_features` - so there was never a second copy here
    // to keep, and nothing in this file read it.

    bool runtime::character_forward_ready() const noexcept {
        std::shared_lock const lock(this->access_mutex);
        return this->mesh_pipelines.contains(character_forward_pipeline_name) ||
               this->meshlet_pipelines.contains(character_forward_pipeline_name);
    }

    bool runtime::game_toon_ready() const noexcept {
        // The same question asked of the GAME model's name: the pipeline goes through the same builder, so it
        // exists exactly when the mesh stage does. `make_character_forward_frame` asks this itself rather than
        // trusting the knob.
        std::shared_lock const lock(this->access_mutex);
        return this->mesh_pipelines.contains(game_toon_pipeline_name) ||
               this->meshlet_pipelines.contains(game_toon_pipeline_name);
    }

    bool runtime::game_toon_active() const noexcept {
        // The frame's predicate, on `goo_toon_active`'s terms: the pipeline choice and any stage that has to
        // stay silent under this model must ask the same question, or a knob on without a pipeline would silence
        // the old rim and draw nothing.
        std::shared_lock const lock(this->access_mutex);
        return this->game_toon_on && (this->mesh_pipelines.contains(game_toon_pipeline_name) ||
                                      this->meshlet_pipelines.contains(game_toon_pipeline_name));
    }

    void runtime::set_toon_lookup(toon_lookup const& lookup) noexcept {
        // A SOURCE, not per-frame state: it is read while `import_scene` builds each primitive's create info, so
        // installing one AFTER an import changes nothing about what was already imported - which is what the
        // declaration says, rather than something a caller has to discover.
        this->toon_lookup_source = lookup;
    }

    void runtime::set_character_forward(bool const enabled) noexcept {
        // CPU-side only, like set_clustered_lights: the flag rides `feature_facts::character_forward_pending`,
        // which `make_feature_facts` composes per frame and the pass's `feature()` reads - so the next
        // frame's stage sees it and no in-flight recording is disturbed.
        this->character_forward_on = enabled;
        if (enabled && !(this->mesh_pipelines.contains(character_forward_pipeline_name) ||
                         this->meshlet_pipelines.contains(character_forward_pipeline_name))) {
            // The knob is on but there is no pipeline to draw with: say why rather than leaving a frame that
            // silently keeps the deferred shading (the same answer `warn_missing_feature` gives elsewhere).
            this->warn_missing_feature("character_forward",
                                       "the toon character stage has no effect: the character-forward pipeline was not created "
                                       "(see the startup log - it needs the mesh stage and the device's mesh shader feature)");
        }
    }

    void runtime::set_toon_screen_rim(float const width, float const scale, float const strength, float const r, float const g,
                                      float const b) const noexcept {
        // THE GAME CHAIN'S DEPTH RIM IS THE TARGET, not the article's contour: this setter is the captured
        // GameToon profile-on chain's knob (its only caller is main's `[render] game_toon` block), and that chain
        // draws its rim pass (`deren.engine.pass.game_toon_depth_rim`). The article's contour
        // parameters and the Goo rim's stay where they are, so this call cannot retune either of the other chains'
        // stages. The name is kept for the caller's sake: it still answers "the screen-space depth rim's shape".
        if (this->game_toon_depth_rim_pass[0] == nullptr) {
            return;
        }
        auto* const rim = static_cast<pass::game_toon_depth_rim_pass*>(this->game_toon_depth_rim_pass[0]);
        rim->set_shape(width, scale, strength);
        rim->set_colour(r, g, b);
    }

    void runtime::set_game_toon(bool const enabled) noexcept {
        // CPU-side only, on the two switches above's terms: the flag is read while the next frame's
        // `character_forward_frame` is COMPOSED, so no in-flight recording is touched.
        this->game_toon_on = enabled;
        if (enabled && !(this->mesh_pipelines.contains(game_toon_pipeline_name) ||
                         this->meshlet_pipelines.contains(game_toon_pipeline_name))) {
            // The knob is on but there is no pipeline to draw with: say why. Like goo_toon's note, this is NOT a
            // warning that the character stage is missing - with character_forward on, that stage still runs and
            // draws with the previous model, which is a valid frame and a wrong experiment.
            this->warn_missing_feature("game_toon",
                                       "the game-shader toon model has no effect: the game_toon pipeline was not created (see "
                                       "the startup log - it needs the mesh stage and the device's mesh shader feature), so "
                                       "the character stage draws with the previous chain");
        }
    }

    void runtime::set_clustered_lights(bool const enabled) noexcept {
        // CPU-side only, like set_brdf_model: the flag rides light_state's cluster_grid.w lane and
        // pace_and_acquire() copies light_state into the paced slot's buffer, so the next frame's
        // cluster dispatch and shading both see it (no in-flight buffer is touched).
        this->clustered_lights = enabled;
        if (enabled && !this->pass_ready("cluster")) {
            this->warn_missing_feature("clustered",
                                       "clustered light culling has no effect: the cluster compute pipeline was not created, "
                                       "so the shading stage loops EVERY active light instead (see the startup log)");
        }
    }

    // THE CLUSTERED-LIGHT SORT'S RESOLVER IS GONE (S3), and it needed nothing but the mechanism: its two barrier
    // BUFFERS come from the frame's resource table (per-frame-slot instance), its shared scene block from the frame services,
    // its pipeline from the PASS (its pipeline handle), its extent from the declaration's `none` rule and its push block
    // from nowhere - it has none. Its old gates are answered by the two mechanisms that answer those questions: "the
    // pipeline exists" is `pass.pipeline_handle()` (a null handle is what the generic resolution fails on), "the
    // buffers are there" is the resource table, "the scene block is there" is the shared-set rule, and "the grid was
    // computed this frame" is the pass's `frame_.cluster_count == 0` guard, which its `record` already had.

    // Tighten the directional shadow frustum to the camera's view frustum every frame. One
    // 2048^2 map cannot cover a whole scene and still resolve a thin caster: the orthographic box
    // therefore follows the camera - its xy footprint is the camera frustum's, and the depth range
    // covers the frustum corners plus every caster whose shadow column can reach the view (a wall
    // behind the camera included). The box center is snapped to the texel grid, which is what keeps
    // the shadow edges from crawling while the camera moves.
    bool runtime::instanced_world_aabb(primitive const& leaf, glm::vec3& wmin, glm::vec3& wmax) const {
        // Instanced draws have no single world AABB (primitive::has_bounds is false for them), but
        // their bounds are perfectly computable: pbr.vert uses instances[instance_base + i] as the
        // whole world matrix (push flag bit0), so the union over the instance slice of the SOURCE
        // geometry's local AABB is exact. Without this the fit had to assume "anywhere in the scene"
        // and a single instanced draw (the grid stress mode places instances outside the scene
        // bounds) both lost its shadows and coarsened everyone else's.
        if ((leaf.push.flags & 1u) == 0u || this->instance_mapped == nullptr) {
            return false;
        }
        auto const& instanced = static_cast<instanced_draw_primitive const&>(leaf);
        primitive const* const source = instanced.source;
        if (source == nullptr || !source->has_bounds || instanced.instance_count == 0) {
            return false;
        }
        std::size_t const base = leaf.push.instance_base;
        if (base + instanced.instance_count > deren::engine::instance_capacity) {
            return false; // slice outside the shared buffer: cannot read it
        }
        auto const* matrices = static_cast<glm::mat4 const*>(this->instance_mapped);
        glm::vec3 const lo = source->local_aabb_min;
        glm::vec3 const hi = source->local_aabb_max;
        wmin = glm::vec3(std::numeric_limits<float>::max());
        wmax = glm::vec3(std::numeric_limits<float>::lowest());
        for (uint32_t i = 0; i < instanced.instance_count; ++i) {
            glm::mat4 const& model = matrices[base + i];
            for (int32_t corner = 0; corner < 8; ++corner) {
                glm::vec3 const p((corner & 1) != 0 ? hi.x : lo.x, (corner & 2) != 0 ? hi.y : lo.y,
                                  (corner & 4) != 0 ? hi.z : lo.z);
                glm::vec3 const world = glm::vec3(model * glm::vec4(p, 1.0f));
                wmin = glm::min(wmin, world);
                wmax = glm::max(wmax, world);
            }
        }
        return true;
    }

    void runtime::update_shadow_frustum() {
        if (!this->shadows_enabled) {
            return;
        }
        // Refit only when the result can change: this walks every leaf and transforms 8 corners per
        // caster (tens of thousands of transforms on a heavy scene), which is exactly the cost the
        // BVH caster cull exists to avoid. The camera matrices are the fit's only inputs besides the
        // scene, so comparing them (plus the scene-changed flag) is the complete condition.
        //
        // The UNJITTERED view-projection is what this must key on and fit to: the TAA jitter is a
        // sub-pixel rendering offset, and letting it into the fit (a) misses the cache on every single
        // frame and (b) - the real bug - re-quantizes the light-space box to whole texels every frame,
        // so the shadow map's texel grid alternates between two alignments. A surface at a grazing
        // light angle then reads as shadowed in one alignment and lit in the other, and the TAA
        // history averages the flicker into a dark band across it.
        if (this->shadow_frustum_valid && !this->bvh_dirty &&
            this->shadow_fit_view_proj == this->current_ubo.view_proj_unjittered) {
            return;
        }
        this->shadow_fit_view_proj = this->current_ubo.view_proj_unjittered;
        ++this->shadow_content_version; // a refit changes the maps: every slot must render again
        this->shadow_frustum_valid = true;
        if (!(this->current_aspect > 0.0f) || this->current_ubo.proj[2][2] == 0.0f) {
            // Degenerate camera (the very first frames, before the swapchain has an extent): the
            // frustum corners would come out of an inverse of a singular matrix and the fit would be
            // garbage (measured: a light-space z span of 1631 for two unrelated scenes). Keep the
            // enable_shadows() default this frame and try again next frame.
            this->shadow_frustum_valid = false;
            return;
        }

        glm::vec3 const light_dir = glm::normalize(glm::vec3(this->light_state->light_dir));
        // ---- gather: every caster's light-space AABB, computed ONCE for all cascades ----
        // Casters outside the view still cast into it (a wall behind the camera): fitting only the
        // frustum corners clipped them and sunlight leaked through. Every scene leaf's world AABB is
        // collected here and handed to the fit, which decides per cascade which of them can reach it.
        // Geometry whose shadow cannot reach the view (e.g. the floor slab behind the camera) is left
        // out there.
        this->shadow_caster_world_boxes.clear();
        bool unbounded_caster = false;
        if (this->bound_scene != nullptr) {
            this->shadow_caster_scratch.clear();
            for (scene_tree::scene_node const& root : this->bound_scene->roots) {
                collect_leaf_primitives(root, this->shadow_caster_scratch);
            }
            this->shadow_caster_world_boxes.reserve(this->shadow_caster_scratch.size());
            for (primitive const* const leaf : this->shadow_caster_scratch) {
                if (leaf == nullptr) {
                    continue;
                }
                // THE FRAME'S STATIC SURROUND IS NOT FIT FOR (`primitive::environment`, the `[render]
                // background_glb` import): a 34 m ground disc and a backdrop dome tens of metres across would
                // drag the caster fit out to their size, and the shadow map would spend its texels on
                // geometry that cannot cast anything the camera sees. Leaving it out keeps the fit on the
                // subject - the ground still RECEIVES the subject's shadow wherever that (unchanged) fit
                // covers it, which is the only thing the surround is here for.
                if (leaf->environment || !leaf->casts_shadow) {
                    continue;
                }
                glm::vec3 wmin = {};
                glm::vec3 wmax = {};
                if (leaf->has_bounds) {
                    std::tie(wmin, wmax) = leaf->world_aabb();
                } else if (instanced_world_aabb(*leaf, wmin, wmax)) {
                    // exact bounds, computed from this leaf's instance matrices
                } else {
                    // a caster whose geometry we genuinely cannot bound: the fit falls back to the
                    // scene sphere below, which is sound but costs resolution
                    unbounded_caster = true;
                    continue;
                }
                this->shadow_caster_world_boxes.emplace_back(wmin, wmax);
            }
        }
        this->shadow_caster_boxes = shadow_fit::fit_casters(this->shadow_caster_world_boxes, light_dir, unbounded_caster);

        // ---- fit: the pure part (deren.engine.shadow_fit) ----
        shadow_fit::fit_params params = {};
        params.proj = this->current_proj_unjittered;
        params.view = this->current_ubo.view;
        params.camera_pos = glm::vec3(this->current_ubo.camera_pos);
        params.light_dir = this->light_state->light_dir;
        params.scene_center = this->shadow_scene_center;
        params.scene_radius = this->scene_extent_radius;
        params.caster_extent = this->shadow_caster_extent;
        params.cascades = this->shadow_cascades;
        params.cascade_blend = this->shadow_cascade_blend;
        params.map_size = this->shadow_map_size;
        params.unbounded_caster = unbounded_caster;
        params.log_summary = !this->shadow_cascade_logged;
        params.caster_boxes = this->shadow_caster_boxes;
        shadow_fit::fit_result const fitted = shadow_fit::fit(params);
        if (!fitted.valid) {
            this->shadow_frustum_valid = false;
            return;
        }
        this->shadow_cascade_logged = true;

        // the fit produces exactly the lanes the shader reads; the rest of the UBO is untouched
        this->light_state->light_view_proj = fitted.light_view_proj;
        this->light_state->cascade_splits =
            glm::vec4(fitted.cascade_splits[0], fitted.cascade_splits[1], fitted.cascade_splits[2], fitted.cascade_splits[3]);
        this->light_state->cascade_texel_world = glm::vec4(fitted.cascade_texel_world[0], fitted.cascade_texel_world[1],
                                                           fitted.cascade_texel_world[2], fitted.cascade_texel_world[3]);
        this->light_state->cascade_count = static_cast<float>(fitted.cascade_count);
        this->light_state->light_dir = glm::vec4(fitted.light_dir, 1.0f / static_cast<float>(this->shadow_map_size));
    }
    void runtime::set_shadow_cascades(uint32_t const cascades) noexcept {
        uint32_t const clamped = std::clamp(cascades, 1u, deren::engine::max_shadow_cascades);
        if (clamped == this->shadow_cascades) {
            return;
        }
        this->shadow_cascades = clamped;
        ++this->shadow_content_version; // a different cascade count refits the splits
        // Growing past the allocated layers has to rebuild the images; the heap slot is rewritten
        // afterwards because it stores their array view. Shrinking keeps the layers (no second
        // rebuild when the user cycles the combo, and the spare ones simply go unused).
        if (!this->shadow_images.empty() && clamped > this->shadow_allocated_layers) {
            // prepare_managed_resources drains before switching the views and heap descriptors.
            this->create_shadow_resources();
        }
        // a different cascade layout invalidates the cached fit (and the one-time density log)
        this->shadow_frustum_valid = false;
        this->shadow_cascade_logged = false;
        deren::utility::log("shadow cascades set to {}", clamped);
    }

    void runtime::set_shadow_cascade_blend(float const blend) noexcept {
        // a band wider than half a cascade would reach back into the previous one
        float const clamped = std::clamp(blend, 0.0f, 0.5f);
        if (clamped != this->shadow_cascade_blend) {
            this->shadow_frustum_valid = false;
        }
        this->shadow_cascade_blend = clamped;
        this->light_state->cascade_blend = this->shadow_cascade_blend;
    }
    void runtime::enable_shadows(glm::vec3 const& scene_center, float const scene_radius) {
        // Remember the scene extent even if shadow setup below fails: the camera far plane
        // (make_orbit_camera_ubo) needs it to keep the whole scene visible when zooming in.
        this->scene_extent_radius = scene_radius;
        // shadow caster culling (begin_recording): casters up to ~1/8 of the scene radius
        // up-light of the camera frustum can still throw a shadow into the view
        this->shadow_caster_extent = std::max(1.0f, scene_radius * 0.125f);
        // remembered for update_shadow_frustum's fallback fit (a caster without its world AABB)
        this->shadow_scene_center = scene_center;
        // a new light setup invalidates the cached fit (see update_shadow_frustum)
        this->shadow_frustum_valid = false;
        if (!this->pass_ready("shadow")) {
            deren::utility::log("shadow mapping not enabled (no shadow pipeline)");
            return;
        }
        // light UBO: orthographic light view-proj framing the scene + the light direction.
        // Fill the CPU-side mirror only - pace_and_acquire copies it into every slot's
        // light buffer as each slot is paced (nothing here touches mapped memory directly).
        // An empty scene has zero radius; give the initial CPU-side frustum a finite size.
        // Shared GPU buffers are created separately by the first frame's resource preparation.
        float const initial_radius = scene_radius > 0.0f ? scene_radius : 1.0f;
        // THE CALIBRATION LANES ARE THE CALLER'S, NOT THE BUILDER'S - the same rule the cascade fields
        // follow below. `make_directional_light_ubo` fills a FRESH struct, so whatever `set_environment`
        // packed (the sky/background mode, the environment's yaw and strength, and the backdrop colour)
        // has to be carried over: a shadow setup that runs AFTER the project calibrated the frame (the
        // managed bind does, because the scene extent it needs only exists once an asset is imported)
        // would otherwise silently put the frame back on the default procedural sky.
        glm::vec4 const environment = this->light_state->environment;
        glm::vec4 const environment_background = this->light_state->environment_background;
        *this->light_state = make_directional_light_ubo(this->sun_direction, scene_center, initial_radius,
                                                        static_cast<float>(this->shadow_map_size));
        this->light_state->environment = environment;
        this->light_state->environment_background = environment_background;
        // the cascade settings are the runtime's, not the UBO builder's: re-apply them over the defaults
        this->light_state->cascade_count =
            static_cast<float>(std::clamp(this->shadow_cascades, 1u, deren::engine::max_shadow_cascades));
        this->light_state->cascade_blend = this->shadow_cascade_blend;
        // respect the current GUI toggle: the flag in the slot's buffer tells pbr.frag whether
        // the depth map was rendered this frame
        this->light_state->shadow_enabled = this->shadow_enabled ? 1.0f : 0.0f;
        this->shadows_enabled = true;
        deren::utility::log("shadow mapping enabled: light frustum center ({:.2f}, {:.2f}, {:.2f}), radius {:.2f}",
                            scene_center.x, scene_center.y, scene_center.z, scene_radius);
    }

    void runtime::set_rt_shadows(bool const enabled) noexcept {
        this->rt_shadows = enabled;
        // The lighting stage reads this from the light UBO, so the flag has to be settled before the
        // next frame's paced write - which is why it is set here rather than recomputed per frame. The
        // device check and the pipeline check are folded in: a request that cannot be honoured leaves the
        // cascaded shadow maps running, and the shader never even looks at the visibility image.
        this->light_state->rt_shadows =
            (enabled && this->pass_ready("rt_shadow") && runtime_detail::ray_query_available_of(this->rhi_face())) ? 1.0f
                                                                                                                   : 0.0f;
    }

    void runtime::set_rt_reflections(bool const enabled) noexcept {
        this->rt_reflections = enabled;
        // A fresh enable starts with undefined history: the first denoised frame must not read the previous
        // enable's images (and a resize already recreated them with undefined contents).
        this->reflection_denoise_history_valid.fill(false);
        if (this->deferred_pass[0] != nullptr) {
            this->deferred_pass[0]->set_rt_reflections(enabled && this->rt_reflections_active());
            this->deferred_pass[0]->set_rt_reflection_strength(this->rt_reflection_strength);
        }
    }

    void runtime::set_rt_reflection_samples(uint32_t const samples) noexcept {
        this->rt_reflection_samples = std::clamp<uint32_t>(samples, 1u, 4u);
        if (this->rt_reflection_pass[0] != nullptr) {
            this->rt_reflection_pass[0]->set_rt_reflection_samples(this->rt_reflection_samples);
        }
        // THE DENOISER MUST COVER WHAT THE TRACER PRODUCES. AMD's stages filter roughness < 0.2 by default;
        // with more than one traced ray the tracer reaches 0.55, so widen the band by exactly that much. One
        // sample keeps 0.2, which is what preserves the pre-sampling output byte for byte.
        float const denoise_roughness = this->rt_reflection_samples > 1u ? 0.55f : 0.2f;
        for (pass::reflection_denoise_pass* denoise : this->reflection_denoise_pass) {
            if (denoise != nullptr) {
                denoise->set_max_roughness(denoise_roughness);
            }
        }
    }

    void runtime::set_rt_reflection_whitelist(bool const cloth, float const strength,
                                              deren::utility::vessel::string materials) {
        this->rt_reflection_cloth = cloth;
        this->rt_reflection_strength = std::clamp(strength, 0.0f, 1.0f);
        this->rt_reflection_materials = std::move(materials);
        if (this->deferred_pass[0] != nullptr) {
            this->deferred_pass[0]->set_rt_reflection_strength(this->rt_reflection_strength);
        }
    }

    bool runtime::rt_reflection_material_matches(std::string_view const material_name,
                                                 uint32_t const toon_family) const noexcept {
        if (this->rt_reflection_cloth && toon_family == 6u) {
            return true; // the loader's `cloth` family: dresses, coats, trousers, shoes, gloves
        }
        std::string_view const list(this->rt_reflection_materials.data(), this->rt_reflection_materials.size());
        auto const lower = [](char const c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        // Comma-separated case-insensitive substrings. Kept simple on purpose: this is an art-directed
        // whitelist, not a pattern language, and a name the list does not match is simply not reflective.
        for (std::size_t begin = 0; begin < list.size();) {
            std::size_t end = list.find(',', begin);
            if (end == std::string_view::npos) {
                end = list.size();
            }
            std::string_view pattern = list.substr(begin, end - begin);
            while (!pattern.empty() && (pattern.front() == ' ' || pattern.front() == '\t')) {
                pattern.remove_prefix(1);
            }
            while (!pattern.empty() && (pattern.back() == ' ' || pattern.back() == '\t')) {
                pattern.remove_suffix(1);
            }
            if (!pattern.empty() && pattern.size() <= material_name.size()) {
                for (std::size_t at = 0; at + pattern.size() <= material_name.size(); ++at) {
                    bool same = true;
                    for (std::size_t i = 0; i < pattern.size(); ++i) {
                        if (lower(material_name[at + i]) != lower(pattern[i])) {
                            same = false;
                            break;
                        }
                    }
                    if (same) {
                        return true;
                    }
                }
            }
            begin = end + 1;
        }
        return false;
    }

    void runtime::set_rt_mask_bake(bool const enabled) noexcept {
        // Read once, when the structures are built (see ray_tracing::structure_set::build): the bake is startup
        // work and the structures are built once, so this can only be settled before the first traced frame.
        this->rt_mask_bake = enabled;
    }

    void runtime::set_rt_skin_bake(bool const enabled) noexcept {
        // Unlike the mask bake this is read EVERY frame (the pass runs per frame), so it can be toggled at
        // any time: turning it off leaves the structures with the last pose the pass wrote, which is the
        // A/B's whole point - the traced shadow either follows the animation or it does not.
        this->rt_skin_bake = enabled;
    }

    void runtime::set_visibility_buffer(bool const enabled) noexcept {
        // FLAG ONLY: the lane decision is taken per frame (see visibility_frame_admission), because whether the
        // visibility path can carry THIS frame is a property of the frame's leaves and not of the switch. A
        // request the session cannot honour is still worth saying once here - the fallback line would otherwise
        // only appear at the first frame, far from the switch that caused it.
        this->visibility_buffer_on = enabled;
        if (enabled && !this->visibility_available()) {
            this->warn_missing_feature("visibility", "the visibility buffer has no effect: the raster or the resolve pipeline "
                                                     "was not created (see the startup log)");
        }
    }

    void runtime::set_subtilis(bool const enabled) noexcept {
        this->subtilis_on = enabled;
        this->subtilis_logged = false;
        this->subtilis_histories.clear();
    }
    void runtime::set_subtilis_error_px(float value) noexcept {
        this->subtilis_error_px = std::isfinite(value) && value > 0 ? value : 1.f;
        this->subtilis_histories.clear();
    }
    void runtime::set_subtilis_hysteresis(bool enabled) noexcept {
        this->subtilis_hysteresis = enabled;
        this->subtilis_histories.clear();
    }
    void runtime::set_subtilis_gpu_cut(bool enabled) noexcept {
        this->subtilis_gpu_cut = enabled;
    }
    void runtime::set_subtilis_page_upload_bytes(std::uint64_t const value) noexcept {
        constexpr auto minimum = static_cast<std::uint64_t>(subtilis::page_arena_pool::slot_bytes);
        this->subtilis_page_upload_budget = std::clamp(value, minimum, subtilis::page_arena_pool::max_bytes);
    }
    void runtime::set_subtilis_resident_page_bytes(std::uint64_t const value) noexcept {
        constexpr auto minimum = static_cast<std::uint64_t>(subtilis::page_arena_pool::slot_bytes);
        this->subtilis_resident_page_budget = std::clamp(value, minimum, subtilis::page_arena_pool::max_bytes);
    }

    void runtime::set_software_raster(bool const enabled) noexcept {
        this->software_raster_on = enabled;
    }

    void runtime::set_software_raster_threshold_px(float const value) noexcept {
        this->software_raster_threshold_px = std::isfinite(value) && value > 0.f ? value : 1.f;
    }

    bool runtime::visibility_available() const noexcept {
        // BOTH halves are required: the raster writes the ids (and the depth the resolve reconstructs against),
        // the resolve is the only consumer, so either missing means the path cannot produce a G-buffer at all.
        return this->visibility_raster != nullptr && this->visibility_raster->has_pipeline() &&
               this->visibility_resolve != nullptr && this->visibility_resolve->has_pipeline();
    }

    bool runtime::software_raster_available() const noexcept {
        return this->software_raster_resources_ready && this->software_visibility != nullptr &&
               this->software_visibility->ready() && this->software_merge != nullptr && this->software_merge->ready();
    }

    bool runtime::rt_shadows_available() const noexcept {
        return this->ray_query_available && this->pass_ready("rt_shadow");
    }

    bool runtime::rt_reflections_available() const noexcept {
        return this->ray_query_available && this->pass_ready("rt_reflection");
    }

    bool runtime::rt_structures_wanted() const noexcept {
        // The traced sun and the reflection pass are the two consumers of a top level structure: the binding is
        // written whenever either is wanted, whether or not the traced branch runs.
        return runtime_detail::ray_query_available_of(this->rhi_face()) && (this->rt_shadows || this->rt_reflections);
    }

    bool runtime::rt_shadows_active() const noexcept {
        return this->rt_shadows && runtime_detail::ray_query_available_of(this->rhi_face());
    }

    bool runtime::rt_reflections_active() const noexcept {
        return this->rt_reflections && runtime_detail::ray_query_available_of(this->rhi_face());
    }

    // =============================================================================================
    // THE STRUCTURE PHASE'S SEAM (see deren.engine.ray_tracing): what this renderer hands the phase, and the four
    // hooks that let the phase drive the two jobs this class still runs.
    // =============================================================================================

    ray_tracing::build_inputs runtime::make_structure_inputs() const noexcept {
        // THE FIVE THINGS THE PHASE CANNOT GET ITSELF, and nothing else: the geometry the BLAS/TLAS may
        // contain (ALL mesh leaves, not the shadow caster subset: the per-instance mask decides RT shadow vs
        // reflection per frame), the material table the alphaMode MASK rule reads - as a span, so an
        // out-of-range index is a size check rather than arithmetic on a mapped pointer - the two knobs, and
        // the two jobs.
        auto const* const materials = static_cast<material_record const*>(this->material_mapped);
        return ray_tracing::build_inputs{
            .casters = this->rt_casters,
            .materials = materials != nullptr ? std::span<material_record const>(materials, this->material_count)
                                              : std::span<material_record const>{},
            .mask_bake = this->rt_mask_bake,
            .skin_bake = this->rt_skin_bake,
            .hooks =
                ray_tracing::bake_hooks{
                    .parent = const_cast<runtime*>(this),
                    .mask_ready = &runtime::structure_mask_ready,
                    .record_mask_bake = &runtime::structure_record_mask_bake,
                    .skin_ready = &runtime::structure_skin_ready,
                    .record_skin = &runtime::structure_record_skin,
                },
        };
    }

    bool runtime::structure_mask_ready(void* const parent) noexcept {
        return static_cast<runtime*>(parent)->mask_bake.ready();
    }

    namespace {
        /// Push @p bytes and then @p lanes index lanes (see runtime::push_stage_block). The three endpoints differ
        /// only in that count, because a stage's shader declares exactly as many lanes as it reads: the post chain
        /// three (its source slot included), everything else two, the mask bake none.
        bool push_with_lanes(uint32_t const frame_slot, uint32_t const image_index, recording_target const& target,
                             std::span<std::byte const> const bytes, uint32_t const extra_lane, std::size_t const lanes) {
            constexpr std::size_t window = 256; // capacity of the engine's packed stage-parameter block
            deren::utility::vessel::array<std::byte, window> staging = {};
            std::size_t const lane_bytes = lanes * sizeof(uint32_t);
            if (bytes.size() + lane_bytes > staging.size()) {
                deren::utility::log("heap push: a block of {} B plus {} index lanes does not fit the push-data window",
                                    bytes.size(), lanes);
                return false;
            }
            if (!bytes.empty()) {
                std::memcpy(staging.data(), bytes.data(), bytes.size());
            }
            deren::utility::vessel::array<uint32_t, 3> const indices = {frame_slot, image_index, extra_lane};
            std::memcpy(staging.data() + bytes.size(), indices.data(), lane_bytes);
            return target.get() != nullptr &&
                   target.get()->push_constants(0u, std::span<std::byte const>(staging.data(), bytes.size() + lane_bytes)) ==
                       rhi::error::ok;
        }
    } // namespace

    // THE PASS LAYER still records into the frame's command buffer (its publishers speak resolved_io), so this
    // thin spelling adapts a contract buffer the caller created to the environment target the shared implementation takes.
    bool runtime::push_pass_stage_block(void* const parent, rhi::command_buffer& commands,
                                        std::span<std::byte const> const bytes, uint32_t const extra_lane) {
        return runtime::push_stage_block(parent, recording_target(commands), bytes, extra_lane);
    }

    bool runtime::push_stage_block(void* const parent, recording_target const& target, std::span<std::byte const> const bytes,
                                   uint32_t const extra_lane) {
        // THE INDICES ARE APPENDED HERE, and that placement is the whole trick: the renderer knows the frame slot and
        // the swapchain image, a pass knows neither, and a converted stage's shader declares them as its block's
        // LAST two fields (see source/shaders/heap_slots.glsl). Doing it here is what keeps every pass's push struct - and
        // its static_assert on the size - untouched. The optional third lane is the post chain's source slot,
        // which only that chain's passes can name.
        runtime* const self = static_cast<runtime*>(parent);
        // THE THIRD LANE IS RESOLVED INTO A SLOT HERE, because it is the one fact that needs both sides: a post
        // stage knows WHICH source it reads (0 = the HDR target every post chain starts from, N > 0 = bloom level
        // N - 1, which is what a downsample at level N reads), and the renderer knows WHERE the grid puts those
        // images. Neither half is useful to the other, which is why the lane crosses here. The shader indexes
        // `post_source_texture[pc.post_source_slot]` with an ABSOLUTE slot, so the image index is added here too -
        // and the per-level stride is heap_image_capacity, the same 8 slots every per-swapchain-image array is
        // spaced by.
        uint32_t const source_slot = extra_lane == 0u
                                         ? deren::engine::render_layout::heap_slots::post_color + self->current_image_index
                                         : deren::engine::render_layout::heap_slots::bloom_l0 +
                                               (extra_lane - 1u) * deren::engine::render_layout::heap_image_capacity +
                                               self->current_image_index;
        return push_with_lanes(self->frame_ring().position(), self->current_image_index, target, bytes, source_slot, 3u);
    }

    bool runtime::push_scene_stage_block(void* const parent, recording_target const& target,
                                         std::span<std::byte const> const bytes, uint32_t const extra_lane) {
        // THE THIRD LANE CROSSES VERBATIM HERE, unlike push_stage_block's post-chain slot. A scene stage declares
        // frame_slot, image_index and its spare lane; that lane is not a heap index and must not be resolved
        // against the bloom levels. The shadow session still uses push_stage_block: its shader ignores the lane.
        runtime* const self = static_cast<runtime*>(parent);
        return push_with_lanes(self->frame_ring().position(), self->current_image_index, target, bytes, extra_lane, 3u);
    }

    bool runtime::push_index_block(void* const parent, rhi::command_buffer& command_buffer,
                                   std::span<std::byte const> const bytes, uint32_t const extra_lane) {
        runtime* const self = static_cast<runtime*>(parent);
        return push_with_lanes(self->frame_ring().position(), self->current_image_index, recording_target(command_buffer),
                               bytes, extra_lane, 2u);
    }

    bool runtime::push_software_block(void* const parent, rhi::command_buffer& commands, std::span<std::byte const> const bytes,
                                      uint32_t const mode) {
        auto* self = static_cast<runtime*>(parent);
        return push_with_lanes(self->frame_ring().position(), self->current_image_index, recording_target(commands), bytes,
                               mode, 3u);
    }

    bool runtime::push_raw_block(void* const /*parent*/, rhi::command_buffer& command_buffer,
                                 std::span<std::byte const> const bytes) {
        // This synchronous push copies neither the bytes nor the command buffer. Passing a shared_object
        // would allocate a control block for every item in both raster passes.
        return command_buffer.push_constants(0u, bytes) == rhi::error::ok;
    }

    bool runtime::push_raw_block(void* const /*parent*/, rhi::command_recorder& command_buffer,
                                 std::span<std::byte const> const bytes) {
        return command_buffer.push_constants(0u, bytes) == rhi::error::ok;
    }

    // ---- the MESH session's endpoints (docs/mesh_shaders.md step 1): what a draw without an input assembler
    //      needs and only the device can answer. ----

    std::uintptr_t runtime::mesh_buffer_address(void* const parent, rhi::buffer const& buffer) {
        runtime* const self = static_cast<runtime*>(parent);
        // THE HOOK TAKES A CONTRACT BUFFER (render_environment's note says why: the primitive's geometry is
        // `unique_object` members now, and a hook that demanded a raw handle would force every primitive to keep
        // one - i.e. to keep reaching into the backend for exactly what this migration removes).
        //
        // A buffer carries an address only when it was created with `buffer_flag::device_address`, which the
        // primitive upload asks for unconditionally - so a zero here is "this backend cannot serve addresses",
        // and the caller reports the caster rather than drawing from address 0.
        return self->buffer_address(buffer);
    }

    bool runtime::push_geometry_block(void* const /*parent*/, recording_target const& target, uint32_t const offset,
                                      std::span<std::byte const> const bytes) {
        // A raw push at an offset the STAGE declares (see mesh_geometry_offset): the block `push_stage_block` sends
        // already ends with the three heap index lanes, so the geometry lanes of a mesh stage's block cannot ride
        // along with it - they are appended after them, which is a second push rather than a second block.
        // The recorder validates its state, parameter range and any protected pipeline fields.
        return target.get() != nullptr && target.get()->push_constants(offset, bytes) == rhi::error::ok;
    }

    bool runtime::draw_mesh_tasks(void* const parent, recording_target const& target, uint32_t const groups_x,
                                  uint32_t const groups_y, uint32_t const groups_z) {
        runtime* const self = static_cast<runtime*>(parent);
        // THE CONTRACT VERB RECORDS IT (abi 26's sibling - the verb has existed since abi 15): the two
        // `vkCmdDrawMeshTasks*` entry points are the BACKEND's, resolved at ITS startup and reached through
        // `draw_mesh_tasks()` / `draw_mesh_tasks_indirect()`. The engine used to resolve the same two pointers
        // again, call them with a native handle read back out of `command_buffer` (`native_handle()`), and
        // keep two `PFN_` members valid to do it - a second resolution of one entry point, and the raw-handle
        // escape that this whole effort removes.
        //
        // THE GATE IS THE CAPABILITY, ASKED THROUGH THE ABILITY THAT PROVIDES IT (it used to be "is my PFN null",
        // which is the same question asked of a copy): a dispatch that cannot be recorded draws NOTHING, which
        // is the picture a caster with no geometry produces - and it is logged, so it cannot pass unnoticed.
        if (!runtime_detail::mesh_shader_available_of(self->rhi_face())) {
            deren::utility::log("mesh dispatch: this device cannot run a mesh pipeline, so the dispatch was skipped");
            return false;
        }
        target.draw_mesh_tasks(groups_x, groups_y, groups_z);
        return true;
    }

    // THE INDIRECT DISPATCH (docs/mesh_shaders.md step 3, second mechanism): the three counts travel through a
    // buffer, at the primitive's slot, so a COMPUTE culling pass can rewrite them later without the recording
    // path changing. The counts written here are exactly the ones the direct call would have carried, which is why
    // the frame must not move - and why the acceptance is the byte-identical gate PLUS a forced probe.
    //
    // IT ANSWERS RATHER THAN ASSERTS when the route is unavailable, and the reasons are all logged once: a silent
    // fall-back is a seam nobody tests, which is exactly how the first version of this (entry point resolved,
    // buffer never bound) went unnoticed for a whole round.
    bool runtime::draw_mesh_tasks_indirect(void* const parent, recording_target const& target, uint32_t const command_slot,
                                           uint32_t const groups_x, uint32_t const groups_y, uint32_t const groups_z) {
        runtime* const self = static_cast<runtime*>(parent);
        auto const direct = [&] {
            self->mesh_indirect_direct_fallbacks.fetch_add(1u, std::memory_order_relaxed);
            return runtime::draw_mesh_tasks(parent, target, groups_x, groups_y, groups_z);
        };
        if (!runtime_detail::mesh_shader_available_of(self->rhi_face()) || self->mesh_indirect_mapped == nullptr ||
            !self->mesh_indirect_buffer) {
            if (!self->mesh_indirect_route_logged) {
                self->mesh_indirect_route_logged = true;
                deren::utility::log("mesh indirect: the device {}, the argument buffer is {}, the mapping {} - the meshlet "
                                    "dispatches go through the DIRECT call",
                                    runtime_detail::mesh_shader_available_of(self->rhi_face()) ? "can run mesh pipelines"
                                                                                               : "cannot run mesh pipelines",
                                    static_cast<bool>(self->mesh_indirect_buffer) ? "bound" : "missing",
                                    self->mesh_indirect_mapped != nullptr ? "present" : "missing");
            }
            return direct();
        }
        // A slot IS a meshlet record index plus its command class, so one past the table's two classes is impossible -
        // and answered rather than trusted, because the command would make the GPU read whatever follows the table.
        if (command_slot >= runtime::mesh_command_capacity) {
            if (!self->mesh_indirect_conflict_logged) {
                self->mesh_indirect_conflict_logged = true;
                deren::utility::log(
                    "mesh indirect: slot {} is past the command table ({} records) - the dispatch goes through the DIRECT call",
                    command_slot, runtime::mesh_command_capacity);
            }
            return direct();
        }
        auto* const commands = static_cast<rhi::mesh_task_command*>(self->mesh_indirect_mapped);
        // THE WRITE IS UNCONDITIONAL, and that is a measured decision rather than a shortcut. A slot belongs to one
        // primitive, and every writer of it writes the SAME bytes: the group count is the primitive's meshlet run
        // (cut once, at import) and the instance count is set when the draw primitive is created - so the shadow
        // pass's parallel cascades and the G-buffer pass all write one command, and identical concurrent stores
        // converge on it whatever the interleaving. The GPU reads the record long after recording ends (and the
        // frame-slot wait is what says the previous frame's read is over), so a torn read is not a case that exists.
        //
        // A COMPARE-AND-FALL-BACK GUARD WAS TRIED AND REMOVED: it read the slot first, and with the shadow pass's
        // cascades recording in parallel it saw another thread's half-finished store, reported "slot 0 already has
        // 4x1x1 and this dispatch wants 4x1x1" (the two counts are re-read for the log, which is why they printed
        // equal) and sent one dispatch per frame down the DIRECT call. The invariant above makes the check
        // impossible to write without that race, and it would hide the seam rather than protect it.
        //
        // IF THE COUNTS EVER BECOME PER-FRAME (an animated instance count, say), this slot is the wrong key: it
        // needs one command per (frame, draw) instead of per primitive, which is exactly what the COMPUTE culling
        // pass this seam exists for will write.
        commands[static_cast<std::size_t>(self->frame_ring().position()) * runtime::mesh_command_capacity + command_slot] =
            rhi::mesh_task_command{.groups_x = groups_x, .groups_y = groups_y, .groups_z = groups_z};
        uint64_t const offset =
            static_cast<uint64_t>(self->frame_ring().position() * runtime::mesh_command_capacity + command_slot) *
            rhi::mesh_task_command_size;
        // THE RECORD'S LAYOUT AND SIZE ARE THE CONTRACT'S, and the call is the contract's verb: `mesh_task_command`
        // is what was written above, `mesh_task_command_size` is the stride, and the buffer is the handle this
        // class already created. The native triple this used to pass (`native_handle(command_buffer)`, the derived
        // `VkBuffer`, `sizeof(VkDrawMeshTasksIndirectCommandEXT)`) is gone.
        if (rhi::error const recorded =
                target.draw_mesh_tasks_indirect(*self->mesh_indirect_buffer, offset, 1u, rhi::mesh_task_command_size);
            recorded != rhi::error::ok) {
            // THE VERB ANSWERS RATHER THAN ASSERTS, and the answer is honoured: the capability check above says
            // the device CAN, so a refusal here is a backend/provenance problem - announced once, then the
            // dispatch goes down the direct call rather than being lost.
            if (!self->mesh_indirect_route_logged) {
                self->mesh_indirect_route_logged = true;
                deren::utility::log("mesh indirect: the backend refused the indirect record ({}) - the meshlet dispatches go "
                                    "through the DIRECT call",
                                    static_cast<std::uint32_t>(recorded));
            }
            return direct();
        }
        self->mesh_indirect_dispatches.fetch_add(1u, std::memory_order_relaxed);
        if (!self->mesh_indirect_route_logged) {
            self->mesh_indirect_route_logged = true;
            deren::utility::log(
                "mesh indirect: the meshlet dispatches go through the contract's draw_mesh_tasks_indirect (argument buffer "
                "bound, {} records per frame in flight - two command classes - a slot is the primitive's meshlet_base)",
                runtime::mesh_command_capacity);
        }
        return true;
    }

    // ---- THE HOST'S SIDE OF MESHLET CULLING (docs/mesh_shaders.md step 3, the culling's cheapest stage) ----
    // The camera's `proj * view`, for the recording path's frustum test: the same matrix the stage computes from the
    // camera UBO, taken from the frame's snapshot so the cull and the draw agree about where the camera is.
    bool runtime::meshlet_view_proj(void* const parent, float* const out16) {
        runtime const* const self = static_cast<runtime const*>(parent);
        if (out16 == nullptr) {
            return false;
        }
        std::memcpy(out16, &self->current_ubo.view_proj_unjittered, sizeof(glm::mat4));
        return true;
    }

    // THIS FRAME'S COMPACTED RUN of a primitive's surviving meshlets. The layout is the shared table's, one frame
    // lane apart, so a workgroup id selects the i-th SURVIVOR directly - and the entry point needs no second lookup.
    // ---- THE VISIBILITY PATH'S FRAME ADMISSION (visibility-buffer v0.5) ------------------------------
    // THE WHOLE FRAME OR NOTHING: this scan returns the FIRST clause that refuses the frame, and the record step
    // then records the OLD geometry lane for EVERY leaf. The clauses live in deren::engine::visibility (pure, and
    // unit-tested there); this function holds the FACTS, i.e. which primitive field each clause reads.
    std::uint32_t runtime::material_flags_of(primitive const& leaf) const noexcept {
        if (this->material_mapped == nullptr || leaf.push.material_index.value >= this->material_count) {
            return 0u;
        }
        return static_cast<material_record const*>(this->material_mapped)[leaf.push.material_index.value].flags;
    }

    deren::engine::visibility::admission runtime::visibility_frame_admission(bool const graph_frame) const noexcept {
        namespace vis = deren::engine::visibility;
        if (!this->visibility_buffer_on) {
            return vis::admission::disabled;
        }
        if (!this->visibility_available()) {
            return vis::admission::no_pipeline;
        }
        if (!graph_frame) {
            return vis::admission::no_scene; // no graph-recordable scene: there is no G-buffer lane to replace
        }
        if (this->frame_visible.empty()) {
            return vis::admission::no_draws; // the old lane's clear IS the frame; nothing to capture
        }
        // THE TOON RE-SHADING STAGE NO LONGER REFUSES THE FRAME (item 1 measured to the root cause): it draws the
        // opaque leaves a SECOND time with an EXACT depth-EQUAL test, and v0.6 saw that test reject a third of the
        // frame - which turned out to be the visibility mesh shader spelling the clip position as a precomputed
        // `world * (view * proj)` product (1-2 ULP NEARER than the toon pipeline's nested form, measured by a depth
        // readback on 184,782 pixels, 100% one direction). With the mesh shader spelling it the same way the two
        // stages' depth is BIT-IDENTICAL and EQUAL passes as the design intended. The clause is gone; the enum
        // value stays as the name older logs used.
        bool const material_table_ready = this->material_mapped != nullptr;
        std::uint32_t item = 0;
        for (primitive const* const leaf : this->frame_visible) {
            if (leaf == nullptr) {
                return vis::admission::missing_geometry; // a null leaf has no item to write
            }
            vis::leaf_admission_facts facts{
                .default_pipeline = leaf->pipeline_name.empty(),
                .instanced = (leaf->push.flags & 1u) != 0u,
                .deforming = leaf->push.skin_base != 0u || leaf->push.morph_targets != 0u,
                .has_vertex_buffer = static_cast<bool>(leaf->vertex_buffer),
                .has_index_buffer = static_cast<bool>(leaf->index_buffer),
                .has_meshlets = leaf->meshlet_count != 0u,
                .material_index_valid = material_table_ready && leaf->push.material_index.value < this->material_count,
                .material_flags = this->material_flags_of(*leaf),
                .meshlet_count = leaf->meshlet_count,
                .item_index = item,
                .vertex_stride = leaf->vertex_stride,
            };
            vis::admission const verdict = vis::admit_leaf(facts);
            if (!vis::admitted(verdict)) {
                return verdict;
            }
            ++item;
        }
        return vis::admission::admitted;
    }

    // =============================================================================================
    // THE PHASE-B CULL LANE'S HOST HALF (M3 phase B1, spec §4.3, §9.1/§9.2)
    //
    // Three things live here, and each one has a contract the CPU reference already states:
    //   - the SCENE SNAPSHOT capture + the byte-exact gate (`hzb_scene_gate`) that decides whether this frame's
    //     depth is byte-identical to the depth the history HZB was built from;
    //   - the per-frame bookkeeping the lane needs (the item count, the stats reset, the once-per-session lines);
    //   - the probe's history-lane copies, which must be recorded INSIDE the cull lane (before this frame's build
    //     overwrites the same lane) - the one place a copy of the DATA THE CULL READ can still be taken.
    // =============================================================================================

    namespace {
        namespace hzb = deren::engine::visibility::hzb;

        /// one visible leaf's model matrix as the gate's bit snapshot takes it (the push block's bytes)
        [[nodiscard]] hzb::hzb_matrix_bits hzb_model_bits_of(primitive const& leaf) noexcept {
            return hzb::hzb_matrix_bits_of(std::span<float const>(&leaf.push.model[0][0], 16u));
        }

        /// the number of bytes one frame slot's lane of a table occupies, for the probe copies
        [[nodiscard]] std::uint64_t hzb_lane_bytes(rhi::buffer const& buffer, std::uint32_t const slot_count) noexcept {
            return slot_count == 0u ? 0u : buffer.size() / slot_count;
        }
    } // namespace

    void runtime::capture_hzb_current_scene() {
        // THE CAMERA IS THE SAME SNAPSHOT THE BUILD SHADER WRITES INTO THE HEADER: `current_ubo.view/proj` are the
        // exact bytes the frame's camera lane holds (the build shader copies them from there), so a byte compare
        // against the saved snapshot is the gate's "the old depth IS this frame's depth" claim (§9.2).
        this->hzb_current_view = hzb::hzb_matrix_bits_of(std::span<float const>(&this->current_ubo.view[0][0], 16u));
        this->hzb_current_proj = hzb::hzb_matrix_bits_of(std::span<float const>(&this->current_ubo.proj[0][0], 16u));
        // THE ORDER IS THE FRAME'S: `frame_visible` is the order the visibility lane records/publishes items in,
        // and the gate holds the SAVED list to the same order (an order-only change is a different frame, because the
        // cull's item indices are the ones the raster dispatches).
        this->hzb_current_items.clear();
        this->hzb_current_items.reserve(this->frame_visible.size());
        for (primitive const* const leaf : this->frame_visible) {
            if (leaf == nullptr) {
                continue; // the admission scan refuses a null leaf; the snapshot never sees one
            }
            this->hzb_current_items.push_back(
                hzb::hzb_scene_item{reinterpret_cast<std::uintptr_t>(leaf), hzb_model_bits_of(*leaf)});
        }
        this->hzb_current_scene_captured = true;
    }

    void runtime::save_hzb_source_scene() {
        if (!this->hzb_current_scene_captured) {
            return;
        }
        std::uint32_t const slot = this->frame_ring().position();
        this->hzb_source_view[slot] = this->hzb_current_view;
        this->hzb_source_proj[slot] = this->hzb_current_proj;
        this->hzb_source_items[slot].assign(this->hzb_current_items.begin(), this->hzb_current_items.end());
        this->hzb_source_valid[slot] = true;
        // §9.1's data-validity flag: this lane now holds a pyramid THIS extent/scene built, so the next use of the
        // slot may test against it - which is exactly what the gate then has to confirm byte for byte.
        this->hzb_valid[slot] = true;
    }

    bool runtime::hzb_scene_gate_open() const noexcept {
        std::uint32_t const slot = this->frame_ring().position();
        if (!this->hzb_valid[slot] || !this->hzb_source_valid[slot] || !this->hzb_current_scene_captured) {
            return false;
        }
        hzb::hzb_scene_snapshot const previous{this->hzb_source_view[slot], this->hzb_source_proj[slot],
                                               this->hzb_source_items[slot]};
        hzb::hzb_scene_snapshot const current{this->hzb_current_view, this->hzb_current_proj, this->hzb_current_items};
        if (this->hzb_recovery_enabled) {
            return hzb::hzb_recovery_gate(previous, current, this->scene_extent_radius, this->hzb_recovery_limits);
        }
        return hzb::hzb_scene_gate(previous, current);
    }

    std::string_view runtime::hzb_scene_gate_closed_reason() const noexcept {
        std::uint32_t const slot = this->frame_ring().position();
        if (!this->hzb_valid[slot] || !this->hzb_source_valid[slot]) {
            return "no history HZB has been built in this frame slot yet (the first frames, or after a resize)";
        }
        if (this->hzb_recovery_enabled) {
            return "camera motion/projection is invalid or exceeds configured history-prediction limits; draw complete single "
                   "pass";
        }
        if (this->hzb_source_view[slot] != this->hzb_current_view || this->hzb_source_proj[slot] != this->hzb_current_proj) {
            return "the camera's view/projection is not byte-identical to the one that built the history HZB (camera motion, "
                   "or TAA jitter in proj)";
        }
        if (this->hzb_source_items[slot].size() != this->hzb_current_items.size()) {
            return "the frame's visible item list changed length since the history HZB was built";
        }
        for (std::size_t index = 0u; index < this->hzb_current_items.size(); ++index) {
            auto const& previous = this->hzb_source_items[slot][index];
            auto const& current = this->hzb_current_items[index];
            if (previous.leaf != current.leaf) {
                return "the frame's visible item list changed identity since the history HZB was built";
            }
            if (previous.model != current.model) {
                return "a visible item's model matrix changed since the history HZB was built";
            }
        }
        return "the frame is not byte-identical to the one that built the history HZB";
    }

    bool runtime::evaluate_hzb_cull_lane(std::uint32_t const item_count) {
        this->hzb_recovery_active_frame = false;
        this->hzb_cull_active_frame = false;
        this->hzb_cull_item_count = 0;
        this->hzb_cull_candidate_total = 0;
        // ---- §9.1's whole-frame admission, this phase's clauses (the frame-level ones - a visibility-lane frame -
        // are the caller's, runtime.post_graph.cpp): both env gates, the pipeline, the three fixed-size tables and
        // their heap descriptors. A false here prunes the lane and the graph keeps today's nodes. ----
        if (!this->hzb_cull_enabled || this->hzb_cull_failed || this->hzb_cull == nullptr || !this->hzb_cull->ready()) {
            return false;
        }
        if (!this->hzb_resources_ready || !this->hzb_cull_resources_ready || this->hzb_items_mapped == nullptr ||
            this->hzb_results_mapped == nullptr) {
            return false;
        }
        if (item_count == 0u || item_count > pass::hzb_cull_item_capacity) {
            return false; // §8.3: an empty frame records no dispatch, and an oversized item table is the admission's refusal
        }
        if (this->hzb_recovery_enabled &&
            (this->hzb_recovery_failed || this->hzb_recovery == nullptr || !this->hzb_recovery->ready() ||
             this->visibility_recovery == nullptr || !this->visibility_recovery->has_pipeline())) {
            return false;
        }
        // ---- THE BYTE-EXACT STATIC GATE (§9.2), the phase's whole correctness argument: cull only when this
        // frame's camera and visible-item list are the ones that built the history HZB, so the old depth IS this
        // frame's depth and the conservative test's prediction is a fact rather than a prediction. ----
        this->capture_hzb_current_scene();
        if (!this->hzb_scene_gate_open()) {
            // TWO once-per-session lines, because the two closes mean different things: the first frames have no
            // history yet (the expected warm-up, §9.3), while a close WITH history present is the real phase-B
            // decision (the camera or an item moved) - so a moving camera logs the second one and never "gate open".
            bool const history_present =
                this->hzb_valid[this->frame_ring().position()] && this->hzb_source_valid[this->frame_ring().position()];
            if (!history_present && !this->hzb_cull_gate_closed_logged) {
                this->hzb_cull_gate_closed_logged = true;
                deren::utility::log("hzb cull: the {} gate is CLOSED this frame ({}) - keep the complete single-pass path",
                                    this->hzb_recovery_enabled ? "prediction" : "static", this->hzb_scene_gate_closed_reason());
            } else if (history_present && !this->hzb_cull_gate_pruned_logged) {
                this->hzb_cull_gate_pruned_logged = true;
                deren::utility::log("hzb cull: the {} gate is CLOSED with history ({}) - keep the complete single-pass path",
                                    this->hzb_recovery_enabled ? "prediction" : "static", this->hzb_scene_gate_closed_reason());
            }
            return false;
        }
        this->hzb_cull_active_frame = true;
        this->hzb_recovery_active_frame = this->hzb_recovery_enabled;
        this->hzb_cull_item_count = item_count;
        this->reset_hzb_cull_stats();
        if (this->hzb_recovery_active_frame && !this->hzb_cull_gate_open_logged) {
            deren::utility::log(
                "hzb recovery: prediction gate OPEN, camera motion is permitted; current-depth recovery protects disocclusion");
            this->hzb_cull_gate_open_logged = true;
        }
        if (!this->hzb_cull_gate_open_logged) {
            this->hzb_cull_gate_open_logged = true;
            deren::utility::log(
                "hzb cull: the static gate is OPEN on this frame (slot {}) - the frame is byte-identical to the one that built "
                "this frame slot's history HZB, so its depth is this frame's depth; {} item(s) will be tested",
                this->frame_ring().position(), item_count);
        }
        return true;
    }

    void runtime::reset_hzb_cull_stats() {
        if (this->hzb_results_mapped == nullptr) {
            return;
        }
        auto* const results = static_cast<std::uint32_t*>(this->hzb_results_mapped);
        std::uint32_t* const stats =
            results + static_cast<std::size_t>(this->frame_ring().position()) * pass::hzb_results_words_per_lane +
            pass::hzb_results_stats_offset;
        // ---- THE SESSION ACCUMULATION, AND WHY IT IS FREE ----
        // This slot's stats still hold ITS PREVIOUS CULLING FRAME's numbers: the frame ring waited for that submission
        // before this frame's recording, so reading the mapped block here is a plain host read with no stall - the
        // same no-stall rule the history-HZB read relies on (spec C9). The counters then skip the last frame of each
        // slot, which `log_hzb_cull_stats` adds at shutdown, so the session totals are exact.
        std::uint64_t const candidates = stats[pass::hzb_stat_candidates];
        std::uint64_t const culled = stats[pass::hzb_stat_culled];
        std::uint64_t const survivors = stats[pass::hzb_stat_survivors];
        std::uint64_t const overflow = stats[pass::hzb_stat_overflow_items];
        if (candidates != 0u || culled != 0u || survivors != 0u || overflow != 0u) {
            this->hzb_cull_session_candidates += candidates;
            this->hzb_cull_session_culled += culled;
            this->hzb_cull_session_survivors += survivors;
            this->hzb_cull_session_overflow_items += overflow;
            this->hzb_recovery_session_retested += stats[pass::hzb_stat_retested];
            this->hzb_recovery_session_recovered += stats[pass::hzb_stat_recovered];
            ++this->hzb_cull_session_frames;
        }
        // THE STATS ARE PER-FRAME-A-LANE ACCUMULATORS (§4.3, §10.3): the cull stage atomically adds into them and
        // nothing on the GPU can clear them between dispatches (there is no cross-workgroup barrier inside one
        // dispatch), so the host zeroes the lane it is about to use - it writes the memory before submission.
        for (std::uint32_t row = 0u; row < pass::hzb_results_stats_capacity; ++row) {
            stats[row] = 0u;
        }
    }

    bool runtime::begin_hzb_cull_probe() {
        this->hzb_cull_probe_active = false;
        if (!this->screenshot_requested || std::getenv("DEREN_HZB_CULL_PROBE_CAPTURE") == nullptr) {
            return false;
        }
        if (!this->hzb_levels_buffer || !this->hzb_header_buffer || !this->hzb_survivors_buffer) {
            return false;
        }
        rhi::image_extent const extent = this->render_extent();
        std::uint32_t const slot_count = this->frame_ring().slot_count();
        std::uint64_t const levels_bytes = hzb_lane_bytes(*this->hzb_levels_buffer.get(), slot_count);
        std::uint64_t const header_bytes = hzb_lane_bytes(*this->hzb_header_buffer.get(), slot_count);
        std::uint64_t const survivors_bytes = hzb_lane_bytes(*this->hzb_survivors_buffer.get(), slot_count);
        if (levels_bytes == 0u || header_bytes == 0u || survivors_bytes == 0u) {
            deren::utility::log("hzb cull probe capture: FAIL table lanes are empty");
            return false;
        }
        rhi::buffer_desc pyramid_desc;
        pyramid_desc.size = levels_bytes;
        pyramid_desc.usage = rhi::buffer_usage::readback_coherent;
        rhi::buffer_desc header_desc;
        header_desc.size = header_bytes;
        header_desc.usage = rhi::buffer_usage::readback_coherent;
        rhi::buffer_desc survivors_desc;
        survivors_desc.size = survivors_bytes;
        survivors_desc.usage = rhi::buffer_usage::readback_coherent;
        this->hzb_cull_probe_pyramid_readback =
            rhi::unique_object<rhi::buffer>{this->rhi_face().resources->create_buffer(pyramid_desc)};
        this->hzb_cull_probe_header_readback =
            rhi::unique_object<rhi::buffer>{this->rhi_face().resources->create_buffer(header_desc)};
        this->hzb_cull_probe_survivors_readback =
            rhi::unique_object<rhi::buffer>{this->rhi_face().resources->create_buffer(survivors_desc)};
        if (!this->hzb_cull_probe_pyramid_readback || !this->hzb_cull_probe_header_readback ||
            !this->hzb_cull_probe_survivors_readback) {
            deren::utility::log("hzb cull probe capture: FAIL allocation");
            return false;
        }
        this->hzb_recovery_probe_enabled = this->hzb_recovery_active_frame;
        this->hzb_recovery_probe_copied = false;
        std::uint32_t const expected_slot = this->frame_ring().position();
        this->hzb_cull_probe_expected_view = this->hzb_source_view[expected_slot];
        this->hzb_cull_probe_expected_proj = this->hzb_source_proj[expected_slot];
        if (this->hzb_recovery_probe_enabled) {
            this->hzb_recovery_probe_pyramid_readback =
                rhi::unique_object<rhi::buffer>{this->rhi_face().resources->create_buffer(pyramid_desc)};
            this->hzb_recovery_probe_header_readback =
                rhi::unique_object<rhi::buffer>{this->rhi_face().resources->create_buffer(header_desc)};
            if (!this->hzb_recovery_probe_pyramid_readback || !this->hzb_recovery_probe_header_readback) {
                return false;
            }
        }
        this->hzb_cull_probe_extent = extent;
        this->hzb_cull_probe_frame_slot = this->frame_ring().position();
        this->hzb_cull_probe_item_count = this->hzb_cull_item_count;
        this->hzb_cull_probe_words = deren::engine::visibility::hzb::pyramid_words(extent.width, extent.height);
        this->hzb_cull_probe_levels = deren::engine::visibility::hzb::level_count(extent.width, extent.height);
        this->hzb_cull_probe_dumped = false;
        this->hzb_cull_probe_hybrid = this->software_raster_active_frame;
        this->hzb_cull_probe_active = true;
        deren::utility::log(
            "hzb cull probe capture: armed - the HISTORY pyramid/header lane {} ({} word(s) / {} B) and this frame's survivor "
            "lane will be copied INSIDE the cull lane, before the build lane overwrites the history lane",
            this->hzb_cull_probe_frame_slot, this->hzb_cull_probe_words, levels_bytes);
        return true;
    }

    void runtime::record_hzb_cull_probe_copy(rhi::command_buffer& commands) {
        if (!this->hzb_cull_probe_active || !this->hzb_cull_probe_pyramid_readback || !this->hzb_cull_probe_header_readback ||
            !this->hzb_cull_probe_survivors_readback) {
            return;
        }
        auto* const levels = this->hzb_levels_buffer.get();
        auto* const header = this->hzb_header_buffer.get();
        auto* const survivors = this->hzb_survivors_buffer.get();
        if (levels == nullptr || header == nullptr || survivors == nullptr) {
            this->hzb_cull_probe_active = false;
            return;
        }
        std::uint32_t const slot_count = this->frame_ring().slot_count();
        std::uint64_t const levels_bytes = hzb_lane_bytes(*levels, slot_count);
        std::uint64_t const header_bytes = hzb_lane_bytes(*header, slot_count);
        std::uint64_t const survivors_bytes = hzb_lane_bytes(*survivors, slot_count);
        std::uint64_t const slot = this->hzb_cull_probe_frame_slot;
        // THE ENTRY PAIR IS THE ONE THE CULL RECORDED: the history lanes were READ by the dispatch (the phase-A2
        // probe's pair was write -> source; here the last use is the dispatch's read) and the survivor lane was
        // just WRITTEN by it. One barrier group for all three, then the three copies, then the hand-back, then the
        // host-read publication - the same shape the depth/HZB probes use, one resource class over.
        std::array<rhi::buffer_barrier, 3> const to_source{
            {
                {.resource = levels, .from = rhi::buffer_use::shader_read, .to = rhi::buffer_use::transfer_source},
                {.resource = header, .from = rhi::buffer_use::shader_read, .to = rhi::buffer_use::transfer_source},
                {.resource = survivors, .from = rhi::buffer_use::shader_write, .to = rhi::buffer_use::transfer_source},
            },
        };
        if (commands.barrier(rhi::barrier_group{.buffers = std::span<rhi::buffer_barrier const>(to_source)}) !=
            rhi::error::ok) {
            deren::utility::log("hzb cull probe capture: FAIL copy entry barrier");
            this->hzb_cull_probe_active = false;
            return;
        }
        auto const pyramid_copied =
            commands.copy_buffer(*this->hzb_cull_probe_pyramid_readback, *levels, levels_bytes, slot * levels_bytes, 0u);
        auto const header_copied =
            commands.copy_buffer(*this->hzb_cull_probe_header_readback, *header, header_bytes, slot * header_bytes, 0u);
        auto const survivors_copied = this->hzb_recovery_probe_enabled
                                          ? rhi::error::ok
                                          : commands.copy_buffer(*this->hzb_cull_probe_survivors_readback, *survivors,
                                                                 survivors_bytes, slot * survivors_bytes, 0u);
        std::array<rhi::buffer_barrier, 3> const restored{
            {
                {.resource = levels, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_read},
                {.resource = header, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_read},
                {.resource = survivors, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_write},
            },
        };
        auto const left = commands.barrier(rhi::barrier_group{.buffers = std::span<rhi::buffer_barrier const>(restored)});
        std::array<rhi::buffer_barrier, 5> const host_reads{
            {
                {.resource = this->hzb_cull_probe_pyramid_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_cull_probe_header_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_cull_probe_survivors_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                // These coherent tables are read directly after device idle. Completion alone
                // does not publish shader writes into the host memory domain.
                {.resource = this->mesh_indirect_buffer.get(),
                 .from = rhi::buffer_use::shader_write,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_results_buffer.get(),
                 .from = rhi::buffer_use::shader_write,
                 .to = rhi::buffer_use::host_read},
            },
        };
        auto const published =
            commands.barrier(rhi::barrier_group{.buffers = std::span<rhi::buffer_barrier const>(host_reads)});
        if (pyramid_copied != rhi::error::ok || header_copied != rhi::error::ok || survivors_copied != rhi::error::ok ||
            left != rhi::error::ok || published != rhi::error::ok) {
            deren::utility::log("hzb cull probe capture: FAIL copy or publication");
            this->hzb_cull_probe_active = false;
        }
    }

    void runtime::record_hzb_recovery_probe_copy(rhi::command_buffer& commands) {
        if (!this->hzb_cull_probe_active || !this->hzb_recovery_probe_enabled || !this->hzb_recovery_probe_pyramid_readback ||
            !this->hzb_recovery_probe_header_readback) {
            return;
        }
        auto* levels = this->hzb_levels_buffer.get();
        auto* header = this->hzb_header_buffer.get();
        auto* survivors = this->hzb_survivors_buffer.get();
        if (!levels || !header || !survivors) {
            this->hzb_cull_probe_active = false;
            return;
        }
        std::uint32_t const slots = this->frame_ring().slot_count();
        std::uint64_t const slot = this->hzb_cull_probe_frame_slot;
        std::uint64_t const levels_bytes = hzb_lane_bytes(*levels, slots);
        std::uint64_t const header_bytes = hzb_lane_bytes(*header, slots);
        std::uint64_t const survivors_bytes = hzb_lane_bytes(*survivors, slots);
        std::array<rhi::buffer_barrier, 3> const entry{
            {
                {.resource = levels, .from = rhi::buffer_use::shader_read, .to = rhi::buffer_use::transfer_source},
                {.resource = header, .from = rhi::buffer_use::shader_read, .to = rhi::buffer_use::transfer_source},
                {.resource = survivors, .from = rhi::buffer_use::shader_write, .to = rhi::buffer_use::transfer_source},
            },
        };
        if (commands.barrier(rhi::barrier_group{.buffers = entry}) != rhi::error::ok) {
            this->hzb_cull_probe_active = false;
            return;
        }
        auto a =
            commands.copy_buffer(*this->hzb_recovery_probe_pyramid_readback, *levels, levels_bytes, slot * levels_bytes, 0u);
        auto b =
            commands.copy_buffer(*this->hzb_recovery_probe_header_readback, *header, header_bytes, slot * header_bytes, 0u);
        auto c = commands.copy_buffer(*this->hzb_cull_probe_survivors_readback, *survivors, survivors_bytes,
                                      slot * survivors_bytes, 0u);
        std::array<rhi::buffer_barrier, 3> const restore{
            {
                {.resource = levels, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_read},
                {.resource = header, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_read},
                {.resource = survivors, .from = rhi::buffer_use::transfer_source, .to = rhi::buffer_use::shader_write},
            },
        };
        auto d = commands.barrier(rhi::barrier_group{.buffers = restore});
        std::array<rhi::buffer_barrier, 5> const host{
            {
                {.resource = this->hzb_recovery_probe_pyramid_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_recovery_probe_header_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_cull_probe_survivors_readback.get(),
                 .from = rhi::buffer_use::transfer_destination,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->mesh_indirect_buffer.get(),
                 .from = rhi::buffer_use::shader_write,
                 .to = rhi::buffer_use::host_read},
                {.resource = this->hzb_results_buffer.get(),
                 .from = rhi::buffer_use::shader_write,
                 .to = rhi::buffer_use::host_read},
            },
        };
        auto e = commands.barrier(rhi::barrier_group{.buffers = host});
        this->hzb_recovery_probe_copied =
            a == rhi::error::ok && b == rhi::error::ok && c == rhi::error::ok && d == rhi::error::ok && e == rhi::error::ok;
        if (!this->hzb_recovery_probe_copied) {
            this->hzb_cull_probe_active = false;
            deren::utility::log("hzb recovery probe: FAIL copy/publication");
        }
    }

    bool runtime::record_visibility_items(deren::promise::rhi::command_buffer& command_buffer,
                                          std::span<rhi::mergeable_command_buffer_ref const> segments,
                                          pass::visibility_frame::bind_segment_fn bind_segment, void* segment_context,
                                          std::uint32_t& recorded) {
        namespace vis = deren::engine::visibility;
        recorded = 0;
        if (this->visibility_items_mapped == nullptr || this->mesh_indirect_mapped == nullptr || !this->mesh_indirect_buffer ||
            this->frame_visible.empty()) {
            return false;
        }
        static bool const visibility_trace = std::getenv("DEREN_RECORD_TRACE") != nullptr;
        static bool const time_page_copies = std::getenv("DEREN_SUBTILIS_COPY_TIMINGS") != nullptr;
        auto const visibility_phase1_started = std::chrono::steady_clock::now();
        // ONE FRAME'S PER-ITEM PLAN. Everything a plan contains is either pure CPU or a write into the item's
        // slice of the host-culled meshlet lane - there is no cross-item order in it. That is what lets the
        // planning phase below run in parallel; the command buffer and the shared push-data window stay the
        // recording thread's (phase 4).
        struct visibility_item_plan {
            rhi::cull_mode cull = rhi::cull_mode::back;
            vis::draw_item row = {};
            vis::push_block block = {};
            subtilis::visible_run run = {};
            subtilis::reservation space = {};
            std::uint32_t item_index = 0;
            bool gpu_cut = false;
            std::shared_ptr<subtilis::uploaded_geometry const> cut_source;
            uint32_t input_count = 0;
            uint32_t selected_count = 0;
            uint32_t fallback_count = 0;
            std::uint32_t lod0_count = 0;
            std::uint64_t input_triangles = 0;
            std::uint64_t selected_triangles = 0;
            double cut_us = 0;
            // M4 Task 1's capture-only workload probe: this item's split at 1.0 px (only touched while the env probe is
            // armed). The capture frame also keeps this item's selected records as a HOST copy, because the serial dump
            // classifies/bins them from host memory: re-reading the mapped run lane would measure the PCIe/BAR read cost
            // of host-visible device memory, not the CPU classification cost the report needs.
            struct software_probe_item {
                bool classified = false;
                bool lane_sample_ok = false;
                std::uint32_t selected = 0u;
                std::uint32_t hardware = 0u;
                std::uint32_t software = 0u;
                std::uint64_t hardware_triangles = 0u;
                std::uint64_t software_triangles = 0u;
            };
            software_probe_item probe;
            deren::utility::vessel::vector<meshlet> probe_records;
            deren::utility::vessel::vector<deren::engine::visibility::software::projected_record> software_projections;
            deren::utility::vessel::vector<deren::engine::visibility::software::tile_entry> software_dispatch;
            bool software_dispatch_valid = true;
            bool software_allowed = false;
            deren::utility::vessel::vector<float> gpu_route_edges;
            double probe_us = 0.0;
        };
        bool const exact_depth_redraw = this->feature_active("character_forward");
        auto const extent = this->render_extent();
        auto* const commands = static_cast<rhi::mesh_task_command*>(this->mesh_indirect_mapped);
        std::uint32_t const frame_slot = this->frame_ring().position();
        constexpr std::uint32_t capacity = runtime::visibility_item_capacity;
        std::uint32_t const count = static_cast<std::uint32_t>(this->frame_visible.size());
        if (count == 0u || count > capacity) {
            return false; // the candidate run does not fit the item table
        }
        // ---- M4 TASK 1: THE CAPTURE-ONLY SOFTWARE-RASTER WORKLOAD PROBE, ARMED BY `DEREN_SOFTWARE_RASTER_PROBE` ----
        // WHY IT IS HERE AND WHY IT IS ENV-ONLY. The M4 hybrid producer (docs/superpowers/specs/2026-10-22-
        // software-raster-design.md §3.1/§3.4) moves the cut run's subpixel clusters from the hardware raster to a
        // not-yet-existing software producer. Before any of that is built, Task 1 measures the UPPER BOUND of what
        // moving them out of the hardware raster can save: with the probe armed, EVERY recorded frame classifies the
        // M1c cut run on the M1c planning thread, rewrites the run lane as the stable [hardware prefix | software
        // suffix] split and dispatches the hardware raster over the PREFIX ONLY. The software suffix is not drawn by
        // this task, so the captured frame is a "holes control" - HOLES THERE ARE THE EXPECTED MEASUREMENT STATE.
        // Because the split runs on every frame (not only the screenshot frame), the log's session-average GPU
        // timings measure the reduced dispatch; the classification is also the CPU cost the report quotes. The env
        // gate is read once, and NOTHING here runs without it: the default path is the frame that always existed
        // (the OFF/ON frozen gates are the byte-level witness).
        //
        // The JSON dump happens on the screenshot frame only (the same capture-frame convention the existing probes
        // use); its path comes from DEREN_SOFTWARE_RASTER_PROBE_DUMP (default `software-raster-workload.json` in the
        // working directory, which every capture harness sets to the run's directory).
        namespace software = deren::engine::visibility::software;
        static std::string const software_probe_path = [] {
            char const* const mode = std::getenv("DEREN_SOFTWARE_RASTER_PROBE");
            if (mode == nullptr || std::string_view{mode} != "workload") {
                return std::string{};
            }
            char const* const requested = std::getenv("DEREN_SOFTWARE_RASTER_PROBE_DUMP");
            if (requested != nullptr && requested[0] != '\0') {
                return std::string{requested};
            }
            return std::string{"software-raster-workload.json"};
        }();
        bool const software_probe_armed = !software_probe_path.empty();
        static std::uint64_t software_probe_frame = 0u;
        static double software_probe_classify_us_total = 0.0;
        static std::uint64_t software_probe_classify_frames = 0u;
        if (software_probe_armed) {
            ++software_probe_frame;
            if (software_probe_frame == 1u) {
                deren::utility::log(
                    "software raster workload probe: ARMED by DEREN_SOFTWARE_RASTER_PROBE=workload - hardware dispatch is the "
                    "HARDWARE PREFIX only; the software suffix is not drawn by this task, so holes in this capture are the "
                    "expected "
                    "measurement state (never in a default frame)");
            }
        }
        // v1's HZB exclusion (spec §5.5): do not split a frame whose M3 cull/recovery lane is active; and only the M1c
        // cut path (a visibility-lane frame with subtilis active) has a run to classify at all.
        bool software_probe_frame_active = software_probe_armed && this->subtilis_active_frame &&
                                           !this->hzb_cull_active_frame && !this->hzb_recovery_active_frame;
        bool software_raster_frame_active = this->software_raster_active_frame;
        if (software_raster_frame_active && (!this->software_visibility || (!this->software_gpu_route_active_frame &&
                                                                            !this->software_visibility->prepare_triangles(
                                                                                frame_slot, extent.width, extent.height)))) {
            software_raster_frame_active = false;
            this->software_raster_active_frame = false;
            static bool logged = false;
            if (!logged) {
                deren::utility::log("software triangle prototype: preparation refused; full hardware runs still available");
                logged = true;
            }
        }
        bool const gpu_routing = this->software_gpu_route_active_frame;
        if (gpu_routing) {
            software_probe_frame_active = false;
        }
        auto const* gpu_requested = std::getenv("DEREN_SOFTWARE_RASTER_GPU");
        auto const* edge_mode = std::getenv("DEREN_SOFTWARE_RASTER_EDGE");
        bool const triangle_edge_routing =
            software_raster_frame_active && this->software_visibility->triangles_active() &&
            ((edge_mode && std::string_view(edge_mode) == "1") || (gpu_requested && std::string_view(gpu_requested) == "1"));
        auto const software_metric =
            triangle_edge_routing ? software::routing_metric::triangle_edge : software::routing_metric::cluster_diameter;
        bool software_classification_frame_active =
            !gpu_routing && (software_probe_frame_active || software_raster_frame_active);
        std::optional<software::camera_metrics> software_probe_camera;
        if (software_classification_frame_active) {
            software::camera_parameters probe_parameters{};
            std::memcpy(probe_parameters.view.data(), &this->current_ubo.view, 16u * sizeof(float));
            std::memcpy(probe_parameters.proj.data(), &this->current_ubo.proj, 16u * sizeof(float));
            probe_parameters.width = extent.width;
            probe_parameters.height = extent.height;
            auto prepared = software::prepare_camera(probe_parameters);
            if (!prepared) {
                software_probe_frame_active = false;
                software_raster_frame_active = false;
                this->software_raster_active_frame = false;
                software_classification_frame_active = false;
                static bool logged_unclassifiable = false;
                if (!logged_unclassifiable) {
                    logged_unclassifiable = true;
                    deren::utility::log("software raster workload probe: this camera artifact is not classifiable - the probe "
                                        "records nothing this run");
                }
            } else {
                software_probe_camera = *prepared;
            }
        }
        // ---- PHASE 1: THE CANDIDATE SCAN, SERIAL. The rules are the old ones: one candidate that cannot be
        // carried refuses the WHOLE frame (a mixed frame must not be recorded), and the buffer addresses are
        // RHI queries rather than CPU work, so they are not worth a worker. ----
        deren::utility::vessel::vector<primitive const*> leaves(count);
        deren::utility::vessel::vector<std::uint64_t> vertex_addresses(count);
        deren::utility::vessel::vector<std::uint64_t> index_addresses(count);
        deren::utility::vessel::vector<rhi::cull_mode> cull_modes(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            primitive const* const leaf = this->frame_visible[index];
            if (leaf == nullptr) {
                return false;
            }
            if (!leaf->pipeline_name.empty() || (leaf->push.flags & 1u) != 0u || leaf->push.skin_base != 0u ||
                leaf->push.morph_targets != 0u || !leaf->vertex_buffer || !leaf->index_buffer || leaf->meshlet_count == 0u ||
                leaf->vertex_stride != 80) {
                return false; // the candidate scan refused this frame; a mixed frame must not be recorded
            }
            // THE CULL MODE IS THE MATERIAL'S, exactly as the fragment path sets it per draw: glTF doubleSided (record
            // flag bit 3) draws both faces, a single-sided material culls back faces. The raster pass binds ONE
            // pipeline and sets its default (back) before this loop, so a two-sided item has to say so itself -
            // otherwise its back face would be culled here but drawn by the old path, i.e. a hole this lane invented.
            cull_modes[index] = (this->material_flags_of(*leaf) & 8u) != 0u ? rhi::cull_mode::none : rhi::cull_mode::back;
            vertex_addresses[index] = this->buffer_address(*leaf->vertex_buffer);
            index_addresses[index] = this->buffer_address(*leaf->index_buffer);
            if (vertex_addresses[index] == 0u || index_addresses[index] == 0u) {
                return false;
            }
            leaves[index] = leaf;
        }
        auto const visibility_phase2_started = std::chrono::steady_clock::now();
        // ---- PHASE 2: PER-ITEM PLANNING, IN PARALLEL. The subtilis cut is the per-item CPU cost this phase
        // exists for (measured: ~3 us per item on the 2909-item Bistro scene, ~8.6 ms/frame serially). Each
        // worker uses its own scratch vectors, and the only shared write is the host-culled lane at the item's
        // `meshlet_base` run, so two workers never touch the same byte. The old serial loop carried `published`
        // so an item whose run overlapped an ALREADY PUBLISHED one would fall back rather than overwrite it;
        // that rule is item-order dependent, so it is resolved in phase 3 and only the few items that share a
        // run with another item skip this phase and are planned in order. ----
        deren::utility::vessel::vector<visibility_item_plan> plans(count);
        auto const planning_started = std::chrono::steady_clock::now();
        deren::utility::vessel::vector<subtilis::dag_cut_history> histories;
        if (this->subtilis_hysteresis && this->subtilis_active_frame) {
            auto current_view = hzb::hzb_matrix_bits_of(std::span<float const>(&this->current_ubo.view[0][0], 16));
            auto current_proj = hzb::hzb_matrix_bits_of(std::span<float const>(&this->current_ubo.proj[0][0], 16));
            bool keep = this->subtilis_view_epoch && extent.width == this->subtilis_previous_width &&
                        extent.height == this->subtilis_previous_height &&
                        hzb::hzb_recovery_gate({this->subtilis_previous_view, this->subtilis_previous_proj, {}},
                                               {current_view, current_proj, {}}, this->scene_extent_radius, {});
            if (!keep) {
                ++this->subtilis_view_epoch;
                this->subtilis_histories.clear();
            }
            this->subtilis_previous_view = current_view;
            this->subtilis_previous_proj = current_proj;
            this->subtilis_previous_width = extent.width;
            this->subtilis_previous_height = extent.height;
            for (auto it = this->subtilis_histories.begin(); it != this->subtilis_histories.end();) {
                if (it->second.generation.expired()) {
                    it = this->subtilis_histories.erase(it);
                } else {
                    ++it;
                }
            }
            histories.resize(count);
            for (uint32_t i = 0; i < count; ++i) {
                auto const* leaf = leaves[i];
                if (!leaf->subtilis_geometry || !leaf->subtilis_geometry->source().imported_payload()) {
                    continue;
                }
                auto& saved = this->subtilis_histories[leaf];
                auto model = hzb_model_bits_of(*leaf);
                if (saved.lifetime_id == leaf->lifetime_id && saved.generation.lock() == leaf->subtilis_geometry &&
                    saved.model == model) {
                    histories[i] = saved.cut;
                }
                saved.lifetime_id = leaf->lifetime_id;
                saved.generation = leaf->subtilis_geometry;
                saved.model = model;
            }
        }
        deren::utility::vessel::vector<bool> ordered_planning(count, false);
        // The publication sweep below needs each item's reservation BEFORE any planning, so the two
        // item-order-independent fields are filled here, cheaply and serially.
        for (std::uint32_t index = 0; index < count; ++index) {
            plans[index].item_index = index;
            plans[index].space = subtilis::reservation{leaves[index]->meshlet_base, leaves[index]->meshlet_count};
        }
        auto const plan_item = [&](std::uint32_t const index, std::span<subtilis::reservation const> const published,
                                   deren::utility::vessel::vector<meshlet>& selected,
                                   deren::utility::vessel::vector<std::uint32_t>& probe_order) {
            primitive const& leaf = *leaves[index];
            visibility_item_plan& plan = plans[index];
            std::array<float, 16> model = {};
            plan.item_index = index;
            plan.gpu_cut = false;
            plan.cut_source = nullptr;
            plan.cull = cull_modes[index];
            std::memcpy(model.data(), &leaf.push.model, sizeof(model));
            std::uint32_t const index_width = leaf.index_type == rhi::index_type::uint16 ? 2u : 4u;
            plan.row = vis::make_draw_item(vertex_addresses[index], index_addresses[index], 0u, 0u, index_width,
                                           leaf.meshlet_base, leaf.push.material_index.value, leaf.push.motion_base, model);
            // THE SCALAR ITEM BLOCK: the stage's 104-byte shape (see deren.engine.visibility::push_block):
            // the item's model matrix, the item index the packed id carries and the frame slot whose camera lane
            // the stage reads, then the SAME eight geometry lanes the other mesh stages take - with `first_index`
            // carrying the item's MESHLET RUN base and `index_count` its meshlet count (the dispatch's groups).
            plan.block = {};
            std::memcpy(plan.block.model.data(), &leaf.push.model, sizeof(plan.block.model));
            plan.block.item_index = index;
            plan.block.frame_slot = frame_slot;
            plan.block.material_index = leaf.push.material_index.value; // the raster fragment's alpha test source (item 2)
            plan.block.geometry.vertex_address_low = static_cast<std::uint32_t>(vertex_addresses[index] & 0xFFFFFFFFu);
            plan.block.geometry.vertex_address_high = static_cast<std::uint32_t>(vertex_addresses[index] >> 32u);
            plan.block.geometry.index_address_low = static_cast<std::uint32_t>(index_addresses[index] & 0xFFFFFFFFu);
            plan.block.geometry.index_address_high = static_cast<std::uint32_t>(index_addresses[index] >> 32u);
            plan.block.geometry.first_index = leaf.meshlet_base;
            plan.block.geometry.index_count = leaf.meshlet_count;
            plan.block.geometry.base_vertex = 0;
            plan.block.geometry.index_width = index_width;
            plan.space = subtilis::reservation{leaf.meshlet_base, leaf.meshlet_count};
            plan.run = subtilis::shared_run(plan.space);
            plan.input_count = plan.selected_count = plan.fallback_count = 0u;
            plan.input_triangles = plan.selected_triangles = 0u;
            if (this->subtilis_active_frame) {
                auto const cut_started =
                    this->gpu_timings_enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
                auto view = subtilis::make_item_view(leaf.push.model, this->current_ubo.view, this->current_ubo.proj,
                                                     extent.width, extent.height);
                view.selection.target_error_px = this->subtilis_error_px;
                subtilis::item_policy const policy{this->material_flags_of(leaf), exact_depth_redraw && !leaf.environment};
                plan.software_allowed = subtilis::coarse_allowed(leaf, policy);
                bool cut_eligible =
                    this->subtilis_gpu_cut && !this->subtilis_hysteresis && !this->hzb_cull_active_frame &&
                    !this->software_raster_active_frame && this->cut_job.ready() && count <= subtilis::cut_item_capacity &&
                    this->subtilis_cut_items_mapped != nullptr && plan.software_allowed &&
                    std::isfinite(view.selection.near_plane) && leaf.subtilis_geometry != nullptr && plan.space.count != 0u &&
                    leaf.subtilis_geometry->source().hierarchy_dag() != nullptr &&
                    leaf.subtilis_geometry->cut_groups() != nullptr && leaf.subtilis_geometry->cut_references() != nullptr &&
                    leaf.subtilis_geometry->cut_clusters() != nullptr && leaf.subtilis_geometry->cut_group_count() != 0u &&
                    leaf.subtilis_geometry->cut_group_count() <= subtilis::cut_max_groups &&
                    leaf.subtilis_geometry->source().hierarchy_dag()->maximum_selected_bound() <=
                        leaf.subtilis_geometry->cut_cluster_count();
                if (cut_eligible) {
                    // A page-miss frame must still draw the WHOLE item as LOD0: the cut shader can only
                    // write a contiguous meshlet run, so the host preloads the LOD0 records where the
                    // visibility path already expects `space.base`. If that write fails, use the CPU cut
                    // instead of publishing a run that reads unrelated records.
                    auto const lod0 = leaf.subtilis_geometry->source().lod0_clusters();
                    if (lod0.empty() ||
                        subtilis::check_reservation(plan.space, lod0.size(), published) != subtilis::fallback_reason::none ||
                        !runtime::meshlet_culled_write(this, plan.space.base, std::as_bytes(lod0))) {
                        cut_eligible = false;
                    } else {
                        plan.lod0_count = static_cast<std::uint32_t>(lod0.size());
                    }
                }
                if (cut_eligible) {
                    plan.run = subtilis::visible_run{plan.space.base, 0u, subtilis::run_source::visible,
                                                     subtilis::fallback_reason::none};
                    plan.gpu_cut = true;
                    plan.cut_source = leaf.subtilis_geometry;
                    plan.input_count = plan.space.count;
                    plan.input_triangles = leaf.draw_index_count / 3;
                    plan.selected_triangles = 0u;
                } else {
                    plan.run = subtilis::prepare_item(
                        leaf, policy, view, selected, published,
                        [this](uint32_t base, std::span<meshlet const> records) {
                            return runtime::meshlet_culled_write(this, base, std::as_bytes(records));
                        },
                        histories.empty() ? nullptr : &histories[index], this->subtilis_view_epoch);
                    plan.input_count = plan.space.count;
                    if (this->gpu_timings_enabled) {
                        plan.cut_us =
                            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - cut_started).count();
                    }
                    plan.selected_count = plan.run.count;
                    plan.fallback_count = plan.run.reason != subtilis::fallback_reason::none ? 1u : 0u;
                    plan.input_triangles = leaf.draw_index_count / 3;
                }
                if (!plan.gpu_cut && plan.run.source == subtilis::run_source::visible) {
                    std::uint64_t selected_triangles = 0;
                    for (auto const& record : selected) {
                        selected_triangles += record.index_count / 3;
                    }
                    plan.selected_triangles = selected_triangles;
                } else if (!plan.gpu_cut) {
                    plan.selected_triangles = leaf.draw_index_count / 3;
                }
            }
            vis::apply_meshlet_run(plan.row, plan.block, plan.run);
            if (gpu_routing && plan.run.source == subtilis::run_source::visible && plan.run.count != 0u) {
                plan.gpu_route_edges.resize(plan.run.count);
                for (std::uint32_t record = 0u; record < plan.run.count; ++record) {
                    auto const edge = plan.software_allowed && leaf.subtilis_geometry
                                          ? leaf.subtilis_geometry->triangle_edge(selected[record])
                                          : std::numeric_limits<double>::infinity();
                    plan.gpu_route_edges[record] =
                        std::nextafter(static_cast<float>(edge), std::numeric_limits<float>::infinity());
                }
            }
            // ---- M4 TASK 1's HOLES CONTROL (capture-only, env-gated; see the block above PHASE 1) ----
            if (software_classification_frame_active && software_probe_camera && plan.software_allowed &&
                plan.run.source == subtilis::run_source::visible && plan.run.count != 0u && !selected.empty()) {
                bool const probe_capture_frame = software_probe_frame_active && this->screenshot_requested;
                if (probe_capture_frame || software_raster_frame_active) {
                    // the host copy the serial dump classifies/bins (never the mapped lane: that would time PCIe reads)
                    plan.probe_records.assign(selected.begin(), selected.begin() + plan.run.count);
                }
                auto const probe_started = std::chrono::steady_clock::now();
                if (software_raster_frame_active) {
                    auto const grid = software::make_tile_grid(software_probe_camera->width, software_probe_camera->height);
                    plan.software_projections.reserve(plan.run.count);
                    for (std::uint32_t record = 0u; record < plan.run.count; ++record) {
                        plan.software_projections.push_back(
                            software::project(selected[record], model, *software_probe_camera, grid,
                                              triangle_edge_routing && leaf.subtilis_geometry
                                                  ? leaf.subtilis_geometry->triangle_edge(selected[record])
                                                  : std::numeric_limits<double>::infinity()));
                    }
                }
                software::item_records const probe_item{
                    .item_index = index,
                    .model = model,
                    .records = std::span<meshlet const>(selected.data(), plan.run.count),
                    .cached_projections = plan.software_projections,
                };
                auto const threshold =
                    software_raster_frame_active ? this->software_raster_threshold_px : software::threshold_px_default;
                auto const split =
                    software::split_records(probe_item, *software_probe_camera, threshold, probe_order, software_metric);
                if (software_raster_frame_active && this->software_visibility->triangles_active()) {
                    plan.software_dispatch_valid = software::append_triangle_dispatch(
                        split, probe_order, plan.software_projections, plan.software_dispatch);
                }
                plan.probe.classified = true;
                plan.probe.selected = split.record_count;
                plan.probe.hardware = split.hardware_count;
                plan.probe.software = split.software_count;
                plan.probe.hardware_triangles = split.hardware_triangles;
                plan.probe.software_triangles = split.software_triangles;
                if (split.software_count != 0u && this->meshlet_culled_mapped != nullptr) {
                    // THE SPLIT IS PUBLISHED, NOT JUST MEASURED: the run lane is rewritten in the stable [hardware
                    // prefix | software suffix] order so the hardware ids 0..hardware_count-1 still name THEIR records
                    // (spec §3.3's unchanged id decode), and the dispatch is reduced to the prefix. The worker uses
                    // its item's lane slice, the records came from its `selected` copy, and the write is before
                    // submission - the same publish-the-whole-run rule the M1c lane already follows.
                    auto* const lane = static_cast<std::byte*>(this->meshlet_culled_mapped);
                    auto* const lane_records = reinterpret_cast<meshlet*>(
                        lane + (static_cast<std::size_t>(frame_slot) * deren::engine::meshlet_capacity + plan.run.base) *
                                   sizeof(meshlet));
                    for (std::uint32_t position = 0u; position < split.record_count; ++position) {
                        lane_records[position] = selected[probe_order[position]];
                    }
                    plan.block.geometry.index_count = split.hardware_count;
                    if (probe_capture_frame) {
                        // a cheap read-back sample of the just-written prefix/suffix boundary: the host copy feeds the
                        // dump, this proves the lane really carries the published order (a full 2 MiB read-back of the
                        // mapped lane would cost hundreds of milliseconds and is not worth it here)
                        auto const same = [&](std::uint32_t const position) {
                            return std::memcmp(&lane_records[position], &selected[probe_order[position]], sizeof(meshlet)) == 0;
                        };
                        plan.probe.lane_sample_ok = same(0u) && same(split.record_count - 1u) &&
                                                    (split.hardware_count == 0u || same(split.hardware_count - 1u));
                    }
                }
                plan.probe_us =
                    std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - probe_started).count();
            }
        };
        // An item that shares any part of a meshlet run with ANOTHER item of this frame must be planned in item
        // order (its publication rule depends on what came before it); everything else is independent. The
        // sweep is O(n log n) and, in the real scenes, flags nothing at all.
        {
            deren::utility::vessel::vector<std::uint32_t> order(count);
            for (std::uint32_t index = 0; index < count; ++index) {
                order[index] = index;
            }
            std::ranges::sort(order,
                              [&](std::uint32_t a, std::uint32_t b) { return plans[a].space.base < plans[b].space.base; });
            std::uint32_t furthest = 0u;
            std::uint64_t furthest_end = 0u;
            for (auto index : order) {
                auto const space = plans[index].space;
                if (space.count == 0u) {
                    continue;
                }
                if (space.base < furthest_end) {
                    ordered_planning[furthest] = true;
                    ordered_planning[index] = true;
                }
                auto const end = static_cast<std::uint64_t>(space.base) + space.count;
                if (end > furthest_end) {
                    furthest = index;
                    furthest_end = end;
                }
            }
        }
        auto const plan_range = [&](std::uint32_t const begin, std::uint32_t const end) {
            deren::utility::vessel::vector<meshlet> selected;
            deren::utility::vessel::vector<std::uint32_t> probe_order;
            for (std::uint32_t index = begin; index < end; ++index) {
                if (!ordered_planning[index]) {
                    plan_item(index, {}, selected, probe_order);
                }
            }
        };
        // A small frame is not worth a pool round trip; the 2909-item Bistro frame is.
        constexpr std::uint32_t parallel_threshold = 64u;
        if (count >= parallel_threshold) {
            // ONE PROCESS-WIDE POOL, created on first use and left valid: creating threads per frame is the
            // very cost this phase is meant to remove. The cap is deliberate (the pool leaves the recording
            // thread and the GPU-submit path their cores; >8 workers does not pay for the atomics here).
            static deren::utility::thread_pool planning_workers(
                std::clamp(static_cast<int32_t>(std::thread::hardware_concurrency()) - 1, 2, 8));
            constexpr int32_t planning_priority = 1;
            std::uint32_t const workers = static_cast<std::uint32_t>(planning_workers.thread_count());
            deren::utility::vessel::vector<std::function<void()>> tasks;
            tasks.reserve(workers);
            for (std::uint32_t worker = 0; worker < workers; ++worker) {
                std::uint32_t const begin = count * worker / workers;
                std::uint32_t const end = count * (worker + 1u) / workers;
                tasks.emplace_back([&plan_range, begin, end] { plan_range(begin, end); });
            }
            if (!planning_workers.post_batch(std::span<std::function<void()>>(tasks.data(), tasks.size()), planning_priority)) {
                plan_range(0u, count); // the pool is shut down: one frame against it is not worth a retry
            } else {
                planning_workers.wait_until_priority_done(planning_priority);
            }
        } else {
            plan_range(0u, count);
        }
        auto const visibility_phase3_started = std::chrono::steady_clock::now();
        // ---- PHASE 3: THE PUBLICATION RULE, IN ITEM ORDER. A run that overlaps an EARLIER PUBLISHED run falls
        // back to the shared one, exactly as the old per-item `published` scan answered - and an overlapping
        // item is planned here, in order, with that set. An ordered interval table makes the normal (disjoint)
        // frame one binary search per item; the old loop was a linear scan of every earlier run. ----
        {
            deren::utility::vessel::map<std::uint32_t, std::uint32_t> published; // run base -> one past its end
            deren::utility::vessel::vector<subtilis::reservation> published_snapshot;
            deren::utility::vessel::vector<meshlet> selected;
            deren::utility::vessel::vector<std::uint32_t> probe_order;
            for (std::uint32_t index = 0; index < count; ++index) {
                visibility_item_plan& plan = plans[index];
                subtilis::reservation const space = plan.space;
                if (ordered_planning[index]) {
                    published_snapshot.clear();
                    published_snapshot.reserve(published.size());
                    for (auto const& [base, run_end] : published) {
                        published_snapshot.push_back(subtilis::reservation{base, static_cast<std::uint32_t>(run_end - base)});
                    }
                    plan_item(index, std::span<subtilis::reservation const>(published_snapshot), selected, probe_order);
                }
                if (plan.run.source == subtilis::run_source::visible && (plan.gpu_cut || plan.run.count != 0u) &&
                    space.count != 0u) {
                    published.emplace(space.base, space.base + space.count);
                }
            }
        }
        // Build and publish the complete CSR lane only after every item has its final, overlap-safe run. Any
        // classification, global-budget or mapping failure restores every selected run to hardware before phase 4.
        this->software_active_tile_count = 0u;
        if (gpu_routing) {
            auto metadata = this->software_visibility->route_metadata_words();
            if (metadata.size() < 8u + software::software_entry_budget) {
                return false;
            }
            for (auto const& plan : plans) {
                if (plan.run.source != subtilis::run_source::visible || plan.run.count == 0u) {
                    continue;
                }
                if (plan.run.base > software::software_entry_budget ||
                    plan.run.count > software::software_entry_budget - plan.run.base ||
                    plan.gpu_route_edges.size() != plan.run.count) {
                    return false;
                }
                for (std::uint32_t i = 0u; i < plan.run.count; ++i) {
                    metadata[8u + plan.run.base + i] = std::bit_cast<std::uint32_t>(plan.gpu_route_edges[i]);
                }
            }
            auto const lane_bytes = software::software_tiles_bytes(extent.width, extent.height);
            auto* words = static_cast<std::uint32_t*>(this->software_tiles_mapped);
            software::software_tile_lists empty{};
            empty.grid = software::make_tile_grid(extent.width, extent.height);
            if (!words || !software::write_triangle_dispatch(
                              {words + frame_slot * lane_bytes / 4u, static_cast<std::size_t>(lane_bytes / 4u)}, empty)) {
                return false;
            }
            static bool logged = false;
            if (!logged) {
                deren::utility::log("software raster active: GPU routing, threshold {} px", this->software_raster_threshold_px);
                logged = true;
            }
        } else if (software_raster_frame_active) {
            software::camera_parameters parameters{};
            std::memcpy(parameters.view.data(), &this->current_ubo.view, 16u * sizeof(float));
            std::memcpy(parameters.proj.data(), &this->current_ubo.proj, 16u * sizeof(float));
            parameters.width = extent.width;
            parameters.height = extent.height;
            deren::utility::vessel::vector<software::item_records> items;
            items.reserve(count);
            for (std::uint32_t index = 0u; index < count; ++index) {
                visibility_item_plan const& plan = plans[index];
                if (plan.run.source != subtilis::run_source::visible || plan.run.count == 0u || !plan.probe.classified) {
                    continue;
                }
                if (plan.probe_records.size() != plan.run.count) {
                    software_raster_frame_active = false;
                    break;
                }
                std::array<float, 16> model{};
                std::memcpy(model.data(), &leaves[index]->push.model, sizeof(model));
                items.push_back(software::item_records{
                    .item_index = index,
                    .model = model,
                    .records = std::span<meshlet const>(plan.probe_records.data(), plan.probe_records.size()),
                    .cached_projections = plan.software_projections,
                });
            }
            bool const triangles = this->software_visibility->triangles_active();
            std::expected<software::software_tile_lists, software::software_error> lists =
                std::unexpected(software::software_error::invalid_reference);
            if (software_raster_frame_active && triangles) {
                software::software_tile_lists direct{};
                direct.grid = software::make_tile_grid(extent.width, extent.height);
                direct.item_count = static_cast<std::uint32_t>(items.size());
                bool valid = true;
                for (auto const& plan : plans) {
                    if (!plan.software_dispatch_valid ||
                        plan.software_dispatch.size() > software::software_entry_budget - direct.entries.size()) {
                        valid = false;
                        break;
                    }
                    direct.cluster_count += plan.probe.software;
                    direct.entries.insert(direct.entries.end(), plan.software_dispatch.begin(), plan.software_dispatch.end());
                }
                if (valid) {
                    direct.entry_count = static_cast<std::uint32_t>(direct.entries.size());
                    lists = std::move(direct);
                }
            } else if (software_raster_frame_active) {
                lists = software::build_tile_lists(items, parameters, this->software_raster_threshold_px,
                                                   software::software_entry_budget, software_metric);
            }
            std::uint64_t const lane_bytes = software::software_tiles_bytes(extent.width, extent.height);
            auto* const tile_words = static_cast<std::uint32_t*>(this->software_tiles_mapped);
            bool published = lists.has_value() && tile_words != nullptr && this->software_tiles_buffer &&
                             lane_bytes <= this->software_tiles_buffer->size() / this->frame_ring().slot_count() &&
                             static_cast<std::uint64_t>(frame_slot + 1u) * lane_bytes <= this->software_tiles_buffer->size();
            if (published) {
                std::span<std::uint32_t> lane{tile_words +
                                                  (static_cast<std::size_t>(frame_slot) * lane_bytes / sizeof(std::uint32_t)),
                                              static_cast<std::size_t>(lane_bytes / sizeof(std::uint32_t))};
                published =
                    triangles ? software::write_triangle_dispatch(lane, *lists) : software::write_tile_lists(lane, *lists);
            }
            if (published && this->screenshot_requested && std::getenv("DEREN_SOFTWARE_IMAGES_CAPTURE") &&
                !this->hzb_cull_active_frame) {
                // Snapshot the CPU oracle from the same camera, CSR and immutable source geometry.
                // THE ORACLE GATE: reset per capture, set from the actual rasterization below (runtime.readback.cppm
                // reads it and refuses to publish GPU-only images when the reference did not rasterize).
                this->software_capture_oracle_ok = false;
                // Read the published record order, since the software IDs name the reordered suffix.
                deren::utility::vessel::vector<deren::utility::vessel::vector<std::array<float, 3>>> positions(count);
                deren::utility::vessel::vector<deren::utility::vessel::vector<meshlet>> records(count);
                deren::utility::vessel::vector<software::reference_item> references;
                references.reserve(items.size());
                for (auto const& item : items) {
                    auto const* leaf = leaves[item.item_index];
                    if (!leaf->subtilis_geometry) {
                        continue;
                    }
                    auto const& source = leaf->subtilis_geometry->source();
                    auto& vertices = positions[item.item_index];
                    vertices.resize(source.vertex_count());
                    auto const bytes = source.vertices();
                    for (std::size_t v = 0; v < vertices.size(); ++v) {
                        std::memcpy(vertices[v].data(), bytes.data() + v * source.vertex_stride(), sizeof(float) * 3u);
                    }
                    auto& ordered = records[item.item_index];
                    deren::utility::vessel::vector<std::uint32_t> order(item.records.size());
                    auto metrics = software::prepare_camera(parameters);
                    if (!metrics) {
                        continue;
                    }
                    auto const split =
                        software::split_records(item, *metrics, this->software_raster_threshold_px, order, software_metric);
                    if (split.record_count != item.records.size()) {
                        continue;
                    }
                    for (auto index : order) {
                        ordered.push_back(item.records[index]);
                    }
                    references.push_back({.item_index = item.item_index,
                                          .model = item.model,
                                          .base_vertex = 0,
                                          .records = ordered,
                                          .positions = vertices,
                                          .indices = source.indices(),
                                          .double_sided = (this->material_flags_of(*leaf) & 8u) != 0u});
                }
                // CSR remains an independent screenshot-only oracle, never production triangle routing.
                auto oracle_lists = triangles
                                        ? software::build_tile_lists(items, parameters, this->software_raster_threshold_px,
                                                                     software::software_entry_budget, software_metric)
                                        : lists;
                // DIAGNOSTIC NEGATIVE CONTROL (M4 Task 3 closeout): `DEREN_SOFTWARE_ORACLE_FAIL=1` forces the
                // same outcome as a scene whose stored geometry cannot be rasterized, so the readback's
                // oracle gate can be exercised on a scene that would otherwise pass.
                bool const forced_oracle_failure = std::getenv("DEREN_SOFTWARE_ORACLE_FAIL") != nullptr;
                auto reference = oracle_lists && !forced_oracle_failure
                                     ? software::rasterize_tiles(*oracle_lists, {.camera = parameters, .items = references})
                                     : std::expected<software::software_image, software::software_error>{
                                           std::unexpected(software::software_error::invalid_reference)};
                if (!reference) {
                    for (auto const& entry : lists->entries) {
                        auto const found = std::ranges::find_if(
                            references, [&](auto const& candidate) { return candidate.item_index == entry.item_index; });
                        if (found == references.end() || entry.meshlet_id >= found->records.size()) {
                            deren::utility::log("software CPU diagnostic: missing item {} record {}", entry.item_index,
                                                entry.meshlet_id);
                            break;
                        }
                        auto const& record = found->records[entry.meshlet_id];
                        if (static_cast<std::uint64_t>(record.first_index) + record.index_count > found->indices.size()) {
                            deren::utility::log("software CPU diagnostic: item {} first {} count {} indices {}",
                                                entry.item_index, record.first_index, record.index_count,
                                                found->indices.size());
                            break;
                        }
                        for (auto index : found->indices.subspan(record.first_index, record.index_count)) {
                            if (index >= found->positions.size()) {
                                deren::utility::log("software CPU diagnostic: vertex {} outside {}", index,
                                                    found->positions.size());
                                break;
                            }
                        }
                    }
                }
                if (reference) {
                    auto const prefix = std::string(std::getenv("DEREN_SOFTWARE_IMAGES_CAPTURE"));
                    std::ofstream depth_file(prefix + "-cpu-depth.u32", std::ios::binary | std::ios::out | std::ios::noreplace);
                    std::ofstream id_file(prefix + "-cpu-id.u32", std::ios::binary | std::ios::out | std::ios::noreplace);
                    depth_file.write(reinterpret_cast<char const*>(reference->depth_bits.data()),
                                     reference->depth_bits.size() * sizeof(std::uint32_t));
                    id_file.write(reinterpret_cast<char const*>(reference->id.data()),
                                  reference->id.size() * sizeof(std::uint32_t));
                    this->software_capture_oracle_ok = static_cast<bool>(depth_file) && static_cast<bool>(id_file);
                    if (!this->software_capture_oracle_ok) {
                        deren::utility::log("software CPU capture: FAIL writing oracle");
                    }
                } else {
                    this->software_capture_oracle_ok = false;
                    deren::utility::log(
                        forced_oracle_failure
                            ? "software CPU capture: FAIL reference rasterization (forced by DEREN_SOFTWARE_ORACLE_FAIL)"
                            : "software CPU capture: FAIL reference rasterization");
                }
            }
            if (!published) {
                software_raster_frame_active = false;
                this->software_raster_active_frame = false;
                auto* const lane_bytes_base = static_cast<std::byte*>(this->meshlet_culled_mapped);
                for (visibility_item_plan& plan : plans) {
                    if (plan.run.source != subtilis::run_source::visible || plan.run.count == 0u) {
                        continue;
                    }
                    if (lane_bytes_base != nullptr && plan.probe_records.size() == plan.run.count) {
                        auto* const records = reinterpret_cast<meshlet*>(
                            lane_bytes_base +
                            (static_cast<std::size_t>(frame_slot) * deren::engine::meshlet_capacity + plan.run.base) *
                                sizeof(meshlet));
                        std::ranges::copy(plan.probe_records, records);
                    }
                    plan.block.geometry.index_count = plan.run.count;
                }
                static bool logged_fallback = false;
                if (!logged_fallback) {
                    logged_fallback = true;
                    deren::utility::log(
                        "software raster: this frame refused the complete work list; restored the full hardware meshlet runs");
                }
            } else {
                this->software_active_tile_count = triangles ? lists->entry_count : software::active_tile_count(*lists);
                static bool logged_activation = false;
                if (triangle_edge_routing && !logged_activation) {
                    deren::utility::log("software routing: triangle-edge metric active");
                }
                if (!logged_activation) {
                    logged_activation = true;
                    deren::utility::log(
                        "software raster active: threshold {} px, {} software cluster(s), {} work entries in {} x {} tile grid",
                        this->software_raster_threshold_px, lists->cluster_count, lists->entry_count, lists->grid.tiles_x,
                        lists->grid.tiles_y);
                }
                static std::uint64_t raster_frames = 0u;
                static std::uint64_t raster_clusters = 0u;
                static std::uint64_t raster_entries = 0u;
                static std::uint64_t raster_tiles_max = 0u;
                ++raster_frames;
                raster_clusters += lists->cluster_count;
                raster_entries += lists->entry_count;
                raster_tiles_max = std::max<std::uint64_t>(raster_tiles_max, lists->max_tile_entries);
                if (raster_frames % 120u == 0u) {
                    deren::utility::log("software raster: {} frames; {:.1f} software clusters/frame; {:.1f} work "
                                        "entries/frame; max tile {}; budget {}",
                                        raster_frames,
                                        static_cast<double>(raster_clusters) / static_cast<double>(raster_frames),
                                        static_cast<double>(raster_entries) / static_cast<double>(raster_frames),
                                        raster_tiles_max, software::software_entry_budget);
                }
            }
        }
        if (!histories.empty()) {
            for (uint32_t index = 0; index < count; ++index) {
                auto saved = this->subtilis_histories.find(leaves[index]);
                if (saved == this->subtilis_histories.end()) {
                    continue;
                }
                if (plans[index].run.reason != subtilis::fallback_reason::none) {
                    histories[index].reset();
                }
                saved->second.cut = std::move(histories[index]);
            }
        }
        if (this->subtilis_active_frame && this->gpu_timings_enabled) {
            this->subtilis_cut_wall_us +=
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - planning_started).count();
            for (auto const& plan : plans) {
                this->subtilis_cut_work_us += plan.cut_us;
            }
            this->subtilis_cut_items += count;
            ++this->subtilis_cut_frames;
            if (this->subtilis_cut_frames % 120 == 0) {
                deren::utility::log("subtilis CPU cut: frames {}, work {} us/frame, wall {} us/frame, {} us/item",
                                    this->subtilis_cut_frames,
                                    this->subtilis_cut_work_us / static_cast<double>(this->subtilis_cut_frames),
                                    this->subtilis_cut_wall_us / static_cast<double>(this->subtilis_cut_frames),
                                    this->subtilis_cut_work_us / static_cast<double>(this->subtilis_cut_items));
            }
        }
        // the per-frame classification work is accumulated EVERY probe frame (not only the capture frame), so the JSON
        // can report both this frame's work and the session average the CPU-cost report quotes. It is WORK summed over
        // the existing per-item planning workers (the phase this runs in), not wall time.
        double software_probe_classify_frame_us = 0.0;
        if (software_probe_frame_active) {
            for (visibility_item_plan const& plan : plans) {
                software_probe_classify_frame_us += plan.probe_us;
            }
            software_probe_classify_us_total += software_probe_classify_frame_us;
            ++software_probe_classify_frames;
        }
        // ---- M4 TASK 1: THE CAPTURE-FRAME WORKLOAD DUMP (the measurement's evidence file) ----
        // On the screenshot frame the probe (a) re-derives the frame's tile lists at BOTH measured thresholds from the
        // capture frame's HOST copies of the selected records - the same classification the per-frame split used,
        // re-run through the module's whole-frame entry point so the dump's tile data is the module's answer, not
        // a second implementation - (b) cross-checks the per-item counts against phase 2's split, and (c) writes the
        // deterministic JSON the analysis script reads. The tile lists are the module's MEASUREMENT form:
        // over-capacity tiles are reported exactly (counts + max), because this dump decides the default capacity
        // (32 vs 64, spec §9 Q7); no production path uses that form.
        if (software_probe_frame_active && this->screenshot_requested && software_probe_camera) {
            auto const bin_started = std::chrono::steady_clock::now();
            software::camera_parameters probe_parameters{};
            std::memcpy(probe_parameters.view.data(), &this->current_ubo.view, 16u * sizeof(float));
            std::memcpy(probe_parameters.proj.data(), &this->current_ubo.proj, 16u * sizeof(float));
            probe_parameters.width = extent.width;
            probe_parameters.height = extent.height;
            deren::utility::vessel::vector<software::item_records> probe_items;
            probe_items.reserve(count);
            for (std::uint32_t index = 0u; index < count; ++index) {
                visibility_item_plan const& plan = plans[index];
                if (plan.run.source != subtilis::run_source::visible || plan.run.count == 0u || !plan.probe.classified) {
                    continue;
                }
                std::array<float, 16> model{};
                std::memcpy(model.data(), &leaves[index]->push.model, sizeof(model));
                probe_items.push_back(software::item_records{
                    .item_index = index,
                    .model = model,
                    .records = std::span<meshlet const>(plan.probe_records.data(), plan.probe_records.size()),
                });
            }
            auto const items_built = std::chrono::steady_clock::now();
            auto const primary = software::build_tile_lists_measure(
                probe_items, probe_parameters, software::threshold_px_default, software::tile_entry_capacity_default);
            auto const primary_built = std::chrono::steady_clock::now();
            auto const secondary = software::build_tile_lists_measure(
                probe_items, probe_parameters, software::threshold_px_secondary, software::tile_entry_capacity_default);
            auto const bin_finished = std::chrono::steady_clock::now();
            auto const micros = [](auto const begin, auto const end) {
                return std::chrono::duration<double, std::micro>(end - begin).count();
            };
            double const items_us = micros(bin_started, items_built);
            double const primary_us = micros(items_built, primary_built);
            double const secondary_us = micros(primary_built, bin_finished);
            double const bin_us = items_us + primary_us + secondary_us;
            double const classify_frame_us = software_probe_classify_frame_us;
            double const classify_session_us =
                software_probe_classify_frames == 0u
                    ? classify_frame_us
                    : software_probe_classify_us_total / static_cast<double>(software_probe_classify_frames);
            // the cross-check: the per-item split phase 2 published must equal the split re-derived from the capture
            // frame's host copy, the host copy must be complete, and the just-written lane sample must verify
            bool self_check = true;
            std::uint32_t mismatch_item = 0xFFFFFFFFu;
            for (std::size_t position = 0u; position < probe_items.size(); ++position) {
                visibility_item_plan const& plan = plans[probe_items[position].item_index];
                software::item_split const& rederived = primary.items[position];
                bool const consistent =
                    plan.probe.classified && plan.probe.selected == rederived.record_count &&
                    plan.probe.hardware == rederived.hardware_count && plan.probe.software == rederived.software_count &&
                    plan.probe.hardware_triangles == rederived.hardware_triangles &&
                    plan.probe.software_triangles == rederived.software_triangles &&
                    plan.probe_records.size() == plan.run.count && (plan.probe.software == 0u || plan.probe.lane_sample_ok);
                if (!consistent) {
                    self_check = false;
                    if (mismatch_item == 0xFFFFFFFFu) {
                        mismatch_item = probe_items[position].item_index;
                    }
                }
            }
            if (!self_check) {
                deren::utility::log("software raster workload probe: SELF-CHECK FAILED - the phase-2 split differs from the "
                                    "host-copy re-derivation, "
                                    "a host copy is incomplete, or the lane sample does not match (item {}); the dump is "
                                    "written but the analysis must "
                                    "reject it",
                                    mismatch_item);
            }
            // ---- the deterministic JSON ----
            std::uint32_t hardware_clusters = 0u;
            std::uint32_t software_clusters = 0u;
            std::uint32_t software_clusters_secondary = 0u;
            std::uint64_t hardware_triangles = 0u;
            std::uint64_t software_triangles = 0u;
            std::uint64_t software_triangles_secondary = 0u;
            std::uint64_t total_clusters = 0u;
            std::uint64_t total_triangles = 0u;
            std::uint32_t classified_items = 0u;
            for (std::size_t position = 0u; position < probe_items.size(); ++position) {
                software::item_split const& one = primary.items[position];
                software::item_split const& two = secondary.items[position];
                total_clusters += one.record_count;
                total_triangles += one.hardware_triangles + one.software_triangles;
                hardware_clusters += one.hardware_count;
                software_clusters += one.software_count;
                hardware_triangles += one.hardware_triangles;
                software_triangles += one.software_triangles;
                software_clusters_secondary += two.software_count;
                software_triangles_secondary += two.software_triangles;
                ++classified_items;
            }
            std::ofstream output(software_probe_path, std::ios::trunc);
            auto const write_float = [&output](float const value) {
                char text[32] = {};
                std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
                output << text;
            };
            auto const write_double = [&output](double const value) {
                char text[40] = {};
                std::snprintf(text, sizeof(text), "%.17g", value);
                output << text;
            };
            auto const write_capacity = [&output](software::software_tile_plan const& plan, char const* const band) {
                std::uint32_t overflow_32 = 0u;
                std::uint32_t overflow_64 = 0u;
                for (std::uint32_t const count : plan.counts) {
                    if (count > 32u) {
                        ++overflow_32;
                    }
                    if (count > 64u) {
                        ++overflow_64;
                    }
                }
                output << "{\"tile_count\": " << plan.grid.tile_count() << ", \"entry_count\": " << plan.entry_count
                       << ", \"max_tile_entries\": " << plan.max_tile_entries << ", \"overflow_tiles_at_32\": " << overflow_32
                       << ", \"overflow_tiles_at_64\": " << overflow_64
                       << ", \"overflow_at_32\": " << (overflow_32 != 0u ? "true" : "false")
                       << ", \"overflow_at_64\": " << (overflow_64 != 0u ? "true" : "false") << ", \"band\": \"" << band
                       << "\"}";
            };
            output << "{\n";
            output << "  \"kind\": \"software-raster-workload\",\n";
            output << "  \"version\": 1,\n";
            output << "  \"frame\": {\"index\": " << software_probe_frame << ", \"ring_slot\": " << frame_slot << "},\n";
            output << "  \"extent\": {\"width\": " << extent.width << ", \"height\": " << extent.height << "},\n";
            output << "  \"camera\": {\"pose\": {\"yaw\": ";
            write_float(this->camera.yaw);
            output << ", \"pitch\": ";
            write_float(this->camera.pitch);
            output << ", \"distance\": ";
            write_float(this->camera.distance);
            output << ", \"target\": [";
            write_float(this->camera.target.x);
            output << ", ";
            write_float(this->camera.target.y);
            output << ", ";
            write_float(this->camera.target.z);
            output << "]}, \"view\": [";
            for (std::size_t index = 0u; index < 16u; ++index) {
                if (index != 0u) {
                    output << ", ";
                }
                write_float(probe_parameters.view[index]);
            }
            output << "], \"proj\": [";
            for (std::size_t index = 0u; index < 16u; ++index) {
                if (index != 0u) {
                    output << ", ";
                }
                write_float(probe_parameters.proj[index]);
            }
            output << "]},\n";
            output << "  \"thresholds_px\": [1, 2],\n";
            output << "  \"tiles\": {\"size\": " << software::tile_size << ", \"tiles_x\": " << primary.grid.tiles_x
                   << ", \"tiles_y\": " << primary.grid.tiles_y << ", \"entry_capacity\": " << primary.entry_capacity << "},\n";
            output << "  \"totals\": {\"items\": " << count << ", \"classified_items\": " << classified_items
                   << ", \"clusters\": " << total_clusters << ", \"triangles\": " << total_triangles
                   << ", \"hardware_clusters\": " << hardware_clusters << ", \"software_clusters\": " << software_clusters
                   << ", \"hardware_triangles\": " << hardware_triangles << ", \"software_triangles\": " << software_triangles
                   << ", \"software_clusters_2_0\": " << software_clusters_secondary
                   << ", \"software_triangles_2_0\": " << software_triangles_secondary << "},\n";
            output << "  \"capacity\": {\"1.0\": ";
            write_capacity(primary, "1.0");
            output << ", \"2.0\": ";
            write_capacity(secondary, "2.0");
            output << "},\n";
            output << "  \"cost_us\": {\"classify_frame\": ";
            write_double(classify_frame_us);
            output << ", \"classify_session_avg\": ";
            write_double(classify_session_us);
            output << ", \"bin_frame\": ";
            write_double(bin_us);
            output << ", \"bin_items\": ";
            write_double(items_us);
            output << ", \"bin_primary\": ";
            write_double(primary_us);
            output << ", \"bin_secondary\": ";
            write_double(secondary_us);
            output << ", \"probe_frame_index\": " << software_probe_frame << "},\n";
            output << "  \"self_check\": {\"primary_split_matches_phase2\": " << (self_check ? "true" : "false") << "},\n";
            output << "  \"tile_counts_1_0\": [";
            for (std::size_t index = 0u; index < primary.counts.size(); ++index) {
                if (index != 0u) {
                    output << ", ";
                }
                output << primary.counts[index];
            }
            output << "],\n";
            output << "  \"tile_counts_2_0\": [";
            for (std::size_t index = 0u; index < secondary.counts.size(); ++index) {
                if (index != 0u) {
                    output << ", ";
                }
                output << secondary.counts[index];
            }
            output << "],\n";
            output << "  \"items\": [\n";
            for (std::size_t position = 0u; position < probe_items.size(); ++position) {
                software::item_split const& one = primary.items[position];
                software::item_split const& two = secondary.items[position];
                output << "    {\"index\": " << probe_items[position].item_index
                       << ", \"source\": \"visible\", \"selected\": " << one.record_count
                       << ", \"hardware\": " << one.hardware_count << ", \"software\": " << one.software_count
                       << ", \"hardware_2_0\": " << two.hardware_count << ", \"software_2_0\": " << two.software_count
                       << ", \"triangles\": " << (one.hardware_triangles + one.software_triangles)
                       << ", \"hardware_triangles\": " << one.hardware_triangles
                       << ", \"software_triangles\": " << one.software_triangles << ", \"model\": [";
                for (std::size_t element = 0u; element < probe_items[position].model.size(); ++element) {
                    if (element != 0u) {
                        output << ", ";
                    }
                    write_float(probe_items[position].model[element]);
                }
                output << "]}" << (position + 1u == probe_items.size() ? "\n" : ",\n");
            }
            output << "  ]\n";
            output << "}\n";
            if (!output) {
                deren::utility::log("software raster workload probe: FAIL writing '{}'", software_probe_path);
            } else {
                deren::utility::log("software raster workload probe: frame {}: items {} (classified {}), clusters {} (hw {} / "
                                    "sw 1.0 {} / sw 2.0 {}), "
                                    "tile max 1.0 {} / 2.0 {}, classify {:.3f} us work, bin {:.3f} us -> '{}'",
                                    software_probe_frame, count, classified_items, total_clusters, hardware_clusters,
                                    software_clusters, software_clusters_secondary, primary.max_tile_entries,
                                    secondary.max_tile_entries, classify_frame_us, bin_us, software_probe_path);
            }
        }
        // Capture-only observation of the published CPU runs, before any GPU HZB compaction.
        // The existing offline probe reads this layout; no table or draw metadata is changed.
        if (auto const* path = std::getenv("DEREN_CLUSTER_PROBE_DUMP"); path && this->screenshot_requested) {
            std::ofstream dump(path, std::ios::binary);
            auto write = [&](auto const& value) { dump.write(reinterpret_cast<char const*>(&value), sizeof(value)); };
            write(extent.width);
            write(extent.height);
            dump.write(reinterpret_cast<char const*>(&this->current_ubo.view), 16 * sizeof(float));
            dump.write(reinterpret_cast<char const*>(&this->current_ubo.proj), 16 * sizeof(float));
            write(count);
            for (uint32_t index = 0; index < count; ++index) {
                auto const& run = plans[index].run;
                dump.write(reinterpret_cast<char const*>(&leaves[index]->push.model), 16 * sizeof(float));
                write(run.count);
                auto records = std::span<meshlet const>(leaves[index]->meshlets).first(run.count);
                if (run.source == subtilis::run_source::visible) {
                    auto const* base = static_cast<std::byte const*>(this->meshlet_culled_mapped);
                    auto offset = (static_cast<std::size_t>(frame_slot) * meshlet_capacity + run.base) * sizeof(meshlet);
                    records = {reinterpret_cast<meshlet const*>(base + offset), run.count};
                }
                for (auto const& record : records) {
                    std::array<float, 5> row{record.center_x, record.center_y, record.center_z, record.radius,
                                             static_cast<float>(record.index_count)};
                    dump.write(reinterpret_cast<char const*>(row.data()), sizeof(row));
                }
            }
            deren::utility::log("cluster probe: {} items written to {} ({})", count, path, dump.good() ? "ok" : "failed");
        }
        auto const visibility_phase4_started = std::chrono::steady_clock::now();
        // ---- PHASE 4: RECORD. The planner above is per item and order-free; the RHI commands are not.
        // With mergeable segments the item ranges record concurrently into separate recorders and the pass
        // executes the segments in item order inside its rendering instance. Without them this is the
        // original serial path. Command-buffer state, the heap push window and the item table preserve the
        // same final ordering in both paths. ----
        this->visibility_recovery_draws.clear();
        if (this->hzb_recovery_active_frame) {
            this->visibility_recovery_draws.reserve(count);
        }
        struct range_totals {
            uint32_t input_count = 0;
            uint32_t selected_count = 0;
            uint32_t fallback_count = 0;
            std::uint64_t input_triangles = 0;
            std::uint64_t selected_triangles = 0;
            std::uint32_t candidates = 0;
            deren::utility::vessel::vector<visibility_recovery_draw> recovery;
        };
        uint32_t input_count = 0;
        uint32_t selected_count = 0;
        uint32_t fallback_count = 0;
        std::uint64_t input_triangles = 0;
        std::uint64_t selected_triangles = 0;
        auto record_range = [&](rhi::command_recorder& target, std::uint32_t const begin, std::uint32_t const end,
                                range_totals& totals) -> bool {
            std::optional<rhi::cull_mode> recorded_cull;
            for (std::uint32_t index = begin; index < end; ++index) {
                visibility_item_plan& plan = plans[index];
                if (recorded_cull != plan.cull) {
                    target.set_cull_mode(plan.cull);
                    recorded_cull = plan.cull;
                }
                static_assert(runtime::mesh_command_capacity == deren::engine::visibility::hzb::hzb_mesh_command_capacity);
                static_assert(runtime::visibility_command_run == deren::engine::visibility::hzb::hzb_visibility_command_run);
                // ---- THE HZB CULL LANE'S PER-ITEM DESCRIPTION (spec §4.3) ----
                if (this->hzb_cull_active_frame && this->hzb_items_mapped != nullptr && !plan.gpu_cut) {
                    bool const cut_visible = deren::engine::visibility::apply_hzb_run(plan.row, plan.block, plan.run);
                    std::uint32_t const candidates = cut_visible ? plan.run.count : 0u;
                    auto* const table = static_cast<pass::hzb_item*>(this->hzb_items_mapped);
                    table[static_cast<std::size_t>(frame_slot) * pass::hzb_cull_item_capacity + index] =
                        pass::hzb_item{.meshlet_base = plan.run.base,
                                       .candidate_count = candidates,
                                       .source = cut_visible ? pass::hzb_item_source_culled : pass::hzb_item_source_unculled,
                                       .pad = plan.block.geometry.index_count};
                    totals.candidates += candidates;
                    if (this->hzb_recovery_active_frame) {
                        auto const recovery_index = static_cast<std::size_t>(frame_slot) * runtime::mesh_command_capacity +
                                                    runtime::hzb_recovery_command_run + index;
                        commands[recovery_index] = rhi::mesh_task_command{.groups_x = 0u, .groups_y = 1u, .groups_z = 1u};
                        if (cut_visible) {
                            totals.recovery.push_back(visibility_recovery_draw{plan.block, plan.cull, index});
                            totals.recovery.back().block.pad = 1u;
                        }
                    }
                }
                if (!runtime::visibility_items_write(this, index, std::as_bytes(std::span(&plan.row, 1u)))) {
                    return false;
                }
                if (!runtime::push_raw_block(this, target, std::as_bytes(std::span(&plan.block, 1u)))) {
                    return false;
                }
                std::size_t const command_index = static_cast<std::size_t>(frame_slot) * runtime::mesh_command_capacity +
                                                  runtime::visibility_command_run + index;
                if (!plan.gpu_cut) {
                    commands[command_index] =
                        rhi::mesh_task_command{.groups_x = plan.block.geometry.index_count, .groups_y = 1u, .groups_z = 1u};
                }
                std::uint64_t const offset = static_cast<std::uint64_t>(command_index) * rhi::mesh_task_command_size;
                if (target.draw_mesh_tasks_indirect(*this->mesh_indirect_buffer, offset, 1u, rhi::mesh_task_command_size) !=
                    rhi::error::ok) {
                    return false;
                }
                totals.input_count += plan.input_count;
                totals.selected_count += plan.selected_count;
                totals.fallback_count += plan.fallback_count;
                totals.input_triangles += plan.input_triangles;
                totals.selected_triangles += plan.selected_triangles;
            }
            return true;
        };
        auto merge_totals = [&](range_totals const& totals) {
            input_count += totals.input_count;
            selected_count += totals.selected_count;
            fallback_count += totals.fallback_count;
            input_triangles += totals.input_triangles;
            selected_triangles += totals.selected_triangles;
            this->hzb_cull_candidate_total += totals.candidates;
            for (auto const& draw : totals.recovery) {
                this->visibility_recovery_draws.push_back(draw);
            }
        };
        // ---- THE GPU CUT (M2) ----
        // One workgroup per GPU-cut item selects its run and writes its command; this dispatch must precede every
        // segment that draws those items. The item table is host-mapped and copied per frame, so no descriptor
        // is needed: item/group/reference/cluster/output/command addresses all travel as buffer device addresses.
        std::uint32_t gpu_cut_items = 0u;
        for (auto const& plan : plans) {
            if (plan.gpu_cut) {
                ++gpu_cut_items;
            }
        }
        std::uint32_t gpu_cut_paged_items = 0u;
        if (gpu_cut_items != 0u) {
            if (gpu_cut_items > subtilis::cut_item_capacity) {
                return false;
            }
            auto const view = subtilis::make_item_view(glm::mat4(1.0f), this->current_ubo.view, this->current_ubo.proj,
                                                       extent.width, extent.height);
            auto* const frame_bytes = static_cast<std::byte*>(this->subtilis_cut_items_mapped) +
                                      static_cast<std::size_t>(frame_slot) * subtilis::cut_frame_bytes();
            auto* const frame = reinterpret_cast<subtilis::cut_frame*>(frame_bytes);
            std::memcpy(frame->view, &view.selection.view, sizeof(frame->view));
            std::memcpy(frame->projection, &view.selection.projection, sizeof(frame->projection));
            frame->width = view.selection.width;
            frame->height = view.selection.height;
            frame->near_plane = view.selection.near_plane;
            frame->target_error_px = this->subtilis_error_px;
            frame->kind = view.selection.kind == subtilis::projection_kind::perspective ? 1u : 2u;
            frame->item_offset = static_cast<std::uint32_t>(sizeof(subtilis::cut_frame));
            frame->item_stride = static_cast<std::uint32_t>(sizeof(subtilis::cut_item));
            frame->item_capacity = subtilis::cut_item_capacity;
            auto* const items = reinterpret_cast<subtilis::cut_item*>(frame_bytes + sizeof(subtilis::cut_frame));
            std::uint32_t item = 0u;
            auto const log_page_stats = [&](subtilis::page_install_stats const& page_stats) {
                if (page_stats.overflow != 0u) {
                    deren::utility::log(
                        "subtilis pages: request buffer overflowed at frame {} ({} requests, {} installed, {} pending)",
                        frame_slot, page_stats.requests, page_stats.installed, page_stats.pending);
                }
                if (page_stats.abandoned != 0u) {
                    deren::utility::log(
                        "subtilis pages: abandoned {} failed page upload(s), returning them to absent at frame {}",
                        page_stats.abandoned, frame_slot);
                }
                if (page_stats.page_misses != 0u) {
                    deren::utility::log("subtilis pages: {} item(s) fell back to LOD0 on a page miss at frame {}",
                                        page_stats.page_misses, frame_slot);
                }
                if (page_stats.evicted != 0u) {
                    deren::utility::log("subtilis pages: evicted {} page(s) to install a request at frame {}",
                                        page_stats.evicted, frame_slot);
                }
                if (page_stats.submitted != 0u) {
                    deren::utility::log("subtilis pages: queued {} page(s), {} bytes, {} pending at frame {}",
                                        page_stats.submitted, page_stats.bytes, page_stats.pending, frame_slot);
                }
                if (page_stats.installed != 0u) {
                    deren::utility::log("subtilis pages: installed {} page(s) at frame {}", page_stats.installed, frame_slot);
                }
            };
            // INSTALL IN A ROTATED ORDER: one source may not consume the whole global budget
            // every frame. Each source gets a fair byte slice (at least one page-sized floor),
            // and the starting point advances so a source at the front of the plan list cannot
            // starve the rest. The item list below is still built in plan order.
            deren::utility::vessel::vector<std::size_t> page_install_order;
            deren::utility::vessel::vector<subtilis::uploaded_geometry const*> seen_sources;
            for (std::size_t index = 0; index < plans.size(); ++index) {
                auto const& plan = plans[index];
                if (!plan.gpu_cut) {
                    continue;
                }
                auto const& source = *plan.cut_source;
                auto& retained = this->subtilis_page_frames[frame_slot];
                bool const prepared = std::ranges::any_of(retained, [&](auto const& value) { return value.get() == &source; });
                bool const seen = std::ranges::any_of(seen_sources, [&](auto const* value) { return value == &source; });
                if (!prepared && !seen) {
                    seen_sources.push_back(&source);
                    page_install_order.push_back(index);
                }
            }
            constexpr std::uint64_t fair_page_floor = 64ull << 10;
            std::uint64_t remaining_budget = this->subtilis_page_budget_left;
            std::size_t const install_count = page_install_order.size();
            std::size_t const install_start = install_count == 0 ? 0 : this->subtilis_page_install_cursor % install_count;
            std::size_t first_unserved = install_count;
            for (std::size_t round = 0; round < install_count; ++round) {
                if (remaining_budget == 0) {
                    first_unserved = std::min(first_unserved, round);
                }
                auto const plan_index = page_install_order[(install_start + round) % install_count];
                auto& plan = plans[plan_index];
                auto& source = *plan.cut_source;
                auto const configured = source.configure_page_frames(this->frame_ring().slot_count());
                if (configured != rhi::error::ok) {
                    deren::utility::log("subtilis pages: frame-buffer configuration failed ({})",
                                        static_cast<std::uint32_t>(configured));
                    return false;
                }
                std::uint64_t const fair_bytes =
                    std::max<std::uint64_t>(remaining_budget / (install_count - round), fair_page_floor);
                std::uint64_t const install_budget = std::min(remaining_budget, fair_bytes);
                std::uint32_t const max_pages = static_cast<std::uint32_t>(
                    std::min<std::uint64_t>(std::max<std::uint64_t>(fair_bytes / fair_page_floor, 1u), 1024u));
                auto const page_stats =
                    source.install_requested_pages(install_budget, static_cast<std::uint32_t>(this->subtilis_page_sequence),
                                                   frame_slot, max_pages, this->gpu_timings_enabled && time_page_copies);
                if (page_stats.abandoned != 0) {
                    deren::utility::log("subtilis pages: abandoned {} failed page upload(s) at frame {}; returning them to "
                                        "absent for a new request",
                                        page_stats.abandoned, frame_slot);
                }
                if (source.has_pending_page_upload() &&
                    std::ranges::none_of(this->subtilis_page_uploads,
                                         [&](auto const& value) { return value.get() == &source; })) {
                    this->subtilis_page_uploads.push_back(plan.cut_source);
                }
                if (page_stats.result != rhi::error::ok) {
                    deren::utility::log("subtilis pages: frame preparation failed ({})",
                                        static_cast<std::uint32_t>(page_stats.result));
                    return false;
                }
                auto const published = source.publish_page_frame(frame_slot);
                if (published != rhi::error::ok) {
                    deren::utility::log("subtilis pages: snapshot publication failed ({})",
                                        static_cast<std::uint32_t>(published));
                    return false;
                }
                remaining_budget -= std::min(remaining_budget, page_stats.bytes);
                this->subtilis_page_budget_left = remaining_budget;
                this->subtilis_page_upload_bytes += page_stats.bytes;
                this->subtilis_page_frames[frame_slot].push_back(plan.cut_source);
                log_page_stats(page_stats);
            }
            if (install_count != 0) {
                this->subtilis_page_install_cursor = (install_start + first_unserved) % install_count;
            }
            for (auto& plan : plans) {
                if (!plan.gpu_cut) {
                    continue;
                }
                auto const& source = *plan.cut_source;
                auto& cut = items[item++];
                std::memcpy(cut.model, plan.block.model.data(), sizeof(cut.model));
                cut.groups = runtime::buffer_address(*source.cut_groups());
                cut.references = runtime::buffer_address(*source.cut_references());
                cut.clusters = runtime::buffer_address(*source.cut_clusters());
                cut.meshlets = runtime::buffer_address(*this->meshlet_culled_buffer) +
                               (static_cast<std::size_t>(frame_slot) * deren::engine::meshlet_capacity + plan.space.base) *
                                   sizeof(meshlet);
                cut.command = runtime::buffer_address(*this->mesh_indirect_buffer) +
                              (static_cast<std::size_t>(frame_slot) * runtime::mesh_command_capacity +
                               runtime::visibility_command_run + plan.item_index) *
                                  rhi::mesh_task_command_size;
                cut.group_count = source.cut_group_count();
                cut.cluster_count = source.cut_cluster_count();
                cut.output_base = plan.space.base;
                cut.output_capacity = plan.space.count;
                cut.command_index = runtime::visibility_command_run + plan.item_index;
                cut.flags = 0u;
                cut.page_arena = source.page_arena() != nullptr ? runtime::buffer_address(*source.page_arena()) : 0u;
                cut.page_table =
                    source.page_table(frame_slot) != nullptr ? runtime::buffer_address(*source.page_table(frame_slot)) : 0u;
                cut.page_requests = source.page_requests(frame_slot) != nullptr
                                        ? runtime::buffer_address(*source.page_requests(frame_slot))
                                        : 0u;
                cut.page_count = cut.page_table != 0u ? source.page_count() : 0u;
                plan.row.page_table = cut.page_table;
                plan.row.page_arena = cut.page_arena;
                gpu_cut_paged_items += cut.page_count != 0u ? 1u : 0u;
                cut.request_capacity = cut.page_requests != 0u ? source.page_request_capacity() : 0u;
                cut.request_frame = static_cast<std::uint32_t>(this->subtilis_page_sequence);
                cut.lod0_count = plan.lod0_count;
            }
            std::uint64_t const items_address = runtime::buffer_address(*this->subtilis_cut_items_buffer) +
                                                static_cast<std::size_t>(frame_slot) * subtilis::cut_frame_bytes();
            this->gpu_mark_through(gpu_mark_id::subtilis_cut_begin);
            if (!this->cut_job.record(command_buffer, items_address, gpu_cut_items, *this->mesh_indirect_buffer,
                                      *this->meshlet_culled_buffer)) {
                return false;
            }
            // Publish the GPU request writes to the host domain before a later
            // completed frame slot is collected and its queue is read.
            // Coherent mapping removes invalidation, not this memory dependency.
            for (auto const& plan : plans) {
                if (!plan.gpu_cut || plan.cut_source->page_requests(frame_slot) == nullptr) {
                    continue;
                }
                rhi::buffer_barrier const requests{
                    .resource = plan.cut_source->page_requests(frame_slot),
                    .from = rhi::buffer_use::shader_write,
                    .to = rhi::buffer_use::host_read,
                };
                if (command_buffer.barrier(rhi::barrier_group{.buffers = std::span(&requests, 1)}) != rhi::error::ok) {
                    return false;
                }
            }
        }
        this->gpu_mark_through(gpu_mark_id::subtilis_cut_end);
        std::size_t const workers = segments.size();
        bool ok = true;
        if (workers == 0u) {
            range_totals totals;
            ok = record_range(command_buffer, 0u, count, totals);
            if (ok) {
                merge_totals(totals);
            }
        } else {
            deren::utility::vessel::vector<std::function<void()>> tasks;
            tasks.reserve(workers);
            deren::utility::vessel::vector<range_totals> totals(workers);
            std::atomic<bool> failed{false};
            for (std::size_t worker = 0; worker < workers; ++worker) {
                auto const begin = static_cast<std::uint32_t>((static_cast<std::uint64_t>(count) * worker) / workers);
                auto const end = static_cast<std::uint32_t>((static_cast<std::uint64_t>(count) * (worker + 1u)) / workers);
                tasks.emplace_back([&, worker, begin, end] {
                    if (failed.load(std::memory_order_relaxed)) {
                        return;
                    }
                    auto const& segment = segments[worker];
                    if (bind_segment == nullptr || !bind_segment(segment_context, segment) ||
                        !record_range(*segment, begin, end, totals[worker]) || segment->end_recording() != rhi::error::ok) {
                        failed.store(true, std::memory_order_relaxed);
                    }
                });
            }
            this->run_tasks(tasks, deren::engine::task_priority::recording);
            ok = !failed.load(std::memory_order_relaxed);
            if (ok) {
                for (auto const& worker_totals : totals) {
                    merge_totals(worker_totals);
                }
            }
        }
        if (!ok) {
            return false;
        }
        if (visibility_trace) {
            auto const now = std::chrono::steady_clock::now();
            auto const us = [](auto const from, auto const to) {
                return std::chrono::duration<double, std::micro>(to - from).count();
            };
            std::fprintf(stderr,
                         "visibility record: scan %.1f us | plan %.1f us | publish %.1f us | record %.1f us | total %.1f us\n",
                         us(visibility_phase1_started, visibility_phase2_started),
                         us(visibility_phase2_started, visibility_phase3_started),
                         us(visibility_phase3_started, visibility_phase4_started), us(visibility_phase4_started, now),
                         us(visibility_phase1_started, now));
        }
        if (this->subtilis_active_frame && !this->subtilis_logged) {
            this->subtilis_logged = true;
            deren::utility::log(
                "subtilis capacity: items {} peak {}, table {}/{}, max run {}, refused frames {}, error {} px, hysteresis {}",
                count, this->subtilis_peak_items, this->meshlet_total, meshlet_capacity, this->subtilis_max_run,
                this->subtilis_capacity_frames, this->subtilis_error_px, this->subtilis_hysteresis);
            deren::utility::log("subtilis: cut run publication: {} -> {} records, {} -> {} triangles, {} fallback item(s)",
                                input_count, selected_count, input_triangles, selected_triangles, fallback_count);
            if (this->subtilis_gpu_cut) {
                deren::utility::log("subtilis GPU cut: dispatched {} items ({} paged)", gpu_cut_items, gpu_cut_paged_items);
            }
        }
        recorded = count;
        visibility_recorded_item_count = count;
        return count > 0u;
    }

    bool runtime::record_visibility_recovery(rhi::command_buffer& command_buffer, std::uint32_t& recorded) {
        recorded = 0;
        if (!this->hzb_recovery_active_frame || !this->mesh_indirect_buffer) {
            return false;
        }
        std::uint32_t const slot = this->frame_ring().position();
        std::optional<rhi::cull_mode> recorded_cull;
        for (auto const& item : this->visibility_recovery_draws) {
            if (recorded_cull != item.cull) {
                command_buffer.set_cull_mode(item.cull);
                recorded_cull = item.cull;
            }
            if (!runtime::push_raw_block(this, command_buffer, std::as_bytes(std::span(&item.block, 1u)))) {
                return false;
            }
            auto const index = static_cast<std::uint64_t>(slot) * runtime::mesh_command_capacity +
                               runtime::hzb_recovery_command_run + item.item_index;
            if (command_buffer.draw_mesh_tasks_indirect(*this->mesh_indirect_buffer, index * rhi::mesh_task_command_size, 1u,
                                                        rhi::mesh_task_command_size) != rhi::error::ok) {
                return false;
            }
            ++recorded;
        }
        return true;
    }

    bool runtime::visibility_items_write(void* const parent, uint32_t const base, std::span<std::byte const> const records) {
        runtime* const self = static_cast<runtime*>(parent);
        if (self->visibility_items_mapped == nullptr) {
            return false;
        }
        using deren::engine::visibility::draw_item;
        if (records.size_bytes() % sizeof(draw_item) != 0) {
            return false;
        }
        uint32_t const count = static_cast<uint32_t>(records.size_bytes() / sizeof(draw_item));
        uint32_t constexpr capacity = runtime::visibility_item_capacity;
        if (base > capacity || count > capacity - base) {
            static bool logged = false;
            if (!logged) {
                logged = true;
                deren::utility::log("visibility: a run of {} items at {} does not fit the item table ({} items) - the frame "
                                    "falls back to the old geometry path",
                                    count, base, capacity);
            }
            return false;
        }
        auto* const table = static_cast<uint8_t*>(self->visibility_items_mapped);
        std::memcpy(table + (static_cast<std::size_t>(self->frame_ring().position()) * capacity + base) * sizeof(draw_item),
                    records.data(), records.size_bytes());
        return true;
    }

    bool runtime::meshlet_culled_write(void* const parent, uint32_t const base, std::span<std::byte const> const records) {
        runtime* const self = static_cast<runtime*>(parent);
        if (self->meshlet_culled_mapped == nullptr) {
            return false;
        }
        uint32_t const count = static_cast<uint32_t>(records.size_bytes() / sizeof(deren::engine::meshlet));
        if (base > deren::engine::meshlet_capacity || count > deren::engine::meshlet_capacity - base) {
            // a run past the table cannot be compacted into it: the caller answers by NOT culling (the whole run is
            // dispatched and the entry culls itself), which is always correct - the table is the meshlet budget
            static bool logged = false;
            if (!logged) {
                logged = true;
                deren::utility::log("mesh culling: a run of {} meshlets at {} does not fit the culled table ({} records) - "
                                    "that draw stays unculled",
                                    count, base, deren::engine::meshlet_capacity);
            }
            return false;
        }
        auto* const table = static_cast<uint8_t*>(self->meshlet_culled_mapped);
        std::memcpy(table + (static_cast<std::size_t>(self->frame_ring().position()) * deren::engine::meshlet_capacity + base) *
                                sizeof(deren::engine::meshlet),
                    records.data(), records.size_bytes());
        return true;
    }

    // (THE HEAP-BIND HOOK IS GONE - plan X5 B3.5: see runtime.declarations.cppm's note. A secondary inherits the
    //  descriptor heaps from the BACKEND, which derives them from the heaps it holds; this filled two raw
    //  `VkBindHeapInfoEXT` for a hook the pass layer stopped calling at abi 20.)

    void runtime::structure_record_mask_bake(void* const parent, rhi::command_buffer const& command_buffer,
                                             pass::mask_bake_request const& request) {
        // Bake and structure commands must target this frame's same contract buffer.
        runtime& self = *static_cast<runtime*>(parent);
        rhi::command_buffer* const commands = self.frame_command_buffer();
        if (commands == nullptr || commands != &command_buffer) {
            deren::utility::log("mask bake: the structure hook was called with a command buffer that is not this frame's "
                                "primary - the bake is skipped");
            return;
        }
        self.mask_bake.record(*commands, request, parent, &runtime::push_raw_block);
    }

    bool runtime::structure_skin_ready(void* const parent) noexcept {
        return static_cast<runtime*>(parent)->compute_skin.ready();
    }

    bool runtime::structure_record_skin(void* const parent, rhi::command_buffer const& command_buffer,
                                        std::span<ray_tracing::caster_level const> const casters) {
        // Skin dispatches must share the structure build's recording target.
        runtime& self = *static_cast<runtime*>(parent);
        rhi::command_buffer* const commands = self.frame_command_buffer();
        if (commands == nullptr || commands != &command_buffer) {
            deren::utility::log("compute skin: the structure hook was called with a command buffer that is not this frame's "
                                "primary - the skin dispatches are skipped");
            return false;
        }
        return self.record_compute_skin_pass(*commands, casters);
    }

    void runtime::set_shadow_enabled(bool const enabled) {
        if (this->shadow_enabled == enabled) {
            return;
        }
        this->shadow_enabled = enabled;
        ++this->shadow_content_version;
        // Only the CPU-side flag changes here: the frame loop copies light_state into the paced
        // slot's light buffer (pace_and_acquire), so this call is safe at ANY time (GUI
        // callbacks included) - it never touches memory a frame in flight may be reading. The
        // light UBO's shadow_enabled flag drives pbr.frag: when shadows are off the shader
        // skips calc_shadow entirely (fully lit), so no shadow-map clearing is needed - this
        // avoids the per-frame-slot double-buffer race that clearing once could not fix.
        this->light_state->shadow_enabled = (enabled && this->shadows_enabled) ? 1.0f : 0.0f;
        if (enabled && !this->shadows_enabled) {
            this->warn_missing_feature(
                "shadow-on", "the shadow pass has no effect: enable_shadows() did not succeed (the startup log says why)");
        }
        deren::utility::log("shadow pass {}", enabled ? "enabled" : "disabled");
    }

    void runtime::set_brdf_model(int32_t const model) const noexcept {
        // CPU-side only, like set_shadow_enabled: pace_and_acquire() copies light_state (which
        // carries the selected models in the UBO's std140 padding) into the paced slot's light
        // buffer every frame, so flipping the model mid-run never races an in-flight frame.
        this->light_state->brdf_model = static_cast<float>(std::clamp(model, 0, 3));
    }

    void runtime::set_diffuse_model(int32_t const model) const noexcept {
        this->light_state->diffuse_model = static_cast<float>(std::clamp(model, 0, 1));
    }

    void runtime::set_toon_rig(toon_rig const& rig) const noexcept {
        // A PLAIN COPY INTO THE MAPPED BLOCK, and it is safe for the reason every other once-written table here
        // is (see deren::engine::render_layout::heap_slots::toon_rig): the frame path never rewrites this block, so there is no
        // frame in flight that could read it half-written. The contract that follows from that is the caller's - write it
        // BEFORE the frame loop, not from inside a frame.
        if (this->toon_rig_mapped != nullptr) {
            std::memcpy(this->toon_rig_mapped, &rig, sizeof(rig));
        }
    }

    void runtime::set_head_basis(head_ubo const& basis) noexcept {
        this->set_head_basis(0u, basis);
    }

    void runtime::set_head_basis(uint32_t const index, head_ubo const& basis) noexcept {
        if (index >= max_game_toon_characters) {
            deren::utility::log("head frame: refusing character index {} (max {}), keeping the fallback", index,
                                max_game_toon_characters);
            return;
        }
        // CPU-side only, the same rule set_exposure and set_brdf_model follow: remember it here and let
        // pace_and_acquire copy it into the paced slot's buffer, so a call from a GUI callback or from the import
        // path can never write memory a frame in flight is reading.
        //
        // THE THREE AXES ARE REJECTED IF THEY ARE DEGENERATE rather than stored: a zero or NaN frame reaching the
        // shader's `atan2` produces a face that is black or flickering with nothing in the log to say why, and the
        // fallback frame is a usable answer where a broken one is not. The reference guards the same case in
        // `EfFaceGetHeadBasis` (`valid < 0.5`).
        //
        // `front.w` SURVIVES THE NORMALIZATION BECAUSE IT IS THE CAPTURED-FACE-FRAME FLAG, not padding (see
        // `head_ubo::front`): `1.0` says the axes came from `deren::gltf::face_frame` (`Q324`/`Q80`) and the
        // GameToon skin arm must read `right` as `Q80` instead of deriving it from the head bone's right. The
        // normalization below would otherwise overwrite it with `0.0` and silently restore the old mirror axis.
        glm::vec3 const front = glm::vec3(basis.front);
        glm::vec3 const right = glm::vec3(basis.right);
        glm::vec3 const up = glm::vec3(basis.up);
        float const front_len_sq = glm::dot(front, front);
        float const right_len_sq = glm::dot(right, right);
        float const up_len_sq = glm::dot(up, up);
        // THE FOURTH MEMBER IS A POSITION AND IT IS STORED BEFORE THE GUARD, because the guard is about the AXES:
        // `headCenter` is what `Recalculate normal` subtracts from the fragment's world position, and a frame whose
        // axes were refused still has a centre - keeping the previous one while a new one is known would make the
        // sphere normal jump between two objects' heads.
        this->head_states[index].center = basis.center;
        if (!std::isfinite(front_len_sq) || !std::isfinite(right_len_sq) || !std::isfinite(up_len_sq) ||
            front_len_sq <= 1e-8f || right_len_sq <= 1e-8f || up_len_sq <= 1e-8f) {
            deren::utility::log("head frame: refusing a degenerate basis (lengths {} {} {}), keeping the fallback",
                                front_len_sq, right_len_sq, up_len_sq);
            return;
        }
        this->head_states[index].front = glm::vec4(glm::normalize(front), basis.front.w);
        this->head_states[index].right = glm::vec4(glm::normalize(right), 0.0f);
        this->head_states[index].up = glm::vec4(glm::normalize(up), 0.0f);
    }

    void runtime::set_tone_mapping(int32_t mode) noexcept {
        this->tone_mapping = mode >= 0 && mode <= 2 ? static_cast<float>(mode) : 0.0f;
    }
    void runtime::set_environment(float rotation_degrees, float strength, int32_t background, glm::vec3 color,
                                  float blur) const noexcept {
        auto e = environment_detail::pack_environment(rotation_degrees, strength, background);
        auto b = environment_detail::pack_background({color.x, color.y, color.z}, blur);
        this->light_state->environment = {e[0], e[1], e[2], e[3]};
        this->light_state->environment_background = {b[0], b[1], b[2], b[3]};
    }

    void runtime::set_exposure(float const exposure) noexcept {
        // CPU-side only (same rule as set_brdf_model): remembered here, written into the light
        // UBO's light_count.y lane by pace_and_acquire() and pushed to the skybox pass
        this->exposure_scale = std::clamp(exposure, 0.05f, 20.0f);
    }

    float runtime::exposure() const noexcept {
        return this->exposure_scale;
    }

    void runtime::set_sun_intensity(float const scale) noexcept {
        this->sun_intensity = std::clamp(scale, 0.0f, 3.0f);
    }

    void runtime::set_sun_direction(glm::vec3 const direction) noexcept {
        float const length_sq = glm::dot(direction, direction);
        if (!(length_sq > 1e-12f)) {
            // NO DIRECTION IN A ZERO VECTOR, and normalising one would put NaNs through the shading's light
            // term and the shadow cascade fit. Ignored rather than stored, the same way the furnace mode
            // ignores the intensity slider instead of arguing with it.
            return;
        }
        float const stored_length_sq = std::max(glm::dot(this->sun_direction, this->sun_direction), 1e-12f);
        glm::vec3 const normalized = direction / std::sqrt(length_sq);
        glm::vec3 const previous = this->sun_direction / std::sqrt(stored_length_sq);
        if (glm::length(normalized - previous) < 1e-6f) {
            // THE SAME SUN AGAIN, which is the common case for a caller that mirrors this every frame - and
            // the invalidation below is not free (every shadow map re-renders), so an unchanged direction
            // stops here rather than at the comparison.
            return;
        }
        this->sun_direction = normalized;
        // Shading and shadow fitting consume the published light state, not sun_direction.
        // Keep the texel-size metadata in w when changing its world-space direction.
        this->light_state->light_dir = glm::vec4(normalized, this->light_state->light_dir.w);
        // THE CASCADES ARE FITTED IN LIGHT SPACE, so a cached fit belongs to ONE direction: the same reason a
        // new light setup invalidates it (see update_shadow_frustum).
        this->shadow_frustum_valid = false;
    }

    void runtime::set_area_light(glm::vec3 const& centre, float const half, bool const irradiance, glm::vec3 const& axis,
                                 float const penumbra) const noexcept {
        if (!(half > 0.0f)) {
            // NO AREA LIGHT: both lanes are written as a LITERAL zero. `glm::vec4(0.0f)` rather than a
            // computed expression because the shader's "is there an emitter" test is a comparison against
            // zero, and a `-0.0f` from a negated zero would still compare equal - but nothing downstream
            // should ever have to know that. This is also the byte-identical path: a frame that never asks
            // for an area light carries the zeros it carried before this call existed.
            this->light_state->area_light = glm::vec4(0.0f);
            this->light_state->area_light_axis = glm::vec4(0.0f);
            return;
        }
        // The sign of area_light.w is the energy switch, because the two appended lanes have no spare boolean
        // and the shader can read a sign for free (see light_ubo's note).
        float const signed_half = irradiance ? half : -half;
        // A zero penumbra is "no penumbra" for the shader; `penumbra` arrives from derive_area_light as
        // max(0, ...) already, and the clamp here is the last line of defence against a caller handing the
        // shading a negative radius.
        this->light_state->area_light = glm::vec4(centre, signed_half);
        this->light_state->area_light_axis = glm::vec4(axis, std::max(penumbra, 0.0f));
    }

    void runtime::set_toon_shading(float const steps, float const softness) noexcept {
        // 0 disables the cel path (plain PBR); the shader rounds to whole bands
        this->toon_steps = steps < 1.5f ? 0.0f : std::round(std::clamp(steps, 2.0f, 8.0f));
        this->toon_softness = std::clamp(softness, 0.01f, 0.5f);
    }

    void runtime::set_bloom(float const intensity, float const threshold) noexcept {
        this->bloom_intensity = std::clamp(intensity, 0.0f, 4.0f);
        // above ~0.75 the scene has almost no pixel brighter than the threshold, so nothing
        // would glow; the gui slider is limited to the same visible range
        this->bloom_threshold = std::clamp(threshold, 0.0f, 0.75f);
    }

    void runtime::set_fxaa(bool const enabled, float const subpixel, float const edge_threshold) noexcept {
        // no pipeline = the shader was never loaded: keep the flag off rather than silently
        // rendering the composite into an LDR image nothing will ever read back
        this->fxaa_on = enabled && this->pass_ready("fxaa");
        if (enabled && !this->fxaa_on) {
            this->warn_missing_feature("fxaa",
                                       "FXAA has no effect: the fxaa pipeline was not created (is fxaa.frag.spv present?)");
        }
        // ... AND A CONFIG THAT ASKS FOR FXAA AND A SCALED RENDER CHAIN GETS ONE OF THE TWO, because the two are
        // mutually exclusive rather than stacked (see post_fxaa_active): the upscale resolve is the frame's last
        // writer whenever the chain runs below the output size, so FXAA's render-resolution filter would be
        // resampled away. The flag above stays SET - at render_scale 1.0 (and on a frame whose upscale pipeline
        // is missing) FXAA is the one that runs - and this line is the one place that says which of the two the
        // frame is actually getting. `warn_missing_feature`'s once-per-key rule is what keeps it to one line.
        if (enabled && this->post_upscale_active()) {
            this->warn_missing_feature(
                "upscale", "FXAA is disabled because the render chain is scaled: the upscale resolve is this frame's last "
                           "writer and would resample an FXAA result away (set render_scale = 1.0 to use FXAA)");
        }
        this->fxaa_subpixel = std::clamp(subpixel, 0.0f, 1.0f);
        // below ~0.05 every shaded gradient counts as an edge (the whole image gets softened),
        // above ~0.5 almost nothing does; the gui slider uses the same range
        this->fxaa_edge_threshold = std::clamp(edge_threshold, 0.05f, 0.5f);
    }

    void runtime::set_point_lights(std::span<punctual_light const> lights) const noexcept {
        // CPU-side only (same rule as set_brdf_model): encode into light_state's GPU-layout
        // array; pace_and_acquire() copies the whole light UBO into the paced slot's buffer.
        uint32_t count = 0;
        for (punctual_light const& light : lights) {
            if (count >= max_punctual_lights) {
                break;
            }
            point_light& slot = this->light_state->punctual_lights[count];
            slot.position = glm::vec4(light.position, light.npr_data.y);
            // color already scaled by intensity (radiance units, as the shader expects)
            slot.color = glm::vec4(light.color * light.intensity, light.npr_mode);
            // a zero-length spot axis would encode NaNs (normalize(0) divides by 0): fall back
            // to the default downward axis so the shader's normalize() stays finite
            float const axis_length = glm::length(light.spot_direction);
            glm::vec3 const axis = axis_length > 1e-6f ? light.spot_direction / axis_length : glm::vec3(0.0f, -1.0f, 0.0f);
            slot.spot_dir = glm::vec4(axis, light.npr_data.x);
            // inner cone: cos of the inner half-angle (glTF KHR innerConeAngle when set), else the
            // legacy soft-inner derivation mix(outer, 1, 0.6) == 0.6 + 0.4 * outer. A point light has no
            // cone, so its params.z/w carry the rest of the captured nprData for the viewer's wrap/spec modes.
            float const inner_cos = light.spot_inner_cos.value_or(0.6f + 0.4f * light.spot_outer_cos);
            slot.params = light.spot ? glm::vec4(light.range, 1.0f, light.spot_outer_cos, inner_cos)
                                     : glm::vec4(light.range, 0.0f, light.npr_data.z, light.npr_data.w);
            ++count;
        }
        this->light_state->light_count.x = static_cast<float>(count);
    }

    void runtime::log_scene_tree() const noexcept {
        size_t total_nodes = 0;
        size_t leaf_count = 0;
        size_t max_depth = 0;
        deren::utility::vessel::vector<deren::utility::vessel::string> lines;
        auto const walk = [&](auto&& self, scene_tree::scene_node const& node, size_t const depth) -> void {
            ++total_nodes;
            max_depth = std::max(max_depth, depth);
            if (node.primitive_leaf != nullptr) {
                ++leaf_count;
            }
            deren::utility::vessel::string marker = node.primitive_leaf != nullptr ? " [primitive]" : "";
            lines.push_back(deren::utility::vessel::format(
                "{}{}{}", deren::utility::vessel::string(depth * 2, ' '),
                node.node_name.empty() ? deren::utility::vessel::string("<unnamed>") : node.node_name, marker));
            for (scene_tree::scene_node const& child : node.children) {
                self(self, child, depth + 1);
            }
        };
        for (scene_tree::scene_node const& root : this->get_scene().roots) {
            walk(walk, root, 0);
        }
        deren::utility::log("runtime scene tree: {} roots, {} nodes ({} leaf primitives), max depth {}",
                            this->get_scene().roots.size(), total_nodes, leaf_count, max_depth);
        for (deren::utility::vessel::string const& line : lines) {
            deren::utility::log("  {}", line);
        }
    }

    pipelines::pipeline_handle const* runtime::get_pipeline(std::string_view const pipeline_name) const noexcept {
        std::shared_lock const lock(this->access_mutex);
        // A GEOMETRY NAME LIVES IN THE MESH MAPS NOW (docs/mesh_shaders.md step 4), so the lookup asks all three: the
        // vertex registry is what is left of the non-geometry pipelines that still have one.
        if (auto const it = this->pipelines.find(pipeline_name); it != this->pipelines.end()) {
            return &it->second;
        }
        if (auto const it = this->mesh_pipelines.find(pipeline_name); it != this->mesh_pipelines.end()) {
            return &it->second;
        }
        if (auto const it = this->meshlet_pipelines.find(pipeline_name); it != this->meshlet_pipelines.end()) {
            return &it->second;
        }
        return nullptr;
    }

    std::unique_ptr<primitive> runtime::create_primitive(std::string_view const pipeline_name,
                                                         primitive_create_info const& info) {
        // The pipeline must exist (the caller names the pipeline this geometry is for), but a
        // normal_draw_primitive has DEFAULT semantics: it does not store the name, it draws with
        // whatever pipeline the recording pass binds as default (render_environment). A custom
        // draw strategy that needs a specific pipeline stores its name and requests it.
        {
            std::shared_lock const lock(this->access_mutex);
            if (!this->pipelines.contains(pipeline_name) && !this->mesh_pipelines.contains(pipeline_name) &&
                !this->meshlet_pipelines.contains(pipeline_name)) {
                return nullptr;
            }
        }

        auto result = std::make_unique<normal_draw_primitive>();
        result->subtilis_import = info.subtilis_import;
        auto upload_info = info;
        auto geometry_source = info.subtilis_geometry;
        bool admit_import = true;
        if (!geometry_source && info.subtilis_import) {
            admit_import = subtilis::admit_table(*info.subtilis_import, this->meshlet_total, meshlet_capacity).has_value();
            if (!admit_import) {
                auto const& source = *info.subtilis_import;
                upload_info.vertex_data = source.vertices();
                upload_info.vertex_count = source.vertex_count();
                upload_info.vertex_stride = source.vertex_stride();
                upload_info.index_data = {reinterpret_cast<uint8_t const*>(source.indices().data()),
                                          source.indices().size_bytes()};
                upload_info.index_count = source.lod0_index_count();
                upload_info.index_type = rhi::index_type::uint32;
                result->subtilis_import.reset();
            }
        }
        std::shared_ptr<subtilis::uploaded_geometry const> shared_generation;
        std::unique_lock import_lock(this->subtilis_upload_mutex, std::defer_lock);
        if (!geometry_source && info.subtilis_import && admit_import) {
            import_lock.lock();
            shared_generation = this->subtilis_upload_cache[info.subtilis_import->cache_key()].lock();
            if (shared_generation) {
                geometry_source = shared_generation->source_handle();
            } else {
                auto adopted = subtilis::built_geometry::adopt_imported(info.subtilis_import);
                if (!adopted) {
                    return nullptr;
                }
                geometry_source = std::allocate_shared<subtilis::built_geometry const>(
                    deren::utility::memory::allocator<subtilis::built_geometry>{}, std::move(*adopted));
            }
        }
        if (geometry_source) {
            auto const& source = *geometry_source;
            upload_info.vertex_data = source.vertices();
            upload_info.vertex_count = source.vertex_count();
            upload_info.vertex_stride = source.vertex_stride();
            upload_info.index_data = {reinterpret_cast<std::uint8_t const*>(source.indices().data()),
                                      source.indices().size_bytes()};
            upload_info.index_count = source.lod0_index_count();
            upload_info.index_type = rhi::index_type::uint32;
        }

        // ---- geometry buffers ----
        // The vertex and index buffers carry the acceleration-structure build-input usage when the
        // device has ray tracing, so a later build can read them through their device addresses
        // instead of a second copy of the geometry. The flag is the DEVICE's, not the config's: the
        // usage bit needs the extension enabled, and a buffer uploaded without it can never be built
        // from - so it is decided where the upload happens, once, and not per frame by whoever wants
        // to trace. subtilis uploads both buffers in one transfer batch when supported, waiting
        // before publication. Ordinary geometry carries initial_bytes in the creation descriptor.
        rhi::buffer_flags const geometry_flags =
            rhi::to_bits(rhi::buffer_flag::device_address) | (runtime_detail::ray_query_available_of(this->rhi_face())
                                                                  ? rhi::to_bits(rhi::buffer_flag::acceleration_structure_input)
                                                                  : rhi::no_buffer_flags);
        if (geometry_source) {
            if (!shared_generation) {
                if (!geometry_source->pages().empty() && !this->subtilis_page_arena_pool) {
                    auto pool = subtilis::page_arena_pool::create(this->core_lifetime, this->subtilis_resident_page_budget);
                    if (!pool) {
                        deren::utility::log("subtilis pages: shared page arena creation failed ({} bytes, error {}); paged "
                                            "geometry will not be uploaded",
                                            this->subtilis_resident_page_budget, static_cast<std::uint32_t>(pool.error()));
                        return nullptr;
                    }
                    this->subtilis_page_arena_pool = std::move(*pool);
                }
                auto uploaded = subtilis::upload_geometry(this->core_lifetime, geometry_source, geometry_flags,
                                                          subtilis::geometry_upload_mode::automatic,
                                                          this->subtilis_resident_page_budget, this->subtilis_page_arena_pool);
                if (!uploaded) {
                    return nullptr;
                }
                shared_generation = std::move(*uploaded);
            }
            if (import_lock.owns_lock()) {
                this->subtilis_upload_cache[info.subtilis_import->cache_key()] = shared_generation;
                import_lock.unlock();
            }
            if (!result->bind_subtilis_geometry(shared_generation)) {
                return nullptr;
            }
        } else {
            namespace managed = render_resource::instances;
            auto geometry = std::make_shared<pass::pass_chain>();
            auto& provider = geometry->emplace<pass::resource_storage_pass>();
            deren::utility::vessel::array<managed::request, 2> requests;
            deren::utility::vessel::array<std::span<std::byte const>, 2> const bytes{std::as_bytes(upload_info.vertex_data),
                                                                                     std::as_bytes(upload_info.index_data)};
            for (size_t i = 0; i < requests.size(); ++i) {
                if (bytes[i].empty()) {
                    return nullptr;
                }
                auto upload =
                    std::make_shared<deren::utility::vessel::vector<std::byte> const>(bytes[i].begin(), bytes[i].end());
                auto& request = requests[i];
                request.id = i == 0 ? render_resource::resource_id::scene_geometry_vertices
                                    : render_resource::resource_id::scene_geometry_indices;
                request.type = managed::kind::buffer;
                request.life = managed::lifetime::scene;
                request.buffer = {.size = bytes[i].size(),
                                  .usage = i == 0 ? rhi::buffer_usage::vertex : rhi::buffer_usage::index,
                                  .flags = geometry_flags};
                request.initial_data = std::shared_ptr<std::byte const>{upload, upload->data()};
                request.initial_data_size = bytes[i].size();
                request.initialization_key = std::make_shared<int32_t const>(0);
            }
            provider.configure(requests);
            auto const admit = [&](managed::resource_snapshot const& snapshot) {
                for (auto const& request : requests) {
                    auto generation = snapshot.find(request.id);
                    auto* buffer =
                        generation && generation->objects.size() == 1 ? generation->objects[0].buffer.get() : nullptr;
                    if (!buffer || buffer->size() < request.buffer.size) {
                        return rhi::error::unsupported;
                    }
                }
                return rhi::error::ok;
            };
            if (geometry->prepare_resources(this->core_lifetime, {}, admit) != rhi::error::ok) {
                return nullptr;
            }
            auto snapshot = geometry->resources().snapshot();
            auto vertices = snapshot.find(requests[0].id);
            auto indices = snapshot.find(requests[1].id);
            result->vertex_buffer.bind(vertices->objects[0].buffer.get(), vertices);
            result->index_buffer.bind(indices->objects[0].buffer.get(), indices);
            result->geometry_resources = geometry;
            for (auto& request : requests) {
                request.initial_data.reset();
            }
            provider.configure(requests);
        }
        result->index_type = upload_info.index_type;
        result->draw_index_count = upload_info.index_count;
        result->vertex_count = upload_info.vertex_count;
        // Kept for the acceleration-structure build, which reads the vertex buffer directly and has to
        // be told the stride the interleaved layout uses (nothing else needs it after the upload: the
        // raster pipelines take it from the vertex input state).
        result->vertex_stride = upload_info.vertex_stride;

        // ---- local-space AABB for frustum culling: the interleaved vertex layout starts every
        //      vertex with a vec3 position (see the loader's vertex struct / pbr.vert), so scan
        //      the CPU copy before it is released by the upload
        // ---- MESHLETS (docs/mesh_shaders.md step 3): the same CPU copy the AABB scan below reads, cut into runs
        //      of at most `meshlet_max_triangles` triangles with an object-space bounding sphere each - the data a
        //      task stage culls with. Built HERE because this is where the geometry bytes are still in hand and
        //      the layout (stride, index width) is known. The GPU TABLE is filled right below, so a task stage can
        //      read the same records the CPU just computed.
        if (geometry_source) {
            auto leaves = geometry_source->lod0_clusters();
            result->meshlets.assign(leaves.begin(), leaves.end());
        } else {
            result->meshlets = deren::engine::build_meshlets(deren::engine::meshlet_build_input{
                .vertex_data = upload_info.vertex_data,
                .vertex_stride = upload_info.vertex_stride,
                .vertex_count = upload_info.vertex_count,
                .index_data = upload_info.index_data,
                .index_width = upload_info.index_type == deren::promise::rhi::index_type::uint16 ? 2u : 4u,
                .first_index = 0u,
                .index_count = upload_info.index_count,
                .base_vertex = 0,
            });
        }
        // ... AND INTO THE TABLE a task stage reads, where this primitive holds a CONTIGUOUS run: it remembers the
        // run's first record (`meshlet_base`) and the geometry lanes carry it, so one draw's meshlets are one
        // window. A scene past `meshlet_capacity` keeps the geometry it uploaded and loses only the CULLING for the
        // overflow - logged once, because a budget that silently drops geometry is a hole rather than a limit.
        std::size_t const room = this->meshlet_total < deren::engine::meshlet_capacity
                                     ? static_cast<std::size_t>(deren::engine::meshlet_capacity) - this->meshlet_total
                                     : 0u;
        if (result->meshlets.size() > room) {
            this->meshlet_table_complete = false;
            if (!this->meshlet_overflow_logged) {
                this->meshlet_overflow_logged = true;
                deren::utility::log(
                    "meshlet table capacity ({}) exceeded - the extra meshlets are not culled (the geometry is unaffected)",
                    deren::engine::meshlet_capacity);
            }
            // A prefix is not a drawable substitute for the complete object.
            // Zero records makes visibility reject the frame and ordinary draws
            // preserve the complete index buffer, including the overflow geometry.
            result->meshlets.clear();
        }
        std::memcpy(static_cast<uint8_t*>(this->meshlet_mapped) + this->meshlet_total * sizeof(deren::engine::meshlet),
                    result->meshlets.data(), result->meshlets.size() * sizeof(deren::engine::meshlet));
        result->meshlet_base = static_cast<uint32_t>(this->meshlet_total);
        this->meshlet_total += result->meshlets.size();
        result->meshlet_count = static_cast<uint32_t>(result->meshlets.size());
        this->subtilis_max_run = std::max(this->subtilis_max_run, result->meshlet_count);
        if (!result->meshlets.empty()) {
            ++this->meshlet_primitives;
        }
        // ---- AND THE RECORDS ARE CHECKED AS THEY GO OUT, because everything downstream of them trusts them ----
        // A meshlet's window is what a MESH stage passes to `SetMeshOutputCounts` and to its index fetch, so a
        // record that is malformed is not a wrong picture: it is a dispatch asking for more output than the device
        // has (the hang the first consumer attempt measured) or a fetch outside the buffer. THE RULE ITSELF IS
        // `deren::engine::meshlet_record_sound` - one definition, asserted by source/tests/test_meshlet.cpp - and this is the
        // boundary where the records leave the host.
        bool records_sound = true;
        for (deren::engine::meshlet const& meshlet : result->meshlets) {
            records_sound = records_sound && deren::engine::meshlet_record_sound(meshlet, upload_info.index_count);
        }
        if (!records_sound && !this->meshlet_records_unsound_logged) {
            this->meshlet_records_unsound_logged = true;
            deren::utility::log(
                "meshlet records: a primitive with {} indices produced a meshlet outside its window or over the "
                "{} index budget - a mesh stage would ask the device for invalid output (the splitter's invariants are tested "
                "in source/tests/test_meshlet.cpp)",
                upload_info.index_count, deren::engine::meshlet_max_indices);
        }

        if (upload_info.vertex_count > 0 && upload_info.vertex_stride >= sizeof(glm::vec3) &&
            !upload_info.vertex_data.empty()) {
            glm::vec3 aabb_min = glm::vec3(std::numeric_limits<float>::infinity());
            glm::vec3 aabb_max = glm::vec3(-std::numeric_limits<float>::infinity());
            auto const* cursor = upload_info.vertex_data.data();
            for (uint32_t v = 0; v < upload_info.vertex_count; ++v) {
                glm::vec3 position;
                std::memcpy(&position, cursor, sizeof(position));
                aabb_min = glm::min(aabb_min, position);
                aabb_max = glm::max(aabb_max, position);
                cursor += upload_info.vertex_stride;
            }
            result->local_aabb_min = aabb_min;
            result->local_aabb_max = aabb_max;
            result->has_bounds = true;
        }

        // ---- material: register textures + append a material record; the primitive only carries
        //         the material index (texture indices / factors / flags live in the GPU table) ----
        result->push.material_index = this->register_material(info);
        result->push.model = info.model_matrix;
        // WHICH GAME-TOON CHARACTER THIS LEAF BELONGS TO: carried in the high bits of the flag word because the
        // 96-byte push block has no spare member (see `character_index`), and bit 0 stays the instancing flag the
        // draw paths already read. Zero leaves the flag word exactly as it was.
        result->push.flags = (info.character_index & 0xffu) << 8u;
        // its motion slot, where advance_motion_transforms() will keep the world matrix this
        // leaf had one frame ago - and which pbr.vert reads to build the object half of TAA's motion
        // vector. Allocated here rather than per draw because the shader needs a STABLE index.
        result->motion_slot_index = this->motion_cursor++;
        result->push.motion_base = result->motion_slot_index;
        result->double_sided = info.double_sided;
        result->transparent = info.factors.alpha_blend;
        // ... AND WHICH OVERLAY CHANNEL THE LEAF BELONGS TO (0 == none). Carried onto the primitive because the
        // LEAF LISTS are built from it every frame (see `frame_overlay`): an overlay surface is drawn by the
        // overlay pass and by nothing else, so this has to be known while the lists are being split rather than
        // when a draw is recorded.
        result->overlay_kind = info.overlay_kind;
        result->toon_family = info.toon_family;
        // ... AND THIS LEAF'S OUTLINE WIDTH, for the same list-building reason: the frame has to know which
        // leaves the ① outline group draws BEFORE any draw is recorded, and the material's `_OutlineWidth` is
        // otherwise only in the GPU colour-lane table (`deren::engine::render_layout::heap_slots::toon_colours`) where the
        // frame cannot read it. Read out of the SAME `toon_inputs` the shader's lane is built from, so the gate the frame
        // applies and the gate the outline mesh stage applies (`w > 0`) cannot disagree.
        result->outline_width = info.toon.colours[static_cast<std::size_t>(toon_colour_lane::outline_edge)].w;
        // ... AND WHETHER THIS LEAF IS THE FRAME'S STATIC SURROUND (`[render] background_glb`), which is the
        // third list-building fact carried onto the primitive and the only one that is not derived from the
        // material at all: it comes from WHICH IMPORT created the leaf (see `runtime::import_scene`'s
        // `environment` argument). Two lists read it - the toon character stage and the shadow casters -
        // and both are built here, in the host, every frame.
        result->environment = info.environment;
        result->character_index = info.character_index;
        return result;
    }

    primitive* runtime::make_primitive(std::string_view const pipeline_name, primitive_create_info const& info) {
        std::unique_ptr<primitive> created = this->create_primitive(pipeline_name, info);
        if (created == nullptr) {
            return nullptr;
        }
        primitive* const result = created.get();

        // attach the primitive as a new root leaf of the scene tree; the node's name records the
        // pipeline it draws with (the record path groups leaves by node name / pipeline)
        scene_tree::scene_node& leaf = this->get_scene().add_root();
        leaf.node_name = deren::utility::vessel::string(pipeline_name);
        (void)leaf.set_local_matrix(info.model_matrix); // world = identity * local (root)
        leaf.attach(std::move(created));                // a deren::engine::primitive is a scene_tree::primitive
        this->bvh_dirty = true;                         // new leaf -> culling BVH must be rebuilt
        return result;
    }

    primitive* runtime::make_instanced_primitive(primitive const& source, std::span<glm::mat4 const> const transforms) {
        uint32_t const count = std::min<uint32_t>(static_cast<uint32_t>(transforms.size()),
                                                  deren::engine::instance_capacity - this->instance_cursor);
        if (count == 0 || this->instance_mapped == nullptr || !source.is_valid()) {
            return nullptr;
        }

        // The instance buffer is one shared region; THIS primitive gets the slice starting at
        // instance_cursor (mat4 units). Writing only its slice keeps several instanced
        // primitives from overwriting each other - each one addresses its transforms through
        // push.instance_base in the vertex shaders.
        uint32_t const base = this->instance_cursor;
        this->instance_cursor += count;
        std::memcpy(static_cast<uint8_t*>(this->instance_mapped) + static_cast<size_t>(base) * sizeof(glm::mat4),
                    transforms.data(), static_cast<size_t>(count) * sizeof(glm::mat4));

        // The instanced draw holds `count` motion slots, and gets them filled with the SAME matrices
        // right away: an instance's previous transform is its current one, so its object motion reads
        // as zero. That is correct for a static grid, and it is where a moving instanced draw would
        // have to be handled (advance_motion_transforms skips instanced leaves on purpose: their
        // per-instance matrices are a setup-time quantity, not a per-frame one).
        uint32_t const motion_base = this->motion_cursor;
        uint32_t const motion_count = std::min<uint32_t>(count, deren::engine::scene_motion_capacity - this->motion_cursor);
        this->motion_cursor += motion_count;
        for (int32_t slot = 0; slot < static_cast<int32_t>(this->frame_ring().slot_count()); ++slot) {
            auto* const published = static_cast<glm::mat4*>(this->motion_mapped[static_cast<std::size_t>(slot)]);
            if (published != nullptr && motion_count > 0) {
                std::memcpy(published + motion_base, transforms.data(),
                            static_cast<std::size_t>(motion_count) * sizeof(glm::mat4));
            }
        }
        std::copy_n(transforms.data(), motion_count, this->motion_previous.begin() + static_cast<std::ptrdiff_t>(motion_base));

        auto result = std::make_unique<instanced_draw_primitive>();
        // same pipeline semantics as the source geometry it draws (empty = default semantics)
        result->pipeline_name = source.pipeline_name;
        result->source = &source; // geometry parent; must stay in this runtime's scene tree
        result->instance_count = count;
        result->push.material_index = source.push.material_index;
        result->push.flags = 1u; // bit0: pbr.vert picks instances[instance_base + gl_InstanceIndex]
        result->push.instance_base = base;
        result->push.motion_base = motion_base; // slots run parallel to the instance block
        result->push.model = glm::mat4(1.0f);
        result->double_sided = source.double_sided;
        result->transparent = source.transparent; // same material semantics as the source geometry
        // ... and the same material's outline width, so a hull of an instanced draw is gated by the material the
        // instances share rather than by the default (see `primitive::outline_width`).
        result->outline_width = source.outline_width;

        scene_tree::scene_node& leaf = this->get_scene().add_root();
        leaf.node_name = "pbr";
        primitive* const created = static_cast<primitive*>(leaf.attach(std::move(result)));
        this->bvh_dirty = true; // new leaf -> culling BVH must be rebuilt
        return created;
    }

    deren::utility::vessel::vector<primitive const*>
    runtime::get_primitives(std::string_view const pipeline_name) const noexcept {
        // match by the pipeline a leaf effectively draws with: an explicit pipeline_name, or the
        // runtime default for default-semantics leaves (empty pipeline_name). Snapshot the
        // default under a shared lock (it can change via set_default_pipeline on another thread).
        std::string_view default_name;
        {
            std::shared_lock const lock(this->access_mutex);
            default_name = this->default_pipeline_name;
        }
        auto const effective = [default_name](primitive const& m) -> std::string_view {
            return m.pipeline_name.empty() ? default_name : m.pipeline_name;
        };
        deren::utility::vessel::vector<primitive const*> result;
        for (scene_tree::scene_node const& root : this->get_scene().roots) {
            // collect every leaf whose primitive draws with the requested pipeline (leaves name
            // their pipeline, or fall back to the runtime default; the tree just organizes them)
            scene_tree::visit_primitives(root, glm::mat4(1.0f), [&](scene_tree::scene_node const& n, glm::mat4 const&) {
                auto const* m = static_cast<primitive const*>(n.primitive_leaf.get());
                if (effective(*m) == pipeline_name) {
                    result.push_back(m);
                }
            });
        }
        return result;
    }

    void runtime::collect_leaf_primitives(scene_tree::scene_node const& node,
                                          deren::utility::vessel::vector<primitive const*>& out) {
        scene_tree::visit_primitives(node, glm::mat4(1.0f), [&out](scene_tree::scene_node const& n, glm::mat4 const&) {
            out.push_back(static_cast<primitive const*>(n.primitive_leaf.get()));
        });
    }

    void runtime::set_skin_matrices(std::span<glm::mat4 const> const matrices) {
        this->set_skin_matrices(matrices, this->active_slot, 0);
    }

    void runtime::set_skin_matrices_at(std::span<glm::mat4 const> const matrices, uint32_t const base) {
        this->set_skin_matrices(matrices, this->active_slot, base);
    }

    void runtime::set_skin_matrices(std::span<glm::mat4 const> const matrices, uint32_t const slot, uint32_t const base) {
        if (slot >= this->skin_mapped.size() || slot >= this->skin_current.size() || this->skin_mapped[slot] == nullptr) {
            return;
        }
        std::size_t constexpr capacity = static_cast<std::size_t>(deren::engine::scene_skin_capacity);
        if (base >= capacity) {
            return;
        }
        std::size_t const bytes = std::min(matrices.size_bytes(), (capacity - base) * sizeof(glm::mat4));
        auto& current = this->skin_current[slot];
        std::size_t const count = bytes / sizeof(glm::mat4);
        std::size_t const end = static_cast<std::size_t>(base) + count;
        if (current.size() < end) {
            current.resize(end, glm::mat4(0.0f));
        }
        if (bytes != 0) {
            std::memcpy(current.data() + base, matrices.data(), bytes);
            std::memcpy(static_cast<glm::mat4*>(this->skin_mapped[slot]) + base, matrices.data(), bytes);
        }
        // Content fingerprint of the WHOLE slot buffer: several controllers may write disjoint
        // regions, so hashing only this upload would miss another controller's movement.
        this->skin_matrix_hash =
            deren::utility::xxh3_64bits({reinterpret_cast<uint8_t const*>(current.data()), current.size() * sizeof(glm::mat4)});
    }

    void runtime::seed_identity_skin_palette() {
        // Every entry the vertex path can address, not just the four-entry identity block at 0: a skinned
        // asset whose skin_base nobody assigned still indexes its own joints from base 0 (see the
        // declaration's note - laevatain reaches joint 117), so the rest of the palette must read as a
        // no-op too. Deliberately the current buffer only - the previous one is history, and history stays
        // untouched until a scene uploads a pose (that invariant keeps motion vectors honest and is what
        // the runtime-injection skin-history probe asserts).
        std::size_t const slots = std::min(this->skin_buffers.size(), this->skin_mapped.size());
        for (std::size_t slot = 0; slot < slots; ++slot) {
            auto* const mapped = static_cast<glm::mat4*>(this->skin_mapped[slot]);
            if (mapped == nullptr) {
                continue;
            }
            std::size_t const entries = this->skin_buffers[slot].get()->mapped().size() / sizeof(glm::mat4);
            std::fill_n(mapped, entries, glm::mat4(1.0f));
        }
    }

    void* runtime::morph_scratch() noexcept {
        return this->morph_scratch(this->active_slot);
    }

    void* runtime::morph_scratch(uint32_t const slot) noexcept {
        if (slot >= this->morph_mapped.size()) {
            return nullptr;
        }
        // relaxed: the fetch_add is only there to make concurrent bumps from the animation
        // controller's worker threads well defined and non-lossy (see the member docs) - the value
        // is read back through a plain load in shadow_geometry_signature(), on the frame thread.
        this->morph_revision.fetch_add(
            1, std::memory_order_relaxed); // no upload hook: assume the caller is about to deform the mesh
        return this->morph_mapped[slot];
    }
} // namespace deren::engine
