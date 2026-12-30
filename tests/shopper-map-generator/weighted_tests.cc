// SPDX-License-Identifier: GPL-3.0-or-later
// Picking by weight, and changing the weights from map to map.
#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

using wh::math::RandomSource;
using wh::shopper_map_generator::pick_weighted;
using wh::shopper_map_generator::varied;
using wh::shopper_map_generator::Weighted;
using wh::shopper_map_generator::WeightedTable;

TEST_CASE("a thing comes up as often as its weight says", "[weighted]") {
    RandomSource random(1);
    std::array<int, 3> seen{};

    for (int draw = 0; draw < 4000; ++draw) {
        ++seen[pick_weighted<std::size_t>(random, {{0, 1}, {1, 0}, {2, 3}})];
    }

    CHECK(seen[0] > 850);
    CHECK(seen[0] < 1150);
    CHECK(seen[1] == 0);
    CHECK(seen[2] == 4000 - seen[0]);
}

TEST_CASE("varied weights are the table's own, up to three times as large or 0", "[weighted]") {
    RandomSource random(2);
    const WeightedTable<char> table{{'a', 5}, {'b', 2}};
    bool changed = false;

    for (int draw = 0; draw < 100; ++draw) {
        const WeightedTable<char> other = varied(random, table);
        REQUIRE(other.size() == table.size());
        CHECK(other[0].name == 'a');
        CHECK(other[0].weight % 5 == 0);
        CHECK(other[0].weight <= 15);
        CHECK(other[1].weight <= 6);
        changed = changed || other[0].weight != 5;
    }

    CHECK(changed);
}

TEST_CASE("a table never varies to nothing", "[weighted]") {
    RandomSource random(3);
    const WeightedTable<char> table{{'a', 5}, {'-', 2}};
    const auto weighs = [](const Weighted<char>& entry) { return entry.name != '-' && entry.weight > 0; };

    for (int draw = 0; draw < 200; ++draw) {
        CHECK(std::ranges::any_of(varied<char>(random, table, '-'), weighs));
    }
}
