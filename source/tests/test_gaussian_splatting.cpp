#include "vk_test.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <vector>
import deren.utility.shared;
import deren.promise.rhi;
import deren.gaussian_loader;
import deren.engine.gaussian_splatting;
import deren.engine.render_resource;
import deren.engine.render_resource.instances;
// Observe only the allocation sizes made inside a sort call. Input construction is outside this window.
namespace allocation_probe {
    bool enabled = false;
    std::size_t largest = 0;
} // namespace allocation_probe
void* operator new(std::size_t size) {
    if (allocation_probe::enabled && size > allocation_probe::largest) {
        allocation_probe::largest = size;
    }
    if (void* result = std::malloc(size == 0 ? 1 : size)) {
        return result;
    }
    std::abort();
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* pointer) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, std::size_t) noexcept {
    std::free(pointer);
}
namespace gs = deren::engine::gaussian_splatting;
namespace {
    deren::gaussian::asset sample() {
        deren::gaussian::asset a{};
        deren::gaussian::particle p{};
        p.center = {1, 2, 3};
        p.scale = {1, 2, 3};
        p.rotation = {1, 0, 0, 0};
        p.opacity = 0.5f;
        p.sh[0] = 1;
        p.sh[1] = 2;
        p.sh[2] = 3;
        a.particles.push_back(p);
        return a;
    }
    bool close(float a, float b) {
        return std::abs(a - b) < 1e-5f;
    }
    void test_packing() {
        CHECK(sizeof(gs::geometry_record) == 48);
        CHECK(sizeof(gs::sh_record) == 192);
        CHECK(sizeof(gs::instance_record) == 160);
        CHECK(sizeof(gs::draw_reference) == 8);
        auto a = sample();
        auto result = gs::pack_asset(a);
        CHECK(result.has_value());
        if (!result || result->geometry.empty()) {
            CHECK(false);
            return;
        }
        auto const& g = result->geometry[0];
        CHECK((g.center_opacity == deren::utility::vessel::array<float, 4>({1, 2, 3, 0.5f})));
        CHECK((g.covariance_x == deren::utility::vessel::array<float, 4>({1, 0, 0, 0})));
        CHECK((g.covariance_yz == deren::utility::vessel::array<float, 4>({4, 0, 9, 0})));
        CHECK(result->sh[0].coefficients == a.particles[0].sh);
        CHECK((result->bounds_min == deren::utility::vessel::array<float, 3>({-2, -4, -6})));
        CHECK((result->bounds_max == deren::utility::vessel::array<float, 3>({4, 8, 12})));
        a.bounds_min = {100, 100, 100};
        CHECK(gs::pack_asset(a)->bounds_min[0] == -2);
        float const q = std::sqrt(0.5f);
        a.particles[0].rotation = {q, 0, 0, q};
        result = gs::pack_asset(a);
        CHECK(close(result->geometry[0].covariance_x[0], 4));
        CHECK(close(result->geometry[0].covariance_yz[0], 1));
        a.particles[0].rotation = {std::cos(0.3926990817f), 0, 0, std::sin(0.3926990817f)};
        result = gs::pack_asset(a);
        CHECK(close(result->geometry[0].covariance_x[0], 2.5f));
        CHECK(close(result->geometry[0].covariance_x[1], -1.5f));
        CHECK(close(result->geometry[0].covariance_yz[0], 2.5f));
        CHECK(close(result->geometry[0].covariance_yz[2], 9));
        CHECK(gs::pack_asset(deren::gaussian::asset{})->geometry.empty());
        a = sample();
        a.particles[0].center = {1, 1, 1};
        a.particles[0].scale = {1e-8f, 1e-8f, 1e-8f};
        result = gs::pack_asset(a);
        CHECK(result);
        CHECK(result->bounds_min[0] < 1.0f);
        CHECK(result->bounds_max[0] > 1.0f);
        a = sample();
        a.particles[0].center = {1e30f, 1e30f, 1e30f};
        a.particles[0].scale = {1e-8f, 1e-8f, 1e-8f};
        result = gs::pack_asset(a);
        CHECK(result);
        if (result) {
            CHECK(result->bounds_min[0] < a.particles[0].center[0]);
            CHECK(result->bounds_max[0] > a.particles[0].center[0]);
        }
        a = sample();
        a.particles[0].rotation = {-1, 0, 0, 0};
        a.particles[0].opacity = 0;
        CHECK(gs::pack_asset(a)->geometry[0].covariance_x[0] == 1);
        a.particles[0].opacity = 1;
        CHECK(gs::pack_asset(a));
        for (std::uint32_t degree = 0; degree <= 3; ++degree) {
            a = sample();
            a.sh_degree = degree;
            unsigned const used = 3 * (degree + 1) * (degree + 1);
            for (unsigned i = 0; i < used; ++i) {
                a.particles[0].sh[i] = static_cast<float>(i) + 0.25f;
            }
            for (unsigned i = used; i < 48; ++i) {
                a.particles[0].sh[i] = 123.0f;
            }
            result = gs::pack_asset(a);
            CHECK(result && result->sh_degree == degree);
            for (unsigned i = 0; i < 48; ++i) {
                CHECK(result->sh[0].coefficients[i] == (i < used ? a.particles[0].sh[i] : 0.0f));
            }
        }
    }
    void test_invalid_packing() {
        auto check = [](auto mutate) {
            auto a = sample();
            mutate(a);
            CHECK(!gs::pack_asset(a));
        };
        float const nan = std::numeric_limits<float>::quiet_NaN();
        check([nan](auto& a) { a.particles[0].center[0] = nan; });
        check([](auto& a) { a.particles[0].scale[0] = 0; });
        check([](auto& a) { a.particles[0].scale[0] = -1; });
        check([](auto& a) { a.particles[0].scale[0] = std::numeric_limits<float>::max(); });
        check([](auto& a) { a.particles[0].rotation = {0, 0, 0, 0}; });
        check([](auto& a) { a.particles[0].rotation = {2, 0, 0, 0}; });
        check([](auto& a) { a.particles[0].opacity = -0.1f; });
        check([](auto& a) { a.particles[0].opacity = 1.1f; });
        check([nan](auto& a) { a.particles[0].sh[0] = nan; });
        check([](auto& a) { a.sh_degree = 4; });
        check([nan](auto& a) { a.particles[0].rotation[0] = nan; });
        check([nan](auto& a) { a.particles[0].sh[47] = nan; });
        CHECK(gs::packed_byte_size(1).value() == 240);
        CHECK(gs::packed_byte_size(1, {1, 240}));
        CHECK(!gs::packed_byte_size(1, {1, 239}));
        CHECK(!gs::packed_byte_size(2, {1, 1000}));
        CHECK(!gs::packed_byte_size(std::numeric_limits<std::uint64_t>::max(),
                                    {std::numeric_limits<std::uint64_t>::max(), std::numeric_limits<std::uint64_t>::max()}));
        CHECK(!gs::pack_asset(sample(), {1, 239}));
        CHECK(gs::pack_asset(sample(), {1, 240}));
    }
} // namespace

