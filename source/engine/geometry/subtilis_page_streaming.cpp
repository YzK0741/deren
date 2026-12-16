module;

module deren.engine.subtilis.page_streaming;
import deren.vstd;
import deren.asset.subtilis.types;
import deren.engine.subtilis.residency;

namespace deren::engine::subtilis {
    std::expected<page_arena_layout, residency_error> page_arena_layout::create(std::span<page_entry const> pages,
                                                                                std::uint32_t alignment) {
        if (alignment == 0u || (alignment & (alignment - 1u)) != 0u) {
            return std::unexpected(residency_error::invalid_page_table);
        }
        page_arena_layout layout;
        layout.layout_alignment = alignment;
        layout.offsets.reserve(pages.size());
        std::uint64_t cursor = 0;
        for (auto const& page : pages) {
            if (page.count == 0u || page.bytes == 0u || page.bytes > deren::asset::subtilis::page_bytes) {
                return std::unexpected(residency_error::invalid_page_table);
            }
            auto const mask = static_cast<std::uint64_t>(alignment) - 1u;
            auto const aligned = (cursor + mask) & ~mask;
            if (aligned > std::numeric_limits<std::uint32_t>::max() ||
                static_cast<std::uint64_t>(page.bytes) > std::numeric_limits<std::uint32_t>::max() - aligned) {
                return std::unexpected(residency_error::capacity);
            }
            layout.offsets.push_back(static_cast<std::uint32_t>(aligned));
            cursor = aligned + page.bytes;
        }
        layout.layout_bytes = cursor;
        return layout;
    }

    std::expected<page_arena_payload, residency_error>
    pack_page_arena(std::span<page_entry const> pages, std::span<page_section_view const> sections, std::uint32_t alignment) {
        if (sections.size() != 6u) {
            return std::unexpected(residency_error::invalid_page_table);
        }
        auto layout = page_arena_layout::create(pages, alignment);
        if (!layout) {
            return std::unexpected(layout.error());
        }
        auto const arena_bytes = layout->bytes();
        page_arena_payload payload{std::move(*layout), utility::vessel::vector<std::byte>(arena_bytes, std::byte{0})};
        for (std::size_t i = 0; i < pages.size(); ++i) {
            auto const& page = pages[i];
            if (page.section == 0u || page.section > 6u) {
                return std::unexpected(residency_error::invalid_page_table);
            }
            auto const& section = sections[page.section - 1u];
            auto const stride = section.stride;
            auto const elements = stride == 0u ? 0u : section.bytes.size() / stride;
            if (stride == 0u || static_cast<std::uint64_t>(page.count) * stride != page.bytes ||
                page.bytes > deren::asset::subtilis::page_bytes || page.first > elements ||
                page.count > elements - page.first) {
                return std::unexpected(residency_error::invalid_page_table);
            }
            auto const offset = payload.layout.page_offset(static_cast<std::uint32_t>(i));
            if (!offset) {
                return std::unexpected(residency_error::invalid_page_table);
            }
            std::memcpy(payload.bytes.data() + *offset, section.bytes.data() + static_cast<std::size_t>(page.first) * stride,
                        page.bytes);
        }
        return payload;
    }

    std::expected<utility::vessel::vector<gpu_page_table_entry>, residency_error>
    make_gpu_page_table(std::span<page_entry const> pages, page_arena_layout const& layout, page_manager const& manager) {
        if (layout.page_count() != pages.size() || manager.pages().size() != pages.size()) {
            return std::unexpected(residency_error::invalid_page_table);
        }
        utility::vessel::vector<gpu_page_table_entry> table;
        table.reserve(pages.size());
        for (std::uint32_t i = 0; i < pages.size(); ++i) {
            auto offset = layout.page_offset(i);
            if (!offset) {
                return std::unexpected(residency_error::invalid_page_table);
            }
            auto const& page = pages[i];
            table.push_back({
                .page = i,
                .section = page.section,
                .first = page.first,
                .count = page.count,
                .offset = *offset,
                .bytes = page.bytes,
                .state = static_cast<std::uint32_t>(manager.resident(i) ? gpu_page_state::resident : gpu_page_state::absent),
                .flags = page.flags,
            });
        }
        return table;
    }

