// module version: 1.0.1  (independent of the app version in CMakeLists project(VERSION))

/**
 * @file source/engine/pass/taa.cppm
 * @brief The SECOND real pass, and the first GRAPHICS one: the temporal anti-aliasing resolve.
 * @defgroup engine_pass_taa Temporal Anti-Aliasing Pass
 *
 * WHY THIS PASS IS THE INTERESTING ONE: a compute pass proved the shape first, and this one
 * proves it for the other half of the frame. A fullscreen pass declares a render TARGET (an attachment is not a
 * descriptor: it is declared as a `render_target` and bound by a rendering instance), it opens that instance
 * itself (the load op is its knowledge, not the record step's), and the two things it must not be able to forget -
 * the pipeline being bound and the viewport being set - are done FOR it by the record step before `record`.
 *
 * WHAT IT BUILDS: its pipeline, its push block's SHAPE, and the two pieces of state that say which
 * image has a history: whether each image has one, and whether the last resolve wrote it.
 *
 * WHAT IT DELIBERATELY DOES NOT record, and this is the second discovery this extraction produced: TWO LINES OF
 * its SEQUENCE BELONG TO OTHER PASSES. The resolve transitions the G-buffer depth (a transition the
 * G-buffer pass's per-image flag decides) and clears the flag that says the motion vectors have been handed
 * to a fragment sampler (which stops a later pass from transitioning them again). Both are shared per-image
 * bookkeeping, both are the barrier/order stage's job in the long run, and neither is expressible here while a
 * pass can only declare its bindings - so they stay with the host, which is the one that knows the flags.
 * The order the host has to preserve is recorded at the call site.
 *
 * THE GENERATION RESET is the one piece of this pass that is not a straight move, and it is small now: the
 * record step calls `on_swapchain_recreated` for every pass in a stage, and what this pass has to forget is which
 * images have a history - the images of the old generation are gone.
 */

module;

export module deren.engine.pass.taa;
export import deren.utility.shared;
export import deren.vstd;
import deren.promise.rhi;

import deren.engine.pass;
import deren.engine.render_resource;
import deren.engine.pipelines; // vk_pipeline: the RAII parent of the pipeline this pass builds

export namespace deren::engine::pass {

    /**
     * @brief the temporal resolve: blend this frame's colour with the reprojected history, then copy the
     *        result into the history image the next frame for this swapchain image will read
     *
     * A fullscreen triangle writing the frame's HDR target. The blend weights come from the renderer (they are
     * a config knob), the reprojection comes from the motion vectors the G-buffer pass wrote, and the history
     * is the image this same pass filled on an earlier frame for the SAME swapchain image - remembered per
     * image on purpose, because with several images in rotation "the previous frame's camera" is not what that
     * image's history was rendered with.
     */
    class taa_pass final : public frame_pass {
    public:
        /**
         * @brief the pass's push block, which is also the fragment shader's
         *
         * Eight floats in the order taa.frag declares them. EVERY value in it is now the pass's: the blend
         * weights are its parameters (see set_blend), the texel size comes from the extent it was resolved at,
         * the two depth terms come from the frame's constants, and `history_valid` is the state it maintains per
         * image. It used to be composed by the renderer and handed over as raw bytes; the block's shape is still
         * the pass's, `static_assert`ed against the declaration's size.
         */
        struct push_constants {
            float history_valid = 0.0f; // 1 = trust the history, 0 = first frame for this image
            float blend_static = 0.9f;  // history weight for a static pixel
            float blend_min = 0.5f;     // history weight floor under motion
            float texel_size_x = 0.0f;  // 1 / target width
            float texel_size_y = 0.0f;  // 1 / target height
            float depth_scale = 0.0f;   // projection[2][2]: the depth-linearization term
            float depth_offset = 0.0f;  // projection[3][2]
            float unused = 0.0f;
        };

        taa_pass() = default;
        ~taa_pass() override;

        [[nodiscard]] render_resource::pass_io const& io() const noexcept override;
        [[nodiscard]] deren::engine::pass::behaviour const& behaviour() const noexcept override;
        [[nodiscard]] std::string_view feature() const noexcept override;
        void create(pass_context const& context) override;
        void describe_resources(render_resource::instances::resource_context const&,
                                deren::utility::vessel::vector<render_resource::instances::request>&) const override;
        void bind_resources(render_resource::instances::resource_snapshot const&) override;
        void on_swapchain_recreated(pass_host const& host) override;

        /// @brief the resolve alone, with none of this pass's ordering (see taa.cpp's two entry notes)
        ///
        /// A graph-recorded frame cannot declare this pass as one graph pass: the resolve WRITES the HDR target
        /// as an attachment and the history copy READS it as a transfer source, and the render graph's model
        /// allows one access per resource per pass. The migration therefore records two graph passes from this
        /// one pass object - the resolve through THIS entry and the history copy through `record_copy` - and the
        /// graph emits both the attachment transitions and the transfer round trip the removed legacy path recorded here.
        deren::promise::rhi::error record_content(resolved_io const& io) noexcept override; // NOLINT
        /// @brief the history copy alone, with none of this pass's ordering
        void record(resolved_io const& io);
        deren::promise::rhi::error record_copy(resolved_io const& io) noexcept;