void test_models() {
    glm::mat4 identity{1};
    CHECK(gs::validate_model(identity));
    auto model = glm::translate(identity, glm::vec3{2, 3, 4});
    model = glm::rotate(model, 0.4f, glm::vec3{0, 0, 1});
    model = glm::scale(model, glm::vec3{2});
    auto inv = gs::validate_model(model);
    CHECK(inv);
    if (inv) {
        auto product = model * *inv;
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned j = 0; j < 4; ++j) {
                CHECK(close(product[i][j], i == j ? 1.0f : 0.0f));
            }
        }
    }
    auto bad = identity;
    bad[0][0] = 2;
    CHECK(!gs::validate_model(bad));
    bad = identity;
    bad[0][0] = -1;
    CHECK(!gs::validate_model(bad));
    bad = identity;
    bad[1][0] = 0.25f;
    CHECK(!gs::validate_model(bad));
    bad = identity;
    bad[0][3] = 0.01f;
    CHECK(!gs::validate_model(bad));
    bad = identity;
    bad[3][3] = 2;
    CHECK(!gs::validate_model(bad));
    bad = glm::mat4{0};
    CHECK(!gs::validate_model(bad));
    bad = glm::scale(identity, glm::vec3{std::numeric_limits<float>::denorm_min()});
    CHECK(!gs::validate_model(bad));
    bad = identity;
    bad[3][0] = std::numeric_limits<float>::infinity();
    CHECK(!gs::validate_model(bad));
}
void test_sorting() {
    auto a = sample();
    a.particles[0].center = {0, 0, -1};
    a.particles.push_back(a.particles[0]);
    a.particles[1].center[2] = -3;
    deren::utility::vessel::array<gs::sort_instance, 2> instances = {
        gs::sort_instance{&a, glm::mat4{1}, 20}, gs::sort_instance{&a, glm::translate(glm::mat4{1}, glm::vec3{0, 0, -1}), 10}};
    auto sorted = gs::sort_draw_references(instances, {});
    CHECK(sorted && sorted->size() == 4);
    if (sorted && sorted->size() == 4) {
        CHECK((*sorted)[0].instance_index == 1 && (*sorted)[0].local_gaussian_index == 1);
        CHECK((*sorted)[1].instance_index == 0 && (*sorted)[1].local_gaussian_index == 1);
        CHECK((*sorted)[2].instance_index == 1 && (*sorted)[2].local_gaussian_index == 0);
        CHECK((*sorted)[3].instance_index == 0 && (*sorted)[3].local_gaussian_index == 0);
    }
    sorted = gs::sort_draw_references(instances, {{0, 0, 0}, {0, 0, 1}});
    CHECK(sorted && sorted->size() == 4);
    if (sorted && !sorted->empty()) {
        CHECK((*sorted)[0].instance_index == 0 && (*sorted)[0].local_gaussian_index == 0);
    }
    instances[1].model = glm::mat4{1};
    a.particles[1].center[2] = -1;
    sorted = gs::sort_draw_references(instances, {});
    if (sorted && sorted->size() == 4) {
        CHECK((*sorted)[0].instance_index == 1 && (*sorted)[0].local_gaussian_index == 0);
        CHECK((*sorted)[1].instance_index == 1 && (*sorted)[1].local_gaussian_index == 1);
        CHECK((*sorted)[2].instance_index == 0 && (*sorted)[2].local_gaussian_index == 0);
    }
    std::swap(instances[0], instances[1]);
    sorted = gs::sort_draw_references(instances, {});
    CHECK(sorted && sorted->size() == 4);
    if (sorted && sorted->size() == 4) {
        CHECK((*sorted)[0].instance_index == 0);
        CHECK((*sorted)[0].local_gaussian_index == 0);
        CHECK((*sorted)[1].local_gaussian_index == 1);
    }
    std::swap(instances[0], instances[1]);
    auto overflow = instances;
    overflow[0].model = glm::scale(glm::mat4{1}, glm::vec3{std::numeric_limits<float>::max()});
    a.particles[0].center[2] = -2;
    CHECK(!gs::sort_draw_references(overflow, {}));
    a.particles[0].center[2] = -1;
    CHECK(gs::sort_draw_references(instances, {}, {4, 32}));
    CHECK(!gs::sort_draw_references(instances, {}, {3, 32}));
    CHECK(!gs::sort_draw_references(instances, {}, {4, 31}));
    instances[1].stable_id = 20;
    CHECK(!gs::sort_draw_references(instances, {}));
    instances[1].stable_id = 10;
    instances[1].asset = nullptr;
    CHECK(!gs::sort_draw_references(instances, {}));
    instances[1].asset = &a;
    CHECK(!gs::sort_draw_references(instances, {{0, 0, 0}, {0, 0, 0}}));
    CHECK(!gs::sort_draw_references(instances, {{0, 0, 0}, {0, 0, -2}}));
    CHECK(!gs::sort_draw_references(instances, {{std::numeric_limits<float>::infinity(), 0, 0}, {0, 0, -1}}));
    a.particles[0].center[2] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!gs::sort_draw_references(instances, {}));
    a.particles.clear();
    CHECK(gs::sort_draw_references(instances, {})->empty());
    instances[1].stable_id = 20;
    CHECK(!gs::sort_draw_references(instances, {}));
    CHECK(gs::sort_draw_references({}, {})->empty());
}

