module deren.app.scripting:validation;

import deren.vstd;
import deren.scripting.managed_host;

namespace deren::app {
    bool is_finite(scripting::vector_3 value) {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    /** A fixed-size float array from the ABI; a null pointer or any non-finite element is invalid. */
    bool is_finite(float const* values, std::size_t count) {
        if (values == nullptr) {
            return false;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (!std::isfinite(values[index])) {
                return false;
            }
        }
        return true;
    }

    /** A UTF-8 view whose bytes are valid for its length; empty views may carry a null pointer. */
    bool is_valid_string(scripting::utf8_view value) {
        return value.length == 0 || value.data != nullptr;
    }

    /** A UTF-8 view that must name a non-empty string. */
    bool is_non_empty_string(scripting::utf8_view value) {
        return value.length != 0 && value.data != nullptr;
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
