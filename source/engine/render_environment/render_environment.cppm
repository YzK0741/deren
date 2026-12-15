module;

export module deren.engine.render_environment;

export import deren.vstd;
import deren.promise.rhi;

/**
 * @defgroup engine_render_environment Render Environment
 * @ingroup runtime
 * @brief per-recording-session render state: the session's command buffer, which pipeline is
 * bound and how to bind others.
 *
 * One instance exists per parallel recording worker (each parallel recording worker builds its, per
 * frame), so the command buffer and the "currently bound pipeline" state are always
 * thread-local - workers never share them. The environment carries the session's command
 * buffer, its default pipeline and the injected binder, and lets a primitive's draw() bind the
 * pipeline it wants through that callback; the real vkCmdBindPipeline lives in the callback
 * (supplied by the runtime, which captures its pipeline cache). The environment itself creates and destroys no
 * Vulkan objects - only the handle typedefs it needs to forward them.
 *
 * Bindings are deduplicated: bind_default() / bind_pipeline() no-op when the requested
 * pipeline is already the bound one, so consecutive draws sharing a pipeline do not re-bind
 * (the same saving the old per-pipeline grouping gave, now per session and per draw).
 */
namespace deren::engine {
    /**
     * @ingroup engine_render_environment
     * @brief per-recording-session render state handed to primitive::draw().
     *
     * Members are set by the recording site (the runtime) before the session's leaves draw:
     * - command_buffer: the buffer being recorded into (each session carries its own, so draw()
     *   needs no separate command-buffer parameter)
     * - default_name: this pass's default pipeline ("pbr" for the main pass, the shadow
     *   pipeline for the shadow pass) - the fallback a default-semantics primitive wants
     * - bind: injected binding action; takes the pipeline name and records the real
     *   vkCmdBindPipeline (+ any per-bind dynamic state) on this session's command buffer
     * - push_source / push_block: how a draw sends its push block, which travels as DATA
     *   through vkCmdPushDataEXT because no heap-native pipeline has a layout
     * - bound: the pipeline name currently bound in this session (empty = nothing bound yet)
     * - two_sided: force two-sided rasterization on this session (the shadow pass; see below)
     *
     * A "default-semantics" primitive (normal / instanced / static draw) does:
     * @code
     * if (!env.in_default_pipeline()) { env.bind_default(); }
     * // ... bind geometry, push its block via env.push_block, draw on env.command_buffer ...
     * @endcode
     * A custom primitive stores its pipeline name and does:
     * @code
     * env.bind_pipeline(this->pipeline_name);
     * @endcode
     */
    /**
     * @brief WHERE A SESSION RECORDS: an ordinary command buffer or a mergeable batch segment.
     *
     * The engine's multithreaded passes record into `mergeable_command_buffer` segments (their batches are
     * merged into the frame's primary with `command_buffer::execute(span)`), while the single-threaded passes
     * still record straight into a `command_buffer`. The typed variants preserve their lifetime and submission
     * permissions; get() exposes their common recording interface without branching at each verb.
     */
    export struct recording_target {
        deren::promise::rhi::shared_object<deren::promise::rhi::command_buffer> command = {};
        deren::promise::rhi::mergeable_command_buffer_ref mergeable = {};
        /// A view that does NOT keep the buffer valid, for the frame's buffer (created by the core) or one
        /// supplied by the caller: the target records through it without extending any lifetime. Null means
        /// the view was not supplied.
        deren::promise::rhi::command_recorder* view = nullptr;

        recording_target() noexcept = default;
        recording_target(deren::promise::rhi::shared_object<deren::promise::rhi::command_buffer> value) noexcept
            : command(std::move(value)) {
        }
        recording_target(deren::promise::rhi::mergeable_command_buffer_ref value) noexcept
            : mergeable(std::move(value)) {
        }
        recording_target(deren::promise::rhi::mergeable_command_buffer& value) noexcept
            : view(static_cast<deren::promise::rhi::command_recorder*>(&value)) {
        }
        recording_target(deren::promise::rhi::command_buffer& value) noexcept
            : view(&value) {
        }
        recording_target(deren::promise::rhi::command_buffer* value) noexcept
            : view(value) {
        }

