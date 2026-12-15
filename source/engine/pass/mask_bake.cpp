// The alphaMode MASK bake's implementation: the pipeline it builds and the dispatch per caster. Moved out of
// `runtime::make_mask_bake_pipeline` and the mask branch of
// `runtime::record_acceleration_structures` UNCHANGED in behaviour - the same heap slots (the bindless texture
// array and the material table), the same 44-byte push block, the same
// 64-wide workgroup and the same one dispatch per caster - so the A/B against the parent commit decides it.

module;

#include <glm/glm.hpp>
module deren.engine.pass.mask_bake;
import deren.vstd;
import deren.utility.shared;

import deren.engine.pipelines; // build_mask_bake: the compute pipeline this job builds
import deren.utility;

namespace deren::engine::pass {

    mask_bake_job::~mask_bake_job() {
        this->release_contract();
    }

    void mask_bake_job::release_contract() noexcept {
        this->pass_pipeline.reset();
    }

    bool mask_bake_job::ready() const noexcept {
        return this->pass_pipeline.has_value();
    }

    std::expected<void, deren::utility::vessel::string> mask_bake_job::create(pass_context const& context) {
        if (context.face == nullptr) {
            return std::unexpected(deren::utility::vessel::string("mask bake: no device"));
        }
        if (this->built_against != nullptr && this->built_against != context.face) {
            this->release_contract();
        }
        this->built_against = context.face;
        std::span<std::uint8_t const> const spirv =
            context.shader != nullptr ? context.shader(context.parent, shader_name) : std::span<std::uint8_t const>{};
        if (spirv.empty()) {
            return std::unexpected(deren::utility::vessel::string("mask bake: the parent has no ") +
                                   deren::utility::vessel::string(shader_name));
        }
        // Everything the bake reads is a heap slot the shader names itself: the material table (the alpha
        // texture's index, the base colour factor's alpha, the cutoff) and the bindless texture array.
        auto built = pipelines::build_mask_bake(*context.face, spirv);
        if (!built) {
            return std::unexpected(std::move(built.error()));
        }
        this->pass_pipeline = std::move(built->trace);
        deren::utility::log("SUCCESS: alphaMode MASK bake pipeline created (the mask is collapsed into the structures)");
        return {};
    }

    void mask_bake_job::record(deren::promise::rhi::command_buffer& commands, mask_bake_request const& request,
                               void* const push_source,
                               bool (*push_raw)(void* parent, deren::promise::rhi::command_buffer& commands,
                                                std::span<std::byte const> bytes)) const noexcept {
        if (!this->ready() || request.triangle_count == 0) {
            return;
        }
        auto const halves = [](std::uint64_t const address) {
            return glm::uvec2(static_cast<std::uint32_t>(address & 0xFFFFFFFFu), static_cast<std::uint32_t>(address >> 32u));
        };
        mask_bake_push_constants bake;
        bake.source_vertices = halves(request.source_vertices);
        bake.source_indices = halves(request.source_indices);
        bake.destination = halves(request.destination);
        bake.source_stride = request.source_stride;
        bake.destination_stride = request.destination_stride;
        bake.index_type = request.index_type;
        bake.triangle_count = request.triangle_count;
        bake.material_index = request.material_index;
        // THE BIND RIDES THE CONTRACT (abi 21): the pipeline this JOB builds IS a contract pipeline (the builders
        // create through `api_core::create_pipeline`), so `bind_pipeline` carries the compute bind point the
        // backend decided. NO RECORD STEP BINDS FOR THIS JOB - it is not a frame pass, the acceleration-structure set
        // drives it - so this is the one place its pipeline is bound, and a job whose pipeline has no contract
        // handle is a wiring bug that is REPORTED rather than recorded into the void.
        if (!this->pass_pipeline.has_value() || this->pass_pipeline->contract == nullptr) {
            deren::utility::log("mask bake: the job's pipeline has no contract handle - the bake is skipped");
            return;
        }
        if (commands.bind_pipeline(*this->pass_pipeline->contract) != deren::promise::rhi::error::ok) {
            return; // a refused bind would record the push and the dispatch with no pipeline bound
        }
        // THE BLOCK GOES AS DATA, not as a push constant: the pipeline has no layout (see the header). This shader
        // declares no heap indices, so nothing is appended - the block is pushed exactly as declared. The job's
        // set is no longer bound either: the material table and the bindless textures are heap slots the shader
        // names itself, and a set bound to a layout-less pipeline is invalid.
        if (push_raw != nullptr) {
            [[maybe_unused]] bool const pushed = push_raw(push_source, commands, std::as_bytes(std::span(&bake, 1)));
        }
        commands.dispatch((bake.triangle_count + group_size - 1u) / group_size, 1, 1);
    }

} // namespace deren::engine::pass
