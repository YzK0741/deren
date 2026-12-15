module deren.app.scripting:validation;

import deren.vstd;
import deren.scripting.managed_host;

namespace deren::app {
    bool is_finite(scripting::vector_3 value) {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    bool is_valid_pose(scripting::transform_value const& value) {
        return is_finite(value.position) && is_finite(value.rotation_degrees) && is_finite(value.scale) &&
               value.scale.x != 0.0f && value.scale.y != 0.0f && value.scale.z != 0.0f;
    }

    /** A finite value inside [low, high]; the runtime's own setters would clamp, scripts get an error. */
    bool in_range(float value, float low, float high) {
        return std::isfinite(value) && value >= low && value <= high;
    }
} // namespace deren::app
