export module deren.app.animation_buffers;

export import deren.vstd;

namespace deren::app {
    // The frame thread owns this allocator. Each placement takes both ranges together.
    export class animation_buffers {
    public:
        struct offsets {
            std::uint32_t skin = 4; // Blocks 0-3 hold the shared identity matrix.
            std::uint32_t morph = 0;
            bool operator==(offsets const&) const = default;
        };
        struct slice {
            offsets base;
            std::uint32_t skin_blocks;
            std::uint32_t morph_floats;
        };

        animation_buffers(std::uint32_t skin_capacity, std::uint32_t morph_capacity)
            : capacity{skin_capacity, morph_capacity} {
        }

        [[nodiscard]] offsets provisional_base() const noexcept {
            return next;
        }

        [[nodiscard]] std::optional<slice> allocate(std::uint32_t blocks, std::size_t floats) {
            if (blocks == 0 || floats > capacity.morph) {
                return std::nullopt;
            }
            auto const count = static_cast<std::uint32_t>(floats);
            offsets recycled{};
            if (take_free_span(free_skin, blocks, recycled.skin)) {
                if (take_free_span(free_morph, count, recycled.morph)) {
                    return slice{recycled, blocks, count};
                }
                // Never mix a recycled skin range with a fresh morph range.
                return_span(free_skin, recycled.skin, blocks);
            }
            if (next.skin > capacity.skin || blocks > capacity.skin - next.skin || count > capacity.morph - next.morph) {
                return std::nullopt;
            }
            slice const result{next, blocks, count};
            next.skin += blocks;
            next.morph += count;
            return result;
        }

        void release(slice const& allocation) {
            return_span(free_skin, allocation.base.skin, allocation.skin_blocks);
            return_span(free_morph, allocation.base.morph, allocation.morph_floats);
        }

        void reset() {
            next = {};
            free_skin.clear();
            free_morph.clear();
        }

    private:
        offsets const capacity;
        offsets next{};
        struct buffer_span {
            std::uint32_t base;
            std::uint32_t count;
        };
        std::vector<buffer_span> free_skin;
        std::vector<buffer_span> free_morph;

        /** Takes @p count units from a returned span, if one is large enough. A zero-sized request
         *  (an asset with no skin or no morphs) needs no buffer at all and always succeeds. */
        static bool take_free_span(std::vector<buffer_span>& free, std::uint32_t const count, std::uint32_t& base) {
            if (count == 0) {
                base = 0;
                return true;
            }
            for (auto it = free.begin(); it != free.end(); ++it) {
                if (it->count < count) {
                    continue;
                }
                base = it->base;
                it->base += count;
                it->count -= count;
                if (it->count == 0) {
                    free.erase(it);
                }
                return true;
            }
            return false;
        }

        /** Returns the units a dropped player owned and merges them with their neighbours. */
        static void return_span(std::vector<buffer_span>& free, std::uint32_t const base, std::uint32_t const count) {
            if (count == 0) {
                return;
            }
            auto const at =
                std::lower_bound(free.begin(), free.end(), base,
                                 [](buffer_span const& span, std::uint32_t const value) { return span.base < value; });
            auto it = free.insert(at, buffer_span{base, count});
            if (it != free.begin()) {
                auto const previous = std::prev(it);
                if (previous->base + previous->count == it->base) {
                    previous->count += it->count;
                    it = free.erase(it);
                    it = previous;
                }
            }
            auto const next = std::next(it);
            if (next != free.end() && it->base + it->count == next->base) {
                it->count += next->count;
                free.erase(next);
            }
        }
    };
} // namespace deren::app
