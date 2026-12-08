// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::sort_records: the order the game's sort leaves the render queue
// in, equal keys included. The expected orders are the ones the game gives.
#include <wh/math/rand_generator.hh>
#include <wh/renderer/resolve/sort_records.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <vector>

using wh::renderer::SortKey;

namespace {

std::vector<std::size_t> sorted_order(const std::vector<std::int32_t>& values) {
    std::vector<SortKey> keys(values.size());
    std::ranges::transform(values, keys.begin(), [](std::int32_t value) { return SortKey{value}; });
    std::vector<std::size_t> order(keys.size());
    std::ranges::iota(order, std::size_t{0});
    wh::renderer::sort_records(order, keys);
    return order;
}

std::vector<std::int32_t> keys_in(const std::vector<std::size_t>& order, const std::vector<std::int32_t>& values) {
    std::vector<std::int32_t> result(order.size());
    std::ranges::transform(order, result.begin(), [&](std::size_t index) { return values[index]; });
    return result;
}

}  // namespace

TEST_CASE("fewer than two elements stay as they are", "[sort records]") {
    CHECK(sorted_order({}).empty());
    CHECK(sorted_order({7}) == std::vector<std::size_t>{0});
}

TEST_CASE("a short run with equal keys comes out in shortsort's order", "[sort records]") {
    // Selection of the first largest, moved to the end each time.
    CHECK(sorted_order({1, 1, 1}) == std::vector<std::size_t>{1, 2, 0});
    CHECK(sorted_order({2, 1}) == std::vector<std::size_t>{1, 0});
    CHECK(sorted_order({1, 2}) == std::vector<std::size_t>{0, 1});
}

TEST_CASE("partitioning keeps WA.exe's order of equal keys", "[sort records]") {
    CHECK(sorted_order({0, 0, 0, 0, 0, 0, 0, 0, 0}) == std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8});
    CHECK(sorted_order({3, 1, 2, 1, 3, 1, 2, 2, 1, 3, 1, 2}) ==
          std::vector<std::size_t>{10, 1, 5, 3, 8, 11, 7, 6, 2, 4, 0, 9});
}

TEST_CASE("random keys with many ties come out sorted", "[sort records]") {
    wh::math::RandGenerator random(9);
    constexpr std::int32_t DISTINCT_KEYS = 7;
    constexpr std::int32_t LONGEST = 301;

    for (int round = 0; round < 200; ++round) {
        std::vector<std::int32_t> values(static_cast<std::size_t>(random.next() % LONGEST));
        std::ranges::generate(values, [&] { return random.next() % DISTINCT_KEYS; });
        const std::vector<std::int32_t> sorted = keys_in(sorted_order(values), values);
        std::ranges::sort(values);
        CHECK(sorted == values);
    }
}

TEST_CASE("already sorted and reversed inputs sort", "[sort records]") {
    std::vector<std::int32_t> ascending(1000);
    std::ranges::iota(ascending, 0);
    const std::vector<std::int32_t> descending(ascending.rbegin(), ascending.rend());
    CHECK(keys_in(sorted_order(ascending), ascending) == ascending);
    CHECK(keys_in(sorted_order(descending), descending) == ascending);
}