namespace rhi = deren::promise::rhi;
struct upload_probe;
struct probe_buffer : rhi::buffer {
    static constexpr std::string_view tag = "gaussian_probe_buffer";
    [[nodiscard]] std::string_view get_tag() const noexcept override {
        return tag;
    }
    unsigned index;
    int& releases;
    std::uint64_t capacity;
    probe_buffer(unsigned i, int& r, std::uint64_t size)
        : index(i)
        , releases(r)
        , capacity(size) {
    }
    void release() noexcept override {
        ++releases;
        delete this;
    }
    std::uint64_t size() const noexcept override {
        return capacity;
    }
    std::span<std::byte> mapped() noexcept override {
        return {};
    }
};
struct probe_address : rhi::device_address {
    static constexpr std::string_view tag = "gaussian_probe_address";
    [[nodiscard]] std::string_view get_tag() const noexcept override {
        return tag;
    }
    unsigned zero_at = 0, unaligned_at = 0;
    probe_address() {
    }
    std::uint64_t buffer_address(rhi::buffer const& b, std::uint64_t) const noexcept override {
        auto const& buffer = static_cast<probe_buffer const&>(b);
        return buffer.index == zero_at ? 0 : buffer.index * 4096ull + (buffer.index == unaligned_at ? 1 : 0);
    }
};
struct upload_probe : rhi::api_core, rhi::resource_factory, rhi::command_context, rhi::frame_context {
    static constexpr std::string_view tag = "gaussian_upload_probe";
    [[nodiscard]] std::string_view get_tag() const noexcept override {
        return tag;
    }
    void release() noexcept override {
    }
    [[nodiscard]] rhi::stage_time_map get_time_profiling() const override {
        return {};
    }
    void record_stage_time(std::string_view, double) override {
    }
    void reset_time_profiling_window() override {
    }
    bool supported = true;
    unsigned fail_at = 0, calls = 0, undersized_at = 0;
    int releases = 0;
    int idle_calls = 0;
    probe_address address;
    deren::utility::vessel::vector<rhi::buffer_desc> descriptors;
    deren::utility::vessel::vector<deren::utility::vessel::vector<std::byte>> bytes;
    upload_probe() {
        bind_views(*this, *this, *this);
    }
    rhi::ability_bits abilities() const noexcept override {
        return supported ? rhi::to_bits(rhi::extension_kind::device_address) : 0;
    }
    rhi::extension* query_extension(rhi::extension_kind kind) noexcept override {
        return supported && kind == rhi::extension_kind::device_address ? &address : nullptr;
    }
    rhi::unique_object<rhi::buffer> create_buffer(rhi::buffer_desc const& desc) override {
        ++calls;
        // The published storage_gpu_only intent is allocate-only.
        if (desc.usage == rhi::buffer_usage::storage_gpu_only && !desc.initial_bytes.empty()) {
            return nullptr;
        }
        if (calls == fail_at) {
            return nullptr;
        }
        auto copy = desc;
        copy.initial_bytes = {};
        descriptors.push_back(copy);
        bytes.emplace_back(desc.initial_bytes.begin(), desc.initial_bytes.end());
        return rhi::unique_object<rhi::buffer>{
            new probe_buffer(calls, releases, calls == undersized_at ? desc.size - 1 : desc.size)};
    }
    /// abi 35: this probe records no batches - the two slots exist so the class stays concrete; the
    /// probe's batch semantics live in source/tests/probe_backend.cpp.
    [[nodiscard]] rhi::mergeable_command_buffer_ref make_mergeable_command_buffer(rhi::command_buffer_desc const&) override {
        return {};
    }
    [[nodiscard]] rhi::error submit(std::span<rhi::mergeable_command_buffer_ref const>) override {
        return rhi::error::unsupported;
    }