        [[nodiscard]] explicit operator bool() const noexcept {
            return this->view != nullptr || this->command != nullptr || this->mergeable != nullptr;
        }

        [[nodiscard]] deren::promise::rhi::command_recorder* get() const noexcept {
            if (this->view != nullptr) {
                return this->view;
            }
            return command != nullptr ? static_cast<deren::promise::rhi::command_recorder*>(command.get()) : mergeable.get();
        }
        [[nodiscard]] deren::promise::rhi::error bind_pipeline(deren::promise::rhi::pipeline const& pipeline) const noexcept {
            return get()->bind_pipeline(pipeline);
        }
        void set_viewport(deren::promise::rhi::viewport const& viewport) const noexcept {
            get()->set_viewport(viewport);
        }
        void set_scissor(deren::promise::rhi::rect const& scissor) const noexcept {
            get()->set_scissor(scissor);
        }
        void set_depth_write(bool enabled) const noexcept {
            get()->set_depth_write(enabled);
        }
        void set_depth_bias(float constant_factor, float slope_factor, float clamp) const noexcept {
            get()->set_depth_bias(constant_factor, slope_factor, clamp);
        }
        void set_cull_mode(deren::promise::rhi::cull_mode mode) const noexcept {
            get()->set_cull_mode(mode);
        }
        void draw_mesh_tasks(std::uint32_t x, std::uint32_t y, std::uint32_t z) const noexcept {
            get()->draw_mesh_tasks(x, y, z);
        }
        [[nodiscard]] deren::promise::rhi::error draw_mesh_tasks_indirect(deren::promise::rhi::buffer const& arguments,
                                                                          std::uint64_t offset, std::uint32_t count,
                                                                          std::uint32_t stride) const noexcept {
            return get()->draw_mesh_tasks_indirect(arguments, offset, count, stride);
        }
    };

