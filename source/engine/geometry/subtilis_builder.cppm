module;

export module deren.engine.subtilis.builder;
export import deren.vstd;
import deren.engine.meshlet;
import deren.engine.subtilis.asset;
import deren.engine.subtilis.dag_import;
import deren.asset.subtilis.types;
import deren.utility.shared;

export namespace deren::engine::subtilis {
    struct build_input {
        meshlet_build_input geometry;
        std::uint32_t normal_offset = 12, uv_offset = 24;
    };
    struct build_options {
        std::uint32_t group_size = 8, max_depth = 16;
        float target_ratio = .5f, max_error = .01f, normal_weight = .1f, uv_weight = .01f;
        std::uint64_t max_output_bytes = 256ull * 1024 * 1024;
    };
    enum class build_error {
        invalid_input,
        invalid_options,
        capacity,
        invalid_geometry,
    };
    struct build_statistics {
        std::uint32_t nodes = 0, roots = 0, clusters = 0, depth = 0;
        std::uint64_t lod0_triangles = 0, coarse_triangles = 0, payload_bytes = 0, source_hash = 0;
        std::uint32_t rejected_topology = 0, rejected_reduction = 0, rejected_budget = 0;
        std::uint32_t schema_version = 1;
        std::uint32_t normal_offset = 12, uv_offset = 24;
        deren::utility::vessel::vector<std::uint64_t> level_triangles;
    };
    inline constexpr std::string_view builder_dependency_revision = "9e1f07b159d3cb777f1c67ed31fc11fd117986f4";
    /// One immutable source/payload/hierarchy generation. Not a disk format or GPU ABI.
    class built_geometry {
    public:
        built_geometry(built_geometry const&) =
            delete ("built_geometry is non-copyable: pass it by reference or construct a new instance");
        built_geometry&
        operator=(built_geometry const&) = delete ("built_geometry is non-copyable: modify the existing instance instead");
        built_geometry(built_geometry&& other) noexcept
            : vertex_list(std::move(other.vertex_list))
            , vertex_indices(std::move(other.vertex_indices))
            , hierarchy_data(std::move(other.hierarchy_data))
            , option_values(other.option_values)
            , output_statistics(std::exchange(other.output_statistics, {}))
            , element_stride(std::exchange(other.element_stride, 0))
            , vertex_total(std::exchange(other.vertex_total, 0))
            , lod0_total(std::exchange(other.lod0_total, 0)) {
            imported = std::move(other.imported);
            built_dag = std::move(other.built_dag);
        }
        built_geometry& operator=(built_geometry&& other) noexcept {
            if (this != &other) {
                vertex_list = std::move(other.vertex_list);
                vertex_indices = std::move(other.vertex_indices);
                hierarchy_data = std::move(other.hierarchy_data);
                option_values = other.option_values;
                output_statistics = std::exchange(other.output_statistics, {});
                element_stride = std::exchange(other.element_stride, 0);
                vertex_total = std::exchange(other.vertex_total, 0);
                lod0_total = std::exchange(other.lod0_total, 0);
                imported = std::move(other.imported);
                built_dag = std::move(other.built_dag);
            }
            return *this;
        }
        [[nodiscard]] std::span<std::uint8_t const> vertices() const noexcept {
            return imported ? imported->vertices() : std::span<std::uint8_t const>(vertex_list);
        }
        [[nodiscard]] std::span<std::uint32_t const> indices() const noexcept {
            return imported ? imported->indices() : std::span<std::uint32_t const>(vertex_indices);
        }
        [[nodiscard]] asset const& hierarchy() const noexcept {
            return hierarchy_data;
        }
        [[nodiscard]] build_options const& options() const noexcept {
            return option_values;
        }
        [[nodiscard]] build_statistics const& statistics() const noexcept {
            return output_statistics;
        }
        [[nodiscard]] std::uint32_t vertex_stride() const noexcept {
            return element_stride;
        }
        [[nodiscard]] std::uint32_t vertex_count() const noexcept {
            return vertex_total;
        }
        [[nodiscard]] std::uint32_t lod0_index_count() const noexcept {
            return lod0_total;
        }
        [[nodiscard]] std::span<meshlet const> lod0_clusters() const noexcept {
            if (imported) {
                return imported->lod0_clusters();
            }
            return hierarchy_data.clusters().first(hierarchy_data.lod0_count());
        }
        [[nodiscard]] dag_asset const* hierarchy_dag() const noexcept {
            if (imported) {
                return &imported->hierarchy();
            }
            return built_dag ? &*built_dag : nullptr;
        }
        [[nodiscard]] bool imported_payload() const noexcept {
            return static_cast<bool>(imported);
        }
        /// Empty for a locally built LOD0 mesh; an imported version-1.1 payload supplies the complete
        /// page cover and the dependency table the residency manager validates.
        [[nodiscard]] std::span<deren::asset::subtilis::page_entry const> pages() const noexcept {
            return imported ? imported->pages() : std::span<deren::asset::subtilis::page_entry const>{};
        }
        [[nodiscard]] std::span<std::uint32_t const> page_dependencies() const noexcept {
            return imported ? imported->page_dependencies() : std::span<std::uint32_t const>{};
        }
        static std::expected<built_geometry, build_error> adopt_imported(std::shared_ptr<imported_asset const> source) {
            if (!source || source->vertices().empty() || source->indices().empty()) {
                return std::unexpected(build_error::invalid_input);
            }
            auto empty = asset::make({});
            if (!empty) {
                return std::unexpected(build_error::invalid_geometry);
            }
            build_statistics stats;
            stats.nodes = static_cast<std::uint32_t>(source->hierarchy().groups().size());
            stats.roots = static_cast<std::uint32_t>(source->hierarchy().roots().size());
            stats.clusters = source->hierarchy().cluster_count();
            stats.lod0_triangles = source->lod0_index_count() / 3;
            for (auto id : source->hierarchy().roots()) {
                stats.coarse_triangles += source->hierarchy().clusters()[id].record.index_count / 3;
            }
            stats.payload_bytes = source->vertices().size() + source->indices().size_bytes();
            // clang-tidy 23 misidentifies the separator after an empty braced argument as a trailing comma.
            built_geometry out({}, {}, std::move(*empty), {}, std::move(stats), source->vertex_stride(), source->vertex_count(),
                               source->lod0_index_count()); // NOLINT(readability-trailing-comma)
            out.imported = std::move(source);
            return out;
        }