        /// @brief whether the pass built everything it records with (the renderer gates the feature on this)
        [[nodiscard]] bool pipeline_ready() const noexcept;
        /// @brief the framework's generic form of the same question, so a caller that has only a chain can ask it
        ///        (a pass with nothing separate to build keeps the interface's `true`; see `frame_pass::ready`)
        [[nodiscard]] bool ready() const noexcept override {
            return this->pipeline_ready();
        }
        [[nodiscard]] deren::promise::rhi::pipeline* pipeline_handle() const noexcept override;
        /**
         * @brief whether the last record actually resolved and wrote a new history
         *
         * The renderer's `image_view_proj` bookkeeping - the matrix the NEXT frame's motion vectors are
         * computed against - keys on this rather than on "the stage ran": a resolve that bailed out must not
         * claim a history it did not write.
         */
        [[nodiscard]] bool wrote_history() const noexcept;
        /**
         * @brief the two blend weights, which are THIS PASS's parameters - and their clamps, which are its too
         *
         * They used to live in the renderer as two members its `set_taa` cached and its resolver copied into the
         * push block. Now the renderer's public setter forwards them here, the pass clamps them once (static into
         * [0, 0.99]; the floor into [0, static]), and the values exist in exactly one place - the same rule the
         * block's other lanes already followed.
         * @param static_weight the history weight for a pixel that did not move
         * @param min_weight the history weight floor under motion (lower = less ghosting)
         */
        void set_blend(float static_weight, float min_weight) noexcept;
        /// @brief forget every image's history: the off -> on edge, when blending would resume against
        ///        frames that were never resolved
        void reset_history() noexcept;

    private:
        /// @brief the resolve's drawing half
        /// @param io
        /// @param history_valid
        /// @param local_transitions true for the removed legacy record (this pass's attachment/input barriers), false for
        ///        a graph-recorded frame (the graph declares them)
        bool record_resolve(resolved_io const& io, bool history_valid, bool local_transitions);
        /// @brief the HDR -> history copy's half
        /// @param io
        /// @param local_transitions true for the removed legacy record (the transfer round trip), false for the graph
        static bool record_copy(resolved_io const& io, bool local_transitions);
        render_resource::instances::resource_snapshot resource_view;
        /// the four inputs the resolve reads, which the declaration numbers contiguously from zero
        static constexpr std::uint32_t local_binding_count = 4;
        static constexpr std::string_view vertex_shader_name = "post.vert.spv"; // the synthetic fullscreen triangle
        static constexpr std::string_view fragment_shader_name = "taa.frag.spv";

        static constexpr deren::utility::vessel::array<std::string_view, 1> pipeline_names = {"taa"};
        // called pass_behaviour, not behaviour: the class declares behaviour() and a member of that name
        // would duplicate it and hide the override.
        static constexpr deren::engine::pass::behaviour pass_behaviour = {
            .kind = behaviour_kind::fullscreen,
            .extent = extent_rule::full, // the resolve runs at the frame's resolution
            .extent_of = resource_id::none,
            .pipelines = pipeline_names,
            .resync_viewport = true, // the record step sets the viewport and scissor: the hazard this field exists for
        };
        void release_contract() noexcept;
        deren::promise::rhi::api_core* built_against = nullptr;
        // called pass_pipeline, not pipeline: the class declares pipeline_handle() and a member of that name
        // would duplicate it and hide the override.
        std::optional<pipelines::pipeline_handle> pass_pipeline = std::nullopt;
        // called valid_history, not history_valid: the local named history_valid in taa.cpp would hide a member of that name
        // and MSVC /W4 reports C4458 (an error under /WX).
        /// one flag per swapchain image: whether that image's history has a resolved frame
        deren::utility::vessel::vector<bool> valid_history = {};
        // called history_written, not wrote_history: the class declares wrote_history() and a member of
        // that name would duplicate it and hide the override.
        /// whether the last record wrote the history (see wrote_history)
        bool history_written = false;
        /// the two blend weights: this pass's parameters (see set_blend), defaulted to the renderer's
        /// historical defaults so a session that never calls `set_taa` resolves exactly as it did before
        float blend_static = 0.9f;
        float blend_min = 0.5f;
    }; // namespace deren::engine::pass

    /// THE DECLARATION'S NUMBER AND THE PASS'S STRUCT CANNOT DRIFT: the declared push block is what the
    /// pipeline layout's range is built from and what the host composes into.
    static_assert(sizeof(taa_pass::push_constants) == render_resource::taa_io.push->size,
                  "the TAA resolve's declared push block must be the size of the struct the pass pushes");

} // namespace deren::engine::pass