    export struct render_environment {
        /**
         * THE SESSION'S RECORDING TARGET (abi 21). `deren::promise::rhi::shared_object<deren::promise::rhi::command_buffer>` -
         * the same handle `resolved_io::cmd` carries, or the secondary supplied by the caller that the pass is
         * recording into. `bind`, `set_depth_write_fn` and `set_cull_mode_fn` take it by value, so a session
         * that was handed a secondary references that secondary for exactly as long as it can record into it;
         * a primitive that needs the raw handle derives it through the runtime's escape (the runtime's
         * `push_block` / `push_at` / `draw_mesh_tasks*` endpoints do that themselves, which is why a leaf never
         * spells a `VkCommandBuffer`).
         */
        recording_target target = {};       // session's recording target (command buffer or batch segment)
        std::string_view default_name = {}; // this pass's default
        std::function<void(recording_target const&, std::string_view)> bind = {};   // injected binder
        std::function<void(recording_target const&, bool)> set_depth_write_fn = {}; // injected depth-write setter
        /**
         * HOW A DRAW SENDS ITS PUSH BLOCK, now that no pipeline has a layout (see
         * `pass::resolved_io::push_endpoint`, which is the same pair for a pass).
         *
         * `vkCmdPushConstants` needs a layout to push to, and every heap-native pipeline is created with
         * `layout = VK_NULL_HANDLE`, so a stage block travels as DATA through `vkCmdPushDataEXT` instead - read
         * by the shader exactly as it always read push constants. A primitive's draw() has no access to the
         * heap, and this session object is what it does have, so the runtime supplies these two recording endpoints. The
         * endpoint appends the heap's two indices (frame slot, swapchain image) to the block.
         *
         * NOT a `std::function`: this is copied into every worker's session every frame, and a raw pointer plus a
         * function pointer is what a per-draw call can afford.
         *
         * IT TAKES THE CONTRACT'S `command_buffer&`, not a native handle (abi 21): the session's target is a
         * contract buffer now (see `command_buffer` above), and the endpoint that implements this - the runtime's
         * `push_stage_block` - derives the raw handle it needs through the escape itself. A native parameter here
         * would put that conversion in `primitive.cpp`, which is exactly where the contract does not belong.
         */
        void* push_source = nullptr;
        bool (*push_block)(void* parent, recording_target const& target, std::span<std::byte const> bytes,
                           std::uint32_t extra_lane) = nullptr;
        /**
         * THE ONE LANE A PASS MAY ADD TO ITS PUSH BLOCK (see `surface.slang`'s `PushConstants::spare_lane`).
         *
         * The toon character stage uses it for the traced-reflection strength, encoded as 0..255. It is a
         * session field rather than a per-draw one because the value is per pass, and the default 0 keeps every
         * other pass's block exactly as it was.
         */
        std::uint32_t extra_push_lane = 0;
        /**
         * MESH RECORDING, in the three pieces a draw without an input assembler needs (docs/mesh_shaders.md
         * step 1). A mesh pipeline replaces the vertex stage AND the input assembler, so `vkCmdDrawIndexed`
         * - which names a vertex binding, an index buffer and a first index - has no mesh equivalent: the
         * dispatch is `vkCmdDrawMeshTasksEXT(groupCountX, groupCountY, groupCountZ)` and the geometry has to
         * reach the shader as DATA instead.
         *
         * These are set only on a session whose pass draws with a mesh pipeline (`mesh_stage`), and every one
         * of them is a raw pointer/function-pointer pair for the same reason `push_block` is: this struct is
         * copied into every worker's session every frame, once per draw.
         *
         * - `buffer_address`: the device address of a bound buffer. The primitive knows WHICH buffer and the
         *   runtime knows the device, and `vkGetBufferDeviceAddress` is the latter's to call.
         * - `push_at`: a push at a raw block offset, for the geometry lanes that sit past the block
         *   `push_block` sends (which appends the heap indices at its end and cannot place them). It takes
         *   the contract's `command_buffer&` for the same reason `push_block` does.
         * - `draw_mesh_tasks`: the dispatch itself. The entry point is not exported by the loader's import
         *   library (`vkCmdDrawMeshTasksEXT` is an extension command), so the runtime resolves it once and
         *   answers null when the device has none - which is the answer "draw nothing" rather than a crash. It
         *   takes the contract's `command_buffer&` too: the resolved entry point's argument is the runtime's
         *   to convert.
         */
        bool mesh_stage = false;
        /**
         * WHETHER THIS SESSION DRAWS MESHLETS (docs/mesh_shaders.md step 3): its leaves are dispatched ONE WORKGROUP
         * PER MESHLET, and the geometry lanes carry the primitive's meshlet run (`meshlet_base` as the lane's first
         * index, `meshlet_count` as its count) instead of the draw's index window - which is what the meshlet entry
         * reads: its record out of the table, and the buffers' addresses out of the lanes.
         */
        bool meshlets = false;
        /**
         * WHETHER THIS SESSION'S MESHLET RUNS ARE CULLED BY THE HOST BEFORE THE DISPATCH (docs/mesh_shaders.md step 3,
         * the culling's cheapest stage). A meshlet that the frustum rejects still costs a workgroup launch today,
         * because the entry point is what discovers it; with this on, the recording path tests each of the
         * primitive's meshlets against the camera, writes the survivors into this frame's culled table and asks the
         * dispatch for exactly that many workgroups - so a culled meshlet costs nothing at all.
         *
         * THE HOST IS THE CHEAP STAGE HERE, not a fallback for one: it already has the primitive's meshlets, the
         * draw's model matrix and the camera (the same three things the stage reads), so the test costs no new pass,
         * no command buffer, no ordering rule and no draw list. It is FALSE for the shadow pass on purpose - that
         * pass's frustum is per cascade, and it dispatches its casters per cascade.
         */
        bool meshlet_culled = false;
        /// the camera's `proj * view` as 16 floats, column-major, for the host-side cull; null means the session
        /// cannot cull and falls back to dispatching the whole run, which is always correct
        bool (*meshlet_view_proj)(void* parent, float* out16) = nullptr;
        /// write this frame's compacted run of a primitive's meshlets: @p records are the survivors, @p base is where
        /// the run starts in the table (the primitive's `meshlet_base`), and they go into the frame's lane of the
        /// culled table. Answers false when the run does not fit, which the caller answers by not culling.
        bool (*meshlet_culled_write)(void* parent, std::uint32_t base, std::span<std::byte const> records) = nullptr;
        /**
         * WHERE THIS SESSION'S STAGE BLOCK STARTS RECEIVING THE GEOMETRY LANES, in bytes - i.e. the end of the last
         * member the block's earlier pushes covered (see deren::engine::primitive's `mesh_geometry_push_offset_*` and
         * `mesh_geometry_lanes_offset`). It is per SESSION rather than a constant because the two blocks in this
         * renderer end differently: the scene's after its heap index lanes (108), the shadow pass's after its
         * cascade lane (112). The lanes themselves are read by the shader at `mesh_geometry_lanes_offset`, which is
         * 112 in both blocks.
         *
         * EVERY draw of a session that sets this pushes its lanes, including the sessions whose pipeline is a
         * VERTEX one: one shader file is one block for every entry, so the vertex entries declare the lanes too and
         * a descriptor-heap pipeline requires every declared byte to be written before the draw. Zero means "this
         * session's stages declare no lanes" (a fullscreen pass's block, a compute push).
         */
        std::uint32_t mesh_geometry_push_offset = 0;
        /// The device address of a contract buffer, asked for by the runtime, which is the side that has the
        /// escape and the `device_address` ability.
        ///
        /// IT TAKES A CONTRACT BUFFER, NOT A `VkBuffer`, AND THAT IS A DELIBERATE NARROWING: the
        /// primitive's buffers are contract handles now (the migration for which this hook was
        /// rewritten), and a hook that demanded a raw handle would have forced every primitive to keep
        /// one - i.e. to keep reaching into the backend for exactly the thing the migration removes. The
        /// `parent` void* is the runtime's state, and the address comes back through
        /// `device_address::buffer_address()` on that side (no native buffer handle is involved).
        std::uintptr_t (*buffer_address)(void* parent, deren::promise::rhi::buffer const& buffer) = nullptr;
        bool (*push_at)(void* parent, recording_target const& target, std::uint32_t offset,
                        std::span<std::byte const> bytes) = nullptr;
        bool (*draw_mesh_tasks)(void* parent, recording_target const& target, std::uint32_t groups_x, std::uint32_t groups_y,
                                std::uint32_t groups_z) = nullptr;
        /**
         * THE SAME DISPATCH, WITH ITS COUNTS IN A BUFFER (docs/mesh_shaders.md step 3, second mechanism). `slot` is
         * the primitive's command record - its `meshlet_base` - so a COMPUTE culling pass can rewrite that
         * record with the counts culling left and the dispatch picks them up with no host change at all. Set beside
         * `draw_mesh_tasks` wherever a mesh session is built; null means the device has no indirect entry point, and
         * the dispatch then goes through the direct call (which the runtime logs once rather than hiding).
         */
        bool (*draw_mesh_tasks_indirect)(void* parent, recording_target const& target, std::uint32_t slot,
                                         std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) = nullptr;
        std::string_view bound = {}; // currently bound name
        // injected cull-mode setter (core dynamic state since Vulkan 1.3, so one pipeline serves
        // single- and double-sided materials)
        std::function<void(recording_target const&, deren::promise::rhi::cull_mode)> set_cull_mode_fn = {};
        // Session-wide two-sided rasterization. The SHADOW pass sets it, and it is not a nicety: a
        // caster must never be dropped for facing it away from the light. A single-sided wall plane
        // whose only face points into the room (Sponza is full of them) is back-facing as seen from
        // the sun, so a back-face-culled depth pass simply does not record it - and since the camera
        // inside the room sees that same wall's front face, the wall looks perfectly solid while the
        // sunlight pours straight through it. Front-face culling fails on exactly the same geometry,
        // so the depth pass draws both sides (the depth test still keeps the nearest surface).
        bool two_sided = false;
        deren::promise::rhi::cull_mode cull_mode_recorded = deren::promise::rhi::cull_mode::back;
        bool cull_mode_known = false;
        // depth-write state actually recorded so far. Starts "unknown" (nothing recorded yet):
        // the first set_depth_write() must ALWAYS emit vkCmdSetDepthWriteEnable even when the
        // requested state matches the pipeline default - a dynamic state that is never set is
        // invalid (VUID). known == true once any set has been recorded.
        bool depth_write_recorded = true;
        bool depth_write_known = false;
        /**
         * WHETHER THE SESSION, RATHER THAN THE LEAF, CONTROLS THE DEPTH-WRITE STATE.
         *
         * Every primitive's draw() sets its depth write (`set_depth_write(!this->transparent)`), which is
         * right for the scene, shadow and transparent passes - an opaque surface writes depth and a blended
         * one does not, and that is the material's business. It is WRONG for a pass that must draw the same
         * leaves with the write held off: the leaf would turn it back on a few instructions after the pass
         * turned it off, and the pass's state would be a statement of intent rather than a fact. That is
         * exactly what the outline pass's `ZWrite Off` amounted to before this flag existed.
         *
         * The character-forward pass is the case that needs it (it re-shades the surface the G-buffer pass
         * already recorded, at depth-EQUAL, and must not touch the depth buffer at all). Default false, so
         * every existing session is bit-for-bit what it was.
         */
        bool depth_write_locked = false;