    rhi::unique_object<rhi::image> create_image(rhi::image_desc const&) override {
        return nullptr;
    }
    rhi::unique_object<rhi::acceleration_structure>
    create_acceleration_structure(rhi::acceleration_structure_desc const&) override {
        return nullptr;
    }
    rhi::unique_object<rhi::micromap> create_micromap(rhi::micromap_desc const&) override {
        return nullptr;
    }
    rhi::unique_object<rhi::sampler> create_sampler(rhi::sampler_desc const&) override {
        return nullptr;
    }
    rhi::unique_object<rhi::shader> create_shader(rhi::shader_desc const&) override {
        return nullptr;
    }
    rhi::unique_object<rhi::pipeline> create_pipeline(rhi::pipeline_desc const&) override {
        return nullptr;
    }

    rhi::command_buffer* begin_commands() override {
        return nullptr;
    }
    rhi::image* frame_image() noexcept override {
        return nullptr;
    }
    rhi::buffer* frame_readback_buffer() noexcept override {
        return nullptr;
    }
    rhi::submit_info frame_begin() override {
        return {};
    }
    rhi::error present() override {
        return rhi::error::unsupported;
    }
    void wait_idle() override {
        ++idle_calls;
    }
    rhi::frame_walker* walk_frames() noexcept override {
        return nullptr;
    }
    rhi::gpu_profiler* profiler() noexcept override {
        return nullptr;
    }
    rhi::swapchain* frame_swapchain() noexcept override {
        return nullptr;
    }
    rhi::error submit() override {
        return rhi::error::unsupported;
    }
    rhi::error submit(rhi::command_buffer&) override {
        return rhi::error::unsupported;
    }
    rhi::unique_object<rhi::command_buffer> create_command_buffer(rhi::command_buffer_desc const&) override {
        return nullptr;
    }
    rhi::shared_object<rhi::command_buffer> make_command_buffer(rhi::command_buffer_desc const&) override {
        return {};
    }
    std::uint32_t api_version() const noexcept override {
        return rhi::abi_version;
    }
};
/// The upload path requires a device handle that stays valid. The probe's release is a no-op, so the
/// stack probe can stand in for that handle in these tests.
template <typename asset_type>
auto upload_with_device(upload_probe& probe, asset_type&& asset, gs::foundation_limits limits = {}) {
    return gs::upload_asset(probe, std::forward<asset_type>(asset), limits, rhi::shared_object<rhi::api_core>{&probe});
}

