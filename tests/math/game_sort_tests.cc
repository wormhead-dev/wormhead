// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math::game_sort: the order the game's sort leaves a list in, equal
// elements included. The expected orders are the ones the game gives.
#include <wh/math/game_sort.hh>
#include <wh/math/rand_generator.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using wh::math::game_sort;

namespace {

// An element that remembers where it started.
struct Tagged {
    std::int32_t key = 0;
    std::size_t start = 0;
};

std::int32_t by_key(const Tagged& a, const Tagged& b) { return a.key - b.key; }

std::vector<std::size_t> sorted_order(const std::vector<std::int32_t>& keys) {
    std::vector<Tagged> items(keys.size());

    for (std::size_t index = 0; index < keys.size(); ++index) {
        items[index] = Tagged{.key = keys[index], .start = index};
    }

    game_sort(std::span<Tagged>(items), by_key);
    std::vector<std::size_t> order(items.size());
    std::ranges::transform(items, order.begin(), &Tagged::start);
    return order;
}

}  // namespace

TEST_CASE("the game's sort leaves fewer than two elements as they are", "[game sort]") {
    CHECK(sorted_order({}).empty());
    CHECK(sorted_order({7}) == std::vector<std::size_t>{0});
}

TEST_CASE("the game's sort moves the first of equal largest elements in a short run", "[game sort]") {
    CHECK(sorted_order({1, 1, 1}) == std::vector<std::size_t>{1, 2, 0});
    CHECK(sorted_order({2, 1}) == std::vector<std::size_t>{1, 0});
    CHECK(sorted_order({1, 2}) == std::vector<std::size_t>{0, 1});
}

TEST_CASE("the game's sort partitions equal elements into its own order", "[game sort]") {
    CHECK(sorted_order({0, 0, 0, 0, 0, 0, 0, 0, 0}) == std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8});
    CHECK(sorted_order({3, 1, 2, 1, 3, 1, 2, 2, 1, 3, 1, 2}) ==
          std::vector<std::size_t>{10, 1, 5, 3, 8, 11, 7, 6, 2, 4, 0, 9});
}

TEST_CASE("the game's sort sorts random keys with many ties", "[game sort]") {
    wh::math::RandGenerator random(9);
    constexpr std::int32_t DISTINCT_KEYS = 7;
    constexpr std::int32_t LONGEST = 301;

    for (int round = 0; round < 100; ++round) {
        std::vector<std::int32_t> keys(static_cast<std::size_t>(random.next() % LONGEST));
        std::ranges::generate(keys, [&] { return random.next() % DISTINCT_KEYS; });
        const std::vector<std::size_t> order = sorted_order(keys);
        std::vector<std::int32_t> sorted(order.size());
        std::ranges::transform(order, sorted.begin(), [&](std::size_t index) { return keys[index]; });
        std::ranges::sort(keys);
        CHECK(sorted == keys);
    }
}

TEST_CASE("the game's sort runs at compile time", "[game sort]") {
    constexpr auto SORT = [] {
        std::array<std::int32_t, 12> values{5, 3, 9, 1, 1, 8, 2, 7, 0, 6, 4, 3};
        game_sort(std::span<std::int32_t>(values), [](std::int32_t a, std::int32_t b) { return a - b; });
        return values;
    };
    static constexpr auto SORTED = SORT();
    STATIC_CHECK(std::ranges::is_sorted(SORTED));
    // And the same sort at run time, the same order.
    CHECK(SORT() == SORTED);
}