        /** @brief whether the session's default pipeline is the one currently bound */
        [[nodiscard]] bool in_default_pipeline() const noexcept {
            return this->bound == this->default_name;
        }

        /** @brief bind the session's default pipeline when it is not already bound */
        void bind_default() {
            if (!this->in_default_pipeline()) {
                this->bind(this->target, this->default_name);
                this->bound = this->default_name;
            }
        }

        /** @brief bind @p name when it is not the currently bound pipeline */
        void bind_pipeline(std::string_view const name) {
            if (this->bound != name) {
                this->bind(this->target, name);
                this->bound = name;
            }
        }

        /**
         * @brief record the depth-write state when it differs from what is already recorded
         * @param enabled true = depth writes on (opaque passes); false = off (transparent
         *        draws, which must not occlude later back-to-front geometry)
         * @note a request from a LEAF is IGNORED when the session has locked the state (see
         *       depth_write_locked): a pass that must hold the write off cannot have it turned back on by
         *       the leaves it is drawing. The session's first set is the one that counts, which is why
         *       the lock is meant to be taken AFTER that set.
         */
        void set_depth_write(bool const enabled) {
            if (this->depth_write_locked) {
                return;
            }
            bool const want = enabled;
            if (!this->depth_write_known || this->depth_write_recorded != want) {
                this->set_depth_write_fn(this->target, want);
                this->depth_write_recorded = want;
                this->depth_write_known = true;
            }
        }

