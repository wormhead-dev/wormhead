// SPDX-License-Identifier: GPL-3.0-or-later
// The generator's random numbers: the published SplitMix64 sequence, and what
// is drawn from it.
#include <random_source.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <vector>

using wh::map_generator::RandomSource;

TEST_CASE("the numbers are SplitMix64's", "[random_source]") {
    // The first values its author's program gives for the seed 1234567.
    RandomSource random(1234567);
    CHECK(random.next() == 6457827717110365317U);
    CHECK(random.next() == 3203168211198807973U);
    CHECK(random.next() == 9817491932198370423U);
}

TEST_CASE("every number between two bounds comes up, the bounds included", "[random_source]") {
    RandomSource random(1);
    std::set<std::int32_t> seen;

    for (int draw = 0; draw < 200; ++draw) {
        seen.insert(random.between(-2, 2));
    }

    CHECK(seen == std::set<std::int32_t>{-2, -1, 0, 1, 2});
}

TEST_CASE("bounds with nothing between them give the lower one and still draw a number", "[random_source]") {
    RandomSource random(5);
    RandomSource same(5);
    CHECK(random.between(7, 7) == 7);
    CHECK(random.between(7, 3) == 7);
    same.next();
    same.next();
    CHECK(random.next() == same.next());
}

TEST_CASE("a chance of 0 never comes up and one of 100 always does", "[random_source]") {
    RandomSource random(9);
    int quarter = 0;

    for (int draw = 0; draw < 1000; ++draw) {
        CHECK_FALSE(random.chance(0));
        CHECK(random.chance(100));
        quarter += random.chance(25) ? 1 : 0;
    }

    CHECK(quarter > 200);
    CHECK(quarter < 300);
}

TEST_CASE("a side is left or right", "[random_source]") {
    RandomSource random(3);
    std::set<std::int32_t> seen;

    for (int draw = 0; draw < 50; ++draw) {
        seen.insert(random.side());
    }

    CHECK(seen == std::set<std::int32_t>{-1, 1});
}

TEST_CASE("a shuffle keeps what it shuffles", "[random_source]") {
    RandomSource random(11);
    const std::vector<int> before{1, 2, 3, 4, 5, 6, 7, 8};
    std::vector<int> after = before;
    random.shuffle(after);
    CHECK(after != before);
    std::ranges::sort(after);
    CHECK(after == before);
    std::vector<int> nothing;
    random.shuffle(nothing);
    CHECK(nothing.empty());
}

TEST_CASE("each purpose and each number has a seed of its own", "[random_source]") {
    const std::set<std::uint64_t> seeds{RandomSource::derive(1, 1), RandomSource::derive(1, 2),
                                        RandomSource::derive(1, 1, 1), RandomSource::derive(1, 1, 2),
                                        RandomSource::derive(2, 1)};
    CHECK(seeds.size() == 5);
    CHECK(RandomSource::derive(1, 1) == RandomSource::derive(1, 1, 0));
}
