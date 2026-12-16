module;

export module deren.engine.subtilis.asset;
export import deren.vstd;
import deren.engine.meshlet;
import deren.utility.shared;

export namespace deren::engine::subtilis {
    struct cluster_range {
        std::uint32_t first = 0, count = 0;
    };
    /// CPU order is bottom-up: every child precedes its parent. A node replaces ALL children.
    struct group_record {
        cluster_range coarse, children;
        float error = 0;
    };
    struct asset_description {
        std::span<meshlet const> clusters;
        std::span<group_record const> groups;
        std::span<std::uint32_t const> roots;
        std::uint32_t lod0_index_count = 0, total_index_count = 0;
    };
    enum class asset_error {
        invalid_cluster,
        invalid_cluster_range,
        invalid_hierarchy,
        invalid_error,
        invalid_lod0_coverage,
        capacity,
    };
    struct bounding_sphere {
        std::array<double, 3> center{};
        double radius = 0;
    };
    struct validated_group {
        group_record record;
        bounding_sphere bounds;
        std::uint32_t worst_cut = 0;
    };

    /// Carries validated CPU data. This layout is neither a disk format nor a shader ABI.
    class asset {
    public:
        asset(asset&& other) noexcept
            : cluster_list(std::move(other.cluster_list))
            , group_list(std::move(other.group_list))
            , root_list(std::move(other.root_list))
            , lod0_total(std::exchange(other.lod0_total, 0))
            , max_cut(std::exchange(other.max_cut, 0)) {
        }
        asset& operator=(asset&& other) noexcept {
            if (this != &other) {
                cluster_list = std::move(other.cluster_list);
                group_list = std::move(other.group_list);
                root_list = std::move(other.root_list);
                lod0_total = std::exchange(other.lod0_total, 0);
                max_cut = std::exchange(other.max_cut, 0);
            }
            return *this;
        }
        asset(asset const&) = delete ("asset is non-copyable: pass it by reference or construct a new instance");
        asset& operator=(asset const&) = delete ("asset is non-copyable: modify the existing instance instead");
        [[nodiscard]] std::span<meshlet const> clusters() const noexcept {
            return cluster_list;
        }
        [[nodiscard]] std::span<validated_group const> groups() const noexcept {
            return group_list;
        }
        [[nodiscard]] std::span<std::uint32_t const> roots() const noexcept {
            return root_list;
        }
        [[nodiscard]] std::uint32_t lod0_count() const noexcept {
            return lod0_total;
        }
        [[nodiscard]] std::uint32_t maximum_cut() const noexcept {
            return max_cut;
        }
        [[nodiscard]] static std::expected<asset, asset_error> make(asset_description const& input) {
            if (input.clusters.size() > std::numeric_limits<std::uint32_t>::max() ||
                input.groups.size() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(asset_error::capacity);
            }
            if (input.groups.empty()) {
                if (!input.clusters.empty() || !input.roots.empty() || input.lod0_index_count || input.total_index_count) {
                    return std::unexpected(asset_error::invalid_hierarchy);
                }
                return asset{};
            }
            if (!input.lod0_index_count || input.lod0_index_count % 3 || input.lod0_index_count > input.total_index_count) {
                return std::unexpected(asset_error::invalid_lod0_coverage);
            }
            for (auto const& c : input.clusters) {
                if (!c.index_count || c.index_count % 3 || c.index_count > meshlet_max_indices ||
                    c.first_index > input.total_index_count || c.index_count > input.total_index_count - c.first_index ||
                    c.base_vertex != 0 || !std::isfinite(c.center_x) || !std::isfinite(c.center_y) ||
                    !std::isfinite(c.center_z) || !std::isfinite(c.radius) || c.radius < 0 || !std::isfinite(c.axis_x) ||
                    !std::isfinite(c.axis_y) || !std::isfinite(c.axis_z) || !std::isfinite(c.cone_cos) || c.cone_cos < -1 ||
                    c.cone_cos > 1) {
                    return std::unexpected(asset_error::invalid_cluster);
                }
            }
            asset result;
            result.cluster_list.assign(input.clusters.begin(), input.clusters.end());
            result.group_list.reserve(input.groups.size());
            deren::utility::vessel::vector<std::uint8_t> cluster_handle(input.clusters.size(), 0);
            deren::utility::vessel::vector<std::uint8_t> parent(input.groups.size(), 0);
            deren::utility::vessel::vector<std::uint8_t> root_seen(input.groups.size(), 0);
            deren::utility::vessel::vector<cluster_range> finest;
            for (std::size_t i = 0; i < input.groups.size(); ++i) {
                auto const& g = input.groups[i];
                if (!g.coarse.count || g.coarse.first > input.clusters.size() ||
                    g.coarse.count > input.clusters.size() - g.coarse.first) {
                    return std::unexpected(asset_error::invalid_cluster_range);
                }
                if (g.children.first > i || g.children.count > i - g.children.first) {
                    return std::unexpected(asset_error::invalid_hierarchy);
                }
                if (!std::isfinite(g.error) || g.error < 0 || (!g.children.count && g.error != 0)) {
                    return std::unexpected(asset_error::invalid_error);
                }
                constexpr double infinity = std::numeric_limits<double>::infinity();
                std::array<double, 3> lo{infinity, infinity, infinity};
                std::array<double, 3> hi{-infinity, -infinity, -infinity};
                auto extend = [&](bounding_sphere const& b) {
                    for (std::uint32_t axis = 0; axis < 3; ++axis) {
                        double const min = b.center[axis] - b.radius;
                        double const max = b.center[axis] + b.radius;
                        lo[axis] = std::min(lo[axis], min);
                        hi[axis] = std::max(hi[axis], max);
                    }
                };
                for (std::uint32_t j = 0; j < g.coarse.count; ++j) {
                    auto index = g.coarse.first + j;
                    if (cluster_handle[index]++) {
                        return std::unexpected(asset_error::invalid_cluster_range);
                    }
                    auto const& c = input.clusters[index];
                    extend({{c.center_x, c.center_y, c.center_z}, c.radius});
                    if (!g.children.count) {
                        finest.push_back({c.first_index, c.index_count});
                    }
                }
                std::uint64_t children_budget = 0;
                for (std::uint32_t j = 0; j < g.children.count; ++j) {
                    auto child = g.children.first + j;
                    if (parent[child]++) {
                        return std::unexpected(asset_error::invalid_hierarchy);
                    }
                    auto const& c = result.group_list[child];
                    if (g.error < c.record.error) {
                        return std::unexpected(asset_error::invalid_error);
                    }
                    children_budget += c.worst_cut;
                    extend(c.bounds);
                }
                if (children_budget > std::numeric_limits<std::uint32_t>::max()) {
                    return std::unexpected(asset_error::capacity);
                }
                validated_group node{};
                node.record = g;
                node.worst_cut = std::max(g.coarse.count, static_cast<std::uint32_t>(children_budget));
                for (std::uint32_t axis = 0; axis < 3; ++axis) {
                    node.bounds.center[axis] = lo[axis] / 2 + hi[axis] / 2;
                }
                auto enclose = [&](bounding_sphere const& b) {
                    double distance = std::hypot(b.center[0] - node.bounds.center[0], b.center[1] - node.bounds.center[1],
                                                 b.center[2] - node.bounds.center[2]);
                    node.bounds.radius = std::max(node.bounds.radius, distance + b.radius);
                };
                for (std::uint32_t j = 0; j < g.coarse.count; ++j) {
                    auto const& c = input.clusters[g.coarse.first + j];
                    enclose({{c.center_x, c.center_y, c.center_z}, c.radius});
                }
                for (std::uint32_t j = 0; j < g.children.count; ++j) {
                    enclose(result.group_list[g.children.first + j].bounds);
                }
                node.bounds.radius = std::nextafter(node.bounds.radius, std::numeric_limits<double>::infinity());
                if (!std::isfinite(node.bounds.radius)) {
                    return std::unexpected(asset_error::invalid_cluster);
                }
                result.group_list.push_back(node);
            }
            if (std::ranges::find(cluster_handle, 0) != cluster_handle.end()) {
                return std::unexpected(asset_error::invalid_cluster_range);
            }
            for (auto root : input.roots) {
                if (root >= input.groups.size() || parent[root] || root_seen[root]++) {
                    return std::unexpected(asset_error::invalid_hierarchy);
                }
                result.root_list.push_back(root);
            }
            for (std::size_t i = 0; i < parent.size(); ++i) {
                if (!parent[i] && !root_seen[i]) {
                    return std::unexpected(asset_error::invalid_hierarchy);
                }
            }
            std::ranges::sort(finest, [](auto a, auto b) { return a.first < b.first; });
            std::uint64_t cursor = 0;
            for (auto r : finest) {
                if (r.first != cursor) {
                    return std::unexpected(asset_error::invalid_lod0_coverage);
                }
                cursor += r.count;
            }
            if (cursor != input.lod0_index_count) {
                return std::unexpected(asset_error::invalid_lod0_coverage);
            }
            result.lod0_total = static_cast<std::uint32_t>(finest.size());
            std::uint64_t budget = 0;
            for (auto root : result.root_list) {
                budget += result.group_list[root].worst_cut;
            }
            if (budget > result.lod0_total || budget > (1u << 14)) {
                return std::unexpected(asset_error::capacity);
            }
            result.max_cut = static_cast<std::uint32_t>(budget);
            return result;
        }

    private:
        asset() = default;
        deren::utility::vessel::vector<meshlet> cluster_list;
        deren::utility::vessel::vector<validated_group> group_list;
        deren::utility::vessel::vector<std::uint32_t> root_list;
        std::uint32_t lod0_total = 0, max_cut = 0;
    };
} // namespace deren::engine::subtilis
