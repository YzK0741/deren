module;

export module deren.engine.subtilis.dag_asset;
export import deren.vstd;
export import deren.engine.meshlet;

export namespace deren::engine::subtilis {
    inline constexpr std::uint32_t dag_none = std::numeric_limits<std::uint32_t>::max();
    struct dag_range {
        std::uint32_t first = 0, count = 0;
        bool operator==(dag_range const&) const = default;
    };
    struct dag_sphere {
        float x = 0, y = 0, z = 0, radius = 0;
        bool operator==(dag_sphere const&) const = default;
    };
    struct dag_cluster {
        meshlet record;
        std::uint32_t producer = dag_none, consumer = dag_none;
        bool operator==(dag_cluster const& b) const {
            auto key = [](dag_cluster const& c) {
                auto const& r = c.record;
                return std::tuple(r.first_index, r.index_count, r.base_vertex, r.page_id, r.center_x, r.center_y, r.center_z,
                                  r.radius, r.axis_x, r.axis_y, r.axis_z, r.cone_cos, c.producer, c.consumer);
            };
            return key(*this) == key(b);
        }
    };
    struct dag_group {
        dag_range fine, coarse;
        dag_sphere lod;
        float error = 0;
        bool operator==(dag_group const&) const = default;
    };
    enum class dag_error {
        invalid_cluster,
        invalid_range,
        invalid_hierarchy,
        invalid_error,
        invalid_lod0_coverage,
        capacity,
    };
    class dag_asset {
        utility::vessel::vector<dag_cluster> cluster_list;
        utility::vessel::vector<dag_group> group_list;
        utility::vessel::vector<std::uint32_t> reference_list, leaf_list, root_list;
        utility::vessel::vector<meshlet> lod0_meshes;
        std::uint32_t lod0_index_total = 0, selected_binding = 0;
        dag_asset() = default;

