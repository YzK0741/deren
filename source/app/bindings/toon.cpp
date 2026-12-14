module;
#include <glm/glm.hpp>
module deren.app.application;

import :bindings;
import deren.vstd;
import deren.utility.shared;
import deren.app.scripting;
import deren.engine.runtime;
import deren.engine.primitive;
import deren.scripting.managed_host;

namespace deren::app::bindings {
    namespace {
        // The toon light rig: the managed side hands over all ten lanes, the frame thread publishes
        // them between frames. This writes the queued value only; the block the character stage reads
        // is the runtime's, and it may not move while a frame is in flight.
        auto set_managed_toon_rig(void* opaque, deren::scripting::toon_rig_desc const& rig) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->toon.rig = rig;
            context->toon.pending = true;
            return true;
        }

        auto get_managed_toon_rig(void* opaque, deren::scripting::toon_rig_desc& out) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr) {
                return false;
            }
            out = context->toon.rig;
            return true;
        }

        auto set_managed_toon_shading(void* opaque, float steps, float softness) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->set_toon_shading(steps, softness);
            return true;
        }

        // One character slot's head frame. The engine keeps one block per slot and uploads the whole
        // array every frame, so this is a plain write between frames: the managed side has already
        // normalised the axes and decided what the `.w` flags mean (captured frame, known centre).
        auto set_managed_head_basis(void* opaque, std::uint32_t index, deren::scripting::head_basis_desc const& value) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            auto const axis = [](float const(&values)[3]) { return glm::vec3(values[0], values[1], values[2]); };
            context->services.runtime->set_head_basis(
                index, deren::engine::head_ubo{.front = glm::vec4(axis(value.front), value.captured != 0 ? 1.0F : 0.0F),
                                               .right = glm::vec4(axis(value.right), 0.0F),
                                               .up = glm::vec4(axis(value.up), 0.0F),
                                               .center = glm::vec4(axis(value.center), value.has_center != 0 ? 1.0F : 0.0F)});
            return true;
        }
    } // namespace

    void apply_toon_requests(managed_bind_context& context) {
        if (context.toon.pending) {
            context.toon.pending = false;
            deren::engine::toon_rig rig = {};
            std::memcpy(&rig, &context.toon.rig, sizeof(rig));
            context.services.runtime->set_toon_rig(rig);
            deren::utility::log("toon: light rig applied from managed code - day strength {:.3f}, head light {:.2f} at day 1 "
                                "of {:.2f} at day 0, env strength {:.2f}, shadow softness {}",
                                rig.day.x, rig.other_light.y, rig.other_light.x, rig.env.x,
                                static_cast<int>(rig.shadow_softness.x));
        }
    }

    void bind_toon(managed_scene_host& host) {
        host.set_toon_rig = set_managed_toon_rig;
        host.get_toon_rig = get_managed_toon_rig;
        host.set_toon_shading = set_managed_toon_shading;
        host.set_head_basis = set_managed_head_basis;
    }
} // namespace deren::app::bindings