    page_request_buffer::page_request_buffer(std::uint32_t capacity)
        : request_capacity(capacity)
        , storage(sizeof(gpu_page_request_header) + static_cast<std::size_t>(capacity) * sizeof(gpu_page_request),
                  std::byte{0}) {
        clear();
    }

    gpu_page_request_header page_request_buffer::header() const noexcept {
        gpu_page_request_header result{};
        std::memcpy(&result, storage.data(), sizeof(result));
        return result;
    }

    std::optional<gpu_page_request> page_request_buffer::request(std::uint32_t index) const noexcept {
        auto const state = header();
        if (index >= state.count || index >= request_capacity) {
            return std::nullopt;
        }
        gpu_page_request result{};
        std::memcpy(&result,
                    storage.data() + sizeof(gpu_page_request_header) + static_cast<std::size_t>(index) * sizeof(result),
                    sizeof(result));
        return result;
    }

    bool page_request_buffer::push(gpu_page_request const& request) noexcept { // NOLINT
        auto state = header();
        if (state.count >= request_capacity) {
            state.overflow = 1;
            std::memcpy(storage.data(), &state, sizeof(state));
            return false;
        }
        std::memcpy(storage.data() + sizeof(gpu_page_request_header) + static_cast<std::size_t>(state.count) * sizeof(request),
                    &request, sizeof(request));
        ++state.count;
        std::memcpy(storage.data(), &state, sizeof(state));
        return true;
    }

    void page_request_buffer::clear(std::uint32_t frame) noexcept {
        gpu_page_request_header const state{.count = 0, .capacity = request_capacity, .overflow = 0, .frame = frame};
        std::memcpy(storage.data(), &state, sizeof(state));
    }

    page_streamer::page_streamer(page_manager manager, std::uint32_t capacity)
        : stream_manager(std::move(manager))
        , request_capacity(capacity) {
        queue.reserve(capacity);
    }

    std::expected<std::uint64_t, residency_error> page_streamer::request(std::uint32_t page, std::uint32_t priority,
                                                                         std::uint32_t item, std::uint32_t frame) {
        if (page >= stream_manager.pages().size()) {
            return std::unexpected(residency_error::invalid_page);
        }
        ++page_stats.requests;
        if (active_page && active_page->page == page) {
            ++page_stats.coalesced;
            return active_page->id;
        }
        for (auto const& queued : queue) {
            if (queued.page == page) {
                ++page_stats.coalesced;
                return queued.id;
            }
        }
        if (queue.size() >= request_capacity) {
            return std::unexpected(residency_error::capacity);
        }
        auto const id = next_identifier++;
        queue.push_back({.id = id, .page = page, .priority = priority, .item = item, .frame = frame});
        return id;
    }

    std::expected<std::optional<page_transfer>, residency_error> page_streamer::begin() {
        if (active_page) {
            return std::optional<page_transfer>{};
        }
        if (queue.empty()) {
            return std::optional<page_transfer>{};
        }
        auto const request = queue.front();
        queue.erase(queue.begin());
        auto planned = stream_manager.plan_request(request.page);
        if (!planned) {
            ++page_stats.failures;
            return std::unexpected(planned.error());
        }
        active_page = request;
        current_plan = std::move(*planned);
        ++page_stats.starts;
        return std::optional<page_transfer>{page_transfer{
            .id = request.id,
            .page = request.page,
            .bytes = stream_manager.pages()[request.page].bytes,
        }};
    }

    std::expected<void, residency_error> page_streamer::complete() {
        if (!active_page || !current_plan) {
            return std::unexpected(residency_error::invalid_page);
        }
        auto applied = stream_manager.apply(std::move(*current_plan));
        current_plan.reset();
        active_page.reset();
        if (!applied) {
            ++page_stats.failures;
            return applied;
        }
        ++page_stats.completions;
        return {};
    }

    bool page_streamer::pending(std::uint32_t page) const noexcept {
        if (active_page && active_page->page == page) {
            return true;
        }
        return std::ranges::any_of(queue, [page](auto const& queued) { return queued.page == page; });
    }

    streaming_stats page_streamer::stats() const noexcept {
        auto result = page_stats;
        result.queued = static_cast<std::uint32_t>(queue.size());
        return result;
    }
} // namespace deren::engine::subtilis