    public:
        dag_asset(dag_asset const&) = delete ("dag_asset is non-copyable: pass it by reference or construct a new instance");
        dag_asset& operator=(dag_asset const&) = delete ("dag_asset is non-copyable: modify the existing instance instead");
        dag_asset(dag_asset&&) = default;
        dag_asset& operator=(dag_asset&&) = default;
        std::span<dag_cluster const> clusters() const noexcept {
            return cluster_list;
        }
        std::span<dag_group const> groups() const noexcept {
            return group_list;
        }
        std::span<std::uint32_t const> references() const noexcept {
            return reference_list;
        }
        std::span<std::uint32_t const> leaves() const noexcept {
            return leaf_list;
        }
        std::span<std::uint32_t const> roots() const noexcept {
            return root_list;
        }
        std::span<meshlet const> lod0_clusters() const noexcept {
            return lod0_meshes;
        }
        std::uint32_t lod0_index_count() const noexcept {
            return lod0_index_total;
        }
        std::uint32_t cluster_count() const noexcept {
            return static_cast<std::uint32_t>(cluster_list.size());
        }
        std::uint32_t maximum_selected_bound() const noexcept {
            return selected_binding;
        }
        static std::expected<dag_asset, dag_error>
        make(std::span<dag_cluster const> clusters, std::span<dag_group const> groups,
             std::span<std::uint32_t const> references, std::span<std::uint32_t const> leaves,
             std::span<std::uint32_t const> roots, std::uint32_t lod0_index_count, std::uint32_t total_index_count = dag_none) {
            if (clusters.size() >= dag_none || groups.size() >= dag_none ||
                references.size() > std::numeric_limits<std::uint32_t>::max() ||
                leaves.size() > std::numeric_limits<std::uint32_t>::max() ||
                roots.size() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(dag_error::capacity);
            }
            if (clusters.empty() || leaves.empty() || roots.empty()) {
                return std::unexpected(dag_error::invalid_hierarchy);
            }
            if (!lod0_index_count || lod0_index_count % 3) {
                return std::unexpected(dag_error::invalid_lod0_coverage);
            }
            auto valid_sphere = [](dag_sphere s) {
                return std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z) && std::isfinite(s.radius) &&
                       s.radius >= 0;
            };
            auto distance = [](dag_sphere a, dag_sphere b) {
                return std::hypot(double(a.x) - b.x, double(a.y) - b.y, double(a.z) - b.z);
            };
            auto geometry = [](dag_cluster const& c) {
                auto const& r = c.record;
                return dag_sphere{r.center_x, r.center_y, r.center_z, r.radius};
            };
            std::uint64_t end = 0;
            for (auto const& c : clusters) {
                auto const& r = c.record;
                auto finish = std::uint64_t(r.first_index) + r.index_count;
                if (finish > std::numeric_limits<std::uint32_t>::max()) {
                    return std::unexpected(dag_error::capacity);
                }
                if (!r.index_count || r.index_count % 3 || r.index_count > meshlet_max_indices || r.base_vertex || r.page_id ||
                    !valid_sphere(geometry(c)) || !std::isfinite(r.axis_x) || !std::isfinite(r.axis_y) ||
                    !std::isfinite(r.axis_z) || !std::isfinite(r.cone_cos) || r.cone_cos < -1 || r.cone_cos > 1 ||
                    (total_index_count != dag_none && finish > total_index_count)) {
                    return std::unexpected(dag_error::invalid_cluster);
                }
                if ((c.producer != dag_none && c.producer >= groups.size()) ||
                    (c.consumer != dag_none && c.consumer >= groups.size()) ||
                    (c.producer != dag_none && c.consumer != dag_none && c.producer >= c.consumer)) {
                    return std::unexpected(dag_error::invalid_hierarchy);
                }
                if (c.producer != dag_none && r.first_index < lod0_index_count) {
                    return std::unexpected(dag_error::invalid_lod0_coverage);
                }
                end = std::max(end, finish);
            }
            if (lod0_index_count > end || (total_index_count != dag_none && lod0_index_count > total_index_count)) {
                return std::unexpected(dag_error::invalid_lod0_coverage);
            }
            for (auto id : references) {
                if (id >= clusters.size()) {
                    return std::unexpected(dag_error::invalid_range);
                }
            }
            utility::vessel::vector<std::uint32_t> producer(clusters.size(), dag_none), consumer(clusters.size(), dag_none);
            auto in_range = [&](dag_range r) { return r.first <= references.size() && r.count <= references.size() - r.first; };
            for (std::uint32_t id = 0; id < groups.size(); ++id) {
                auto const& g = groups[id];
                if (!g.fine.count || !g.coarse.count || !in_range(g.fine) || !in_range(g.coarse)) {
                    return std::unexpected(dag_error::invalid_range);
                }
                if (!valid_sphere(g.lod)) {
                    return std::unexpected(dag_error::invalid_cluster);
                }
                if (!std::isfinite(g.error) || g.error < 0) {
                    return std::unexpected(dag_error::invalid_error);
                }
                std::uint64_t fine_indices = 0, coarse_indices = 0;
                for (auto c : references.subspan(g.fine.first, g.fine.count)) {
                    if (consumer[c] != dag_none || clusters[c].consumer != id) {
                        return std::unexpected(dag_error::invalid_hierarchy);
                    }
                    auto dependency = clusters[c].producer;
                    if (dependency != dag_none) {
                        if (dependency >= id) {
                            return std::unexpected(dag_error::invalid_hierarchy);
                        }
                        auto const& previous = groups[dependency];
                        if (previous.error > g.error) {
                            return std::unexpected(dag_error::invalid_error);
                        }
                        if (distance(g.lod, previous.lod) + double(previous.lod.radius) > double(g.lod.radius)) {
                            return std::unexpected(dag_error::invalid_cluster);
                        }
                    }
                    // Cluster and LOD bounds independently enclose actual vertices.
                    // Neither containment of the cluster sphere nor its center is
                    // implied by that contract; full geometry checks stay offline.
                    consumer[c] = id;
                    fine_indices += clusters[c].record.index_count;
                }
                for (auto c : references.subspan(g.coarse.first, g.coarse.count)) {
                    if (producer[c] != dag_none || clusters[c].producer != id || consumer[c] == id) {
                        return std::unexpected(dag_error::invalid_hierarchy);
                    }
                    producer[c] = id;
                    coarse_indices += clusters[c].record.index_count;
                }
                if (coarse_indices >= fine_indices) {
                    return std::unexpected(dag_error::invalid_hierarchy);
                }
            }
            for (std::size_t i = 0; i < clusters.size(); ++i) {
                if (producer[i] != clusters[i].producer || consumer[i] != clusters[i].consumer) {
                    return std::unexpected(dag_error::invalid_hierarchy);
                }
            }
            auto exact_set = [&](std::span<std::uint32_t const> ids, bool leaf) {
                utility::vessel::vector<bool> seen(clusters.size(), false);
                for (auto id : ids) {
                    if (id >= clusters.size() || seen[id] || (leaf ? producer[id] : consumer[id]) != dag_none) {
                        return false;
                    }
                    seen[id] = true;
                }
                for (std::size_t i = 0; i < seen.size(); ++i) {
                    if (seen[i] != ((leaf ? producer[i] : consumer[i]) == dag_none)) {
                        return false;
                    }
                }
                return true;
            };
            if (!exact_set(leaves, true) || !exact_set(roots, false)) {
                return std::unexpected(dag_error::invalid_hierarchy);
            }
            utility::vessel::vector<meshlet> lod0;
            lod0.reserve(leaves.size());
            for (auto id : leaves) {
                lod0.push_back(clusters[id].record);
            }
            std::sort(lod0.begin(), lod0.end(), [](auto const& a, auto const& b) { return a.first_index < b.first_index; });
            std::uint64_t cursor = 0;
            for (auto const& c : lod0) {
                if (c.first_index != cursor) {
                    return std::unexpected(dag_error::invalid_lod0_coverage);
                }
                cursor += c.index_count;
            }
            if (cursor != lod0_index_count) {
                return std::unexpected(dag_error::invalid_lod0_coverage);
            }
            dag_asset result;
            result.cluster_list.assign(clusters.begin(), clusters.end());
            result.group_list.assign(groups.begin(), groups.end());
            result.reference_list.assign(references.begin(), references.end());
            result.leaf_list.assign(leaves.begin(), leaves.end());
            result.root_list.assign(roots.begin(), roots.end());
            result.lod0_meshes = std::move(lod0);
            result.lod0_index_total = lod0_index_count;
            // A complete cut keeps, per group, either its coarse clusters or the refined cut of every
            // fine dependency, and the closure makes coarsening downward closed. Import only requires a
            // group's coarse triangles to be fewer than its fine range's, so a legal hierarchy can
            // select more clusters than it has LOD0 leaves or LOD0 triangles: the bound therefore has
            // to be computed bottom-up over the group DAG instead of from the LOD0 size. A leaf child
            // contributes one cluster; a child with a producer contributes at most its producer's
            // bound, which is already final because producers have lower group IDs. Sharing one
            // producer between several parents counts its subtree once per parent: that over-estimate
            // stays a valid upper bound and is clamped to the cluster table size.
            utility::vessel::vector<std::uint64_t> bound(groups.size(), 0);
            for (std::uint32_t id = 0; id < groups.size(); ++id) {
                auto const& g = groups[id];
                std::uint64_t refined = 0;
                for (auto c : references.subspan(g.fine.first, g.fine.count)) {
                    auto dependency = clusters[c].producer;
                    refined =
                        std::min<std::uint64_t>(clusters.size(), refined + (dependency == dag_none ? 1 : bound[dependency]));
                }
                bound[id] = std::min<std::uint64_t>(clusters.size(), std::max<std::uint64_t>(g.coarse.count, refined));
            }
            std::uint64_t selected = 0;
            for (auto id : roots) {
                auto dependency = clusters[id].producer;
                selected =
                    std::min<std::uint64_t>(clusters.size(), selected + (dependency == dag_none ? 1 : bound[dependency]));
            }
            result.selected_binding = static_cast<std::uint32_t>(selected);
            return result;
        }
    };
} // namespace deren::engine::subtilis