template <typename Asset> void check_asset_storage(Asset const& asset) {
    if constexpr (requires { asset.resources(); }) {
        CHECK(asset.resources().size() == 2);
    } else {
        CHECK_MSG(false, "Static Gaussian buffers must be registered in a passchain snapshot");
    }
}
void test_upload() {
    auto packed = gs::pack_asset(sample());
    CHECK(packed);
    if (!packed) {
        return;
    }
    upload_probe probe;
    auto result = upload_with_device(probe, *packed);
    CHECK(result && *result);
    if (result && *result) {
        check_asset_storage(**result);
        CHECK((*result)->particle_count() == 1);
        CHECK((*result)->byte_size() == 240);
        CHECK((*result)->sh_degree() == 0);
        CHECK((*result)->geometry_address() == 4096);
        CHECK((*result)->sh_address() == 8192);
        CHECK((*result)->bounds_min() == packed->bounds_min);
        CHECK((*result)->bounds_max() == packed->bounds_max);
        CHECK(probe.descriptors.size() == 2);
        CHECK(probe.descriptors[0].size == 48);
        CHECK(probe.descriptors[1].size == 192);
        for (auto const& d : probe.descriptors) {
            CHECK(d.usage == rhi::buffer_usage::uniform_gpu_only);
            CHECK(rhi::has_flag(d.flags, rhi::buffer_flag::storage));
            CHECK(rhi::has_flag(d.flags, rhi::buffer_flag::device_address));
        }
        CHECK(std::memcmp(probe.bytes[0].data(), packed->geometry.data(), 48) == 0);
        CHECK(std::memcmp(probe.bytes[1].data(), packed->sh.data(), 192) == 0);
        auto shared = *result;
        result->reset();
        CHECK(probe.releases == 0);
        shared.reset();
        CHECK(probe.releases == 2);
        CHECK(probe.idle_calls == 1);
    }
    upload_probe absent;
    absent.supported = false;
    auto failed = upload_with_device(absent, *packed);
    CHECK(!failed && failed.error().code == gs::error_code::unsupported);
    CHECK(absent.calls == 0);
    for (unsigned i = 1; i <= 2; ++i) {
        upload_probe failing;
        failing.fail_at = i;
        failed = upload_with_device(failing, *packed);
        CHECK(!failed && failed.error().code == gs::error_code::allocation_failure);
        CHECK(failing.releases == static_cast<int>(i) - 1);
    }
    for (unsigned i = 1; i <= 2; ++i) {
        upload_probe zero;
        zero.address.zero_at = i;
        failed = upload_with_device(zero, *packed);
        CHECK(!failed && failed.error().code == gs::error_code::invalid_address);
        CHECK(zero.releases == 2); // Admission rejects the complete unused candidate set.
    }
    for (unsigned i = 1; i <= 2; ++i) {
        upload_probe short_buffer;
        short_buffer.undersized_at = i;
        failed = upload_with_device(short_buffer, *packed);
        CHECK(!failed && failed.error().code == gs::error_code::allocation_failure);
        CHECK(short_buffer.releases == 2);
    }
    for (unsigned i = 1; i <= 2; ++i) {
        upload_probe unaligned;
        unaligned.address.unaligned_at = i;
        failed = upload_with_device(unaligned, *packed);
        CHECK(!failed && failed.error().code == gs::error_code::invalid_address);
        CHECK(unaligned.releases == 2);
    }
    upload_probe empty;
    empty.supported = false;
    auto nothing = gs::pack_asset(deren::gaussian::asset{});
    result = upload_with_device(empty, *nothing);
    CHECK(result && *result);
    if (result && *result) {
        CHECK((*result)->particle_count() == 0);
        CHECK((*result)->geometry_address() == 0);
        CHECK((*result)->sh_address() == 0);
    }
    CHECK(empty.calls == 0);
    result->reset(); // The empty asset's handle points at `empty`, so release it while that probe is valid.
    auto bad = [&](auto mutate) {
        auto p = *packed;
        mutate(p);
        upload_probe check;
        auto invalid = upload_with_device(check, p);
        CHECK(!invalid && invalid.error().code == gs::error_code::invalid_argument);
        CHECK(check.calls == 0);
    };
    bad([](auto& p) { p.sh.clear(); });
    bad([](auto& p) { p.sh_degree = 4; });
    bad([](auto& p) { p.geometry[0].center_opacity[3] = 2; });
    bad([](auto& p) { p.geometry[0].covariance_x[0] = -1; });
    bad([](auto& p) { p.geometry[0].covariance_x[1] = 100; });
    bad([](auto& p) { p.sh[0].coefficients[0] = std::numeric_limits<float>::quiet_NaN(); });
    bad([](auto& p) { p.geometry[0].covariance_x[3] = 1; });
    bad([](auto& p) { p.bounds_min[0] = 100; });
    bad([](auto& p) { p.sh[0].coefficients[47] = 1; });
    bad([](auto& p) { p.geometry[0].center_opacity[0] = std::numeric_limits<float>::infinity(); });
    bad([](auto& p) { p.bounds_max[0] = std::numeric_limits<float>::quiet_NaN(); });
    upload_probe narrow;
    auto manual = *packed;
    manual.bounds_min = {1, 2, 3};
    manual.bounds_max = {1, 2, 3};
    auto rebuilt = upload_with_device(narrow, manual);
    CHECK(rebuilt && *rebuilt);
    if (rebuilt && *rebuilt) {
        CHECK((*rebuilt)->bounds_min() == packed->bounds_min);
        CHECK((*rebuilt)->bounds_max() == packed->bounds_max);
    }
    bad([](auto& p) {
        p.geometry[0].covariance_x = {1, 0, 0, 0};
        p.geometry[0].covariance_yz = {1e-6f, 9e-4f, 1e-6f, 0};
    });
    upload_probe limited;
    failed = upload_with_device(limited, *packed, {1, 239});
    CHECK(!failed && failed.error().code == gs::error_code::limit_exceeded);
    CHECK(limited.calls == 0);
}