    private:
        friend std::expected<built_geometry, build_error> build(build_input const&, build_options const&);
        built_geometry(deren::utility::vessel::vector<std::uint8_t>&& vertices,
                       deren::utility::vessel::vector<std::uint32_t>&& indices, asset&& hierarchy, build_options const& options,
                       build_statistics&& statistics, std::uint32_t stride, std::uint32_t vertex_count,
                       std::uint32_t lod0_count)
            : vertex_list(std::move(vertices))
            , vertex_indices(std::move(indices))
            , hierarchy_data(std::move(hierarchy))
            , option_values(options)
            , output_statistics(std::move(statistics))
            , element_stride(stride)
            , vertex_total(vertex_count)
            , lod0_total(lod0_count) {
        }
        deren::utility::vessel::vector<std::uint8_t> vertex_list;
        deren::utility::vessel::vector<std::uint32_t> vertex_indices;
        asset hierarchy_data;
        build_options option_values;
        build_statistics output_statistics;
        std::uint32_t element_stride, vertex_total, lod0_total;
        std::shared_ptr<imported_asset const> imported;
        std::optional<dag_asset> built_dag;
    };
    /// @brief build a hierarchical cluster LOD from LOD0 geometry and options.
    /// @details The feature overview, the measured numbers and the document index are in @ref md_docs_2subtilis.
    [[nodiscard]] std::expected<built_geometry, build_error> build(build_input const& input, build_options const& options = {});
} // namespace deren::engine::subtilis

// Private implementation declarations of this module, shared with its implementation units.
namespace deren::engine::subtilis::builder_detail {
    template <class T> using vector = deren::utility::vessel::vector<T>;
    struct source {
        vector<std::uint8_t> vertices;
        vector<std::uint32_t> indices;
        vector<std::array<float, 3>> positions;
        vector<std::array<float, 5>> attributes;
        std::array<double, 3> origin{};
        double scale = 0;
    };
    struct topology {
        vector<std::uint32_t> class_of;
        vector<std::uint8_t> seams, unsafe_triangles;
    };
    struct region {
        vector<std::array<std::uint32_t, 2>> boundary, class_components;
        vector<std::uint32_t> boundary_classes, components;
        bool valid = false;
    };
    topology analyze_topology(source const&);
    region source_region(source const&, topology const&, std::span<std::uint32_t const> triangle_ids);
    bool preserves_region(source const&, topology const&, region const&, std::span<std::uint32_t const> indices);
    struct logical_node {
        vector<std::uint32_t> children, indices, source_triangles;
        vector<meshlet> records;
        float error = 0;
        std::uint32_t depth = 0;
        std::uint32_t lod0_first = 0;
    };
    void initialize_meshoptimizer();
    std::expected<meshlet, build_error> make_record(source const&, std::span<std::uint32_t const>, std::uint32_t first);
    std::expected<void, build_error> simplify(source const&, vector<logical_node>&, vector<std::uint32_t>&, build_statistics&,
                                              build_options const&);
} // namespace deren::engine::subtilis::builder_detail