        /**
         * @brief force FRONT-face culling for the next group of leaves, whatever their materials say
         *
         * THE INVERTED HULL (the article's ① 描边) is the first caller and the reason this exists: a hull is drawn
         * with its FRONT faces culled, so that only the back faces survive the depth test and the result is a ring
         * OUTSIDE the silhouette rather than a second shaded surface over it. No pipeline state can state that on
         * its here, because every leaf's draw() calls set_cull_mode() with its `doubleSided` flag a few
         * instructions later - the exact shape `depth_write_locked` was added for, one state over.
         *
         * `false` IS THE WHOLE DEFAULT and it is not a fallback: a session that never sets it reaches
         * `set_cull_mode`'s original expression and records the identical command stream it did before this field
         * existed, which is what keeps every other pass and group unchanged.
         */
        bool forced_cull_front = false;

        /**
         * @brief record the cull mode for a material, honoring the session's two-sided flag
         * @param two_sided_material the primitive's glTF `doubleSided` flag (renders both faces)
         * @note callers pass their material flag and let the session decide: the shadow pass forces
         *       the contract's `cull_mode::none` regardless (see two_sided), the main pass keeps back-face culling
         *       for single-sided materials. Deduplicated like set_depth_write(), so consecutive
         *       leaves sharing a cull mode emit the state once.
         * @note `forced_cull_front` outranks both session and material (see its note): it is how the inverted
         *       hull states Cull Front for a group of leaves that would otherwise each put BACK/NONE back.
         */
        void set_cull_mode(bool const two_sided_material) {
            deren::promise::rhi::cull_mode want = deren::promise::rhi::cull_mode::back;
            if (this->forced_cull_front) {
                want = deren::promise::rhi::cull_mode::front;
            } else if (this->two_sided || two_sided_material) {
                want = deren::promise::rhi::cull_mode::none;
            }
            if (!this->cull_mode_known || this->cull_mode_recorded != want) {
                this->set_cull_mode_fn(this->target, want);
                this->cull_mode_recorded = want;
                this->cull_mode_known = true;
            }
        }
    };
} // namespace deren::engine
