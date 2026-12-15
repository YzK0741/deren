#include "vk_test.h"

#include <limits>

import deren.vstd;
import deren.app.animation_buffers;

using deren::app::animation_buffers;

int main() {
    animation_buffers pool{16, 12};
    auto const start = pool.provisional_base();
    CHECK(start.skin == 4 && start.morph == 0);
    CHECK(!pool.allocate(0, 1));
    CHECK(!pool.allocate(1, std::numeric_limits<std::size_t>::max()));
    CHECK(pool.provisional_base() == start);

    auto const a = pool.allocate(4, 2).value();
    auto const b = pool.allocate(4, 4).value();
    pool.release(a);
    // The recycled morph range is too small. Both new ranges must come from the tail.
    auto const tail = pool.provisional_base();
    auto const c = pool.allocate(4, 6).value();
    CHECK(c.base == tail);
    auto const full = pool.provisional_base();
    CHECK(full.skin == 16 && full.morph == 12);
    CHECK(!pool.allocate(4, 3));
    CHECK(!pool.allocate(std::numeric_limits<std::uint32_t>::max(), 0));
    auto const reused = pool.allocate(4, 2).value();
    CHECK(reused.base == a.base);
    CHECK(pool.provisional_base() == full);

    pool.release(reused);
    pool.release(c);
    pool.release(b);
    CHECK(pool.allocate(2, 0).value().base == start);
    auto const rest = pool.allocate(10, 12).value();
    CHECK(rest.base.skin == 6 && rest.base.morph == 0);
    CHECK(!pool.allocate(1, 0));
    pool.release(rest);
    pool.reset();
    CHECK(pool.provisional_base() == start);
    CHECK(pool.allocate(12, 12).value().base == start);
    CHECK(!pool.allocate(1, 1));
    // Nonadjacent holes cannot be combined across a live placement.
    pool.reset();
    auto const left = pool.allocate(3, 3).value();
    auto const middle = pool.allocate(4, 4).value();
    auto const right = pool.allocate(5, 5).value();
    pool.release(right);
    pool.release(left);
    CHECK(!pool.allocate(6, 6));
    CHECK(pool.allocate(3, 3).value().base == left.base);
    CHECK(pool.allocate(5, 5).value().base == right.base);
    pool.release(middle);
    CHECK(pool.allocate(4, 4).value().base == middle.base);
    return deren::vk_test::finish("test_animation_buffers");
}