void test_invalid_sort_allocation() {
    auto check = [](auto mutate) {
        auto asset = sample();
        asset.particles.resize(4096, asset.particles[0]);
        mutate(asset.particles[0]);
        deren::utility::vessel::array<gs::sort_instance, 1> instances = {gs::sort_instance{&asset, glm::mat4{1}, 1}};
        allocation_probe::largest = 0;
        allocation_probe::enabled = true;
        auto result = gs::sort_draw_references(instances, {});
        allocation_probe::enabled = false;
        CHECK(!result && result.error().code == gs::error_code::invalid_argument);
        CHECK(allocation_probe::largest < 1024); // A diagnostic string is allowed; a 64 KiB key array is not.
    };
    check([](auto& p) { p.scale[0] = 0; });
    check([](auto& p) { p.rotation = {0, 0, 0, 0}; });
    check([](auto& p) { p.opacity = 2; });
    check([](auto& p) { p.sh[0] = std::numeric_limits<float>::quiet_NaN(); });
}
void test_covariance_tolerance() {
    auto packed = *gs::pack_asset(sample());
    auto good = [&](deren::utility::vessel::array<float, 4> x, deren::utility::vessel::array<float, 4> yz) {
        auto asset = packed;
        asset.geometry[0].covariance_x = x;
        asset.geometry[0].covariance_yz = yz;
        upload_probe probe;
        auto result = upload_with_device(probe, asset);
        CHECK(result && *result);
    };
    good({1, 2, 3, 0}, {4, 6, 9, 0});                          // rank one: v v^T, v=(1,2,3)
    good({1, 0, 0, 0}, {1, 0, 0, 0});                          // rank two
    good({0, 0, 0, 0}, {0, 0, 0, 0});                          // float-underflowed point covariance
    good({1, std::nextafter(1.0f, 2.0f), 0, 0}, {1, 0, 1, 0}); // one-ULP negative eigenvalue
    auto bad = [&](deren::utility::vessel::array<float, 4> x, deren::utility::vessel::array<float, 4> yz) {
        auto asset = packed;
        asset.geometry[0].covariance_x = x;
        asset.geometry[0].covariance_yz = yz;
        upload_probe probe;
        auto result = upload_with_device(probe, asset);
        CHECK(!result && result.error().code == gs::error_code::invalid_argument);
        CHECK(probe.calls == 0);
    };
    bad({1, 0, 0, 0}, {1e-6f, 2.1e-6f, 1e-6f, 0}); // just beyond the direct eigenvalue bound
    bad({1, 0.7f, 0.7f, 0}, {1, -0.03f, 1, 0});    // all pairwise minors positive, determinant negative
    bad({1, 1.000002f, 0, 0}, {1, 0, 1, 0});
    for (float angle : {0.15f, 0.6f, 1.1f}) {
        auto input = sample();
        input.particles[0].scale = {1, 1e-6f, 1e-12f};
        input.particles[0].rotation = {std::cos(angle), 0, 0, std::sin(angle)};
        auto converted = gs::pack_asset(input);
        CHECK(converted);
        if (!converted) {
            continue;
        }
        upload_probe probe;
        auto result = upload_with_device(probe, *converted);
        CHECK(result && *result);
    }
}
void test_upload_root() {
    auto device = std::make_shared<upload_probe>();
    std::weak_ptr<upload_probe> root = device;
    auto packed = std::make_shared<gs::packed_asset const>(*gs::pack_asset(sample()));
    std::weak_ptr<gs::packed_asset const> source = packed;
    auto asset = gs::upload_asset(*device, packed, {}, rhi::shared_object<rhi::api_core>{device});
    CHECK(asset);
    if (!asset) {
        return;
    }
    packed.reset();
    CHECK(source.expired()); // Upload aliases are released; no duplicate packed cloud stays resident.
    auto snapshot = (*asset)->resources();
    namespace rr = deren::engine::render_resource;
    auto geometry = snapshot.find(rr::resource_id::gaussian_geometry);
    auto sh = snapshot.find(rr::resource_id::gaussian_sh);
    CHECK(geometry && sh && snapshot.group(rr::instances::lifetime::scene).size() == 2);
    CHECK(!geometry->description.initial_data && !sh->description.initial_data);
    CHECK(geometry->description.initialization_key && sh->description.initialization_key);
    geometry.reset();
    sh.reset();
    asset->reset();
    device.reset();
    CHECK(!root.expired());
    snapshot = {};
    CHECK(root.expired());
    upload_probe other;
    auto unrelated = std::make_shared<upload_probe>();
    auto input = std::make_shared<gs::packed_asset const>(*gs::pack_asset(sample()));
    auto refused = gs::upload_asset(other, input, {}, rhi::shared_object<rhi::api_core>{unrelated});
    CHECK(!refused && refused.error().code == gs::error_code::invalid_argument && other.calls == 0);
    auto missing = upload_with_device(other, std::shared_ptr<gs::packed_asset const>{});
    CHECK(!missing && missing.error().code == gs::error_code::invalid_argument && other.calls == 0);
}
int main() {
    test_upload();
    test_packing();
    test_invalid_packing();
    test_models();
    test_sorting();
    test_upload_root();
    test_invalid_sort_allocation();
    test_covariance_tolerance();
    return deren::vk_test::finish("gaussian_splatting");
}
