module;
#include "../radiance_cube_capture.hpp"

#include <glm/glm.hpp>
module deren.app.application;

import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.engine.runtime;
import deren.utility;
import deren.utility.shared;
import deren.app.renderer;
import deren.engine.math;
import deren.engine.lighting.radiance_capture;

namespace deren::app::bindings {
    namespace {
        auto request_managed_screenshot(void* opaque) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            context->services.runtime->request_screenshot();
            return true;
        }

        // OFFSCREEN CUBE CAPTURE (ABI 30). The camera and the pass are the host's to install; the face
        // loop, the cadence, and the output path belong to the managed game, which is why these are
        // four separate entries rather than one blocking capture call.
        auto set_managed_capture_camera(void* opaque, std::uint8_t enabled, float const position[3], std::uint32_t face,
                                        float near_plane, float far_plane) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || context->services.renderer == nullptr) {
                return false;
            }
            if (enabled == 0) {
                context->services.runtime->set_camera_override(std::nullopt);
                context->services.renderer->set_radiance_capture(false);
                return true;
            }
            if (position == nullptr || face > 5) {
                return false;
            }
            context->services.runtime->set_camera_override(deren::engine::make_cube_capture_camera(
                glm::vec3(position[0], position[1], position[2]), face, near_plane, far_plane));
            context->services.renderer->set_radiance_capture(true);
            return true;
        }

        auto request_managed_radiance(void* opaque) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            return context != nullptr && context->services.runtime != nullptr &&
                   context->services.runtime->request_radiance_capture();
        }

        auto acquire_managed_radiance(void* opaque, std::uint32_t& width, std::uint32_t& height, float* rgba,
                                      std::uint32_t float_count) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr || rgba == nullptr) {
                return false;
            }
            auto image = context->services.runtime->acquire_radiance_image();
            if (!image) {
                deren::utility::error("radiance readback failed: {}", image.error());
                return false;
            }
            std::uint64_t const expected = static_cast<std::uint64_t>(image->width) * image->height * 4;
            if (expected != float_count || image->rgba.size() != expected) {
                deren::utility::error("radiance readback: image is {}x{} ({} floats), caller has {}", image->width,
                                      image->height, image->rgba.size(), float_count);
                return false;
            }
            // The readback is the rendered face as the pass saw it: mirrored in X and with the alpha
            // lane carrying storage noise rather than coverage. Cubemap faces are canonical, so the
            // engine's own canonicalizer converts it before the caller sees anything: the managed side
            // then stores raw faces and never has to know the capture convention.
            if (image->width != image->height) {
                deren::utility::error("radiance readback: {}x{} is not a square face", image->width, image->height);
                return false;
            }
            if (!deren::engine::radiance_detail::canonicalize_face(
                    std::span<float const>{image->rgba.data(), image->rgba.size()}, static_cast<std::int32_t>(image->width),
                    std::span<float>{rgba, static_cast<std::size_t>(expected)})) {
                deren::utility::error("radiance readback: the {}x{} face is not canonicalizable", image->width, image->height);
                return false;
            }
            width = image->width;
            height = image->height;
            return true;
        }

        auto write_managed_radiance_cube(void*, std::string_view path, std::uint32_t size, float const* pixels,
                                         std::uint32_t float_count) -> bool {
            if (pixels == nullptr || path.empty()) {
                return false;
            }
            auto const written = deren::app::radiance_capture::write_cube(std::filesystem::path(path), static_cast<int>(size),
                                                                          std::span<float const>{pixels, float_count});
            if (!written) {
                deren::utility::error("radiance cube: {}", deren::app::radiance_capture::describe(written.error()));
                // "invalid pixels" alone is not actionable: report the FIRST offending float, so a
                // capture that produced a negative radiance, a NaN, or a non-unit alpha names itself.
                auto const count = std::size_t{float_count};
                auto const expected = std::size_t{6} * size * size * 4;
                if (count != expected) {
                    deren::utility::error("radiance cube: {} float(s), expected {} for {}px", count, expected, size);
                } else {
                    for (std::size_t index = 0; index < count; ++index) {
                        auto const value = pixels[index];
                        auto const channel = index % 4;
                        if (!std::isfinite(value) || value < 0.0F || value > 65504.0F || (channel == 3 && value != 1.0F)) {
                            deren::utility::error(
                                "radiance cube: first invalid value {} at pixel {} channel {} ({}x{} face {})", value,
                                index / 4, channel, size, size, (index / 4) / (std::size_t{size} * size));
                            break;
                        }
                    }
                }
                return false;
            }
            deren::utility::log("radiance cube: wrote '{}' ({}px, 6 faces)", std::string(path), size);
            return true;
        }
    } // namespace

    void bind_capture(managed_scene_host& host) {
        host.request_screenshot = request_managed_screenshot;
        host.set_capture_camera = set_managed_capture_camera;
        host.request_radiance_capture = request_managed_radiance;
        host.acquire_radiance_image = acquire_managed_radiance;
        host.write_radiance_cube = write_managed_radiance_cube;
    }
} // namespace deren::app::bindings
