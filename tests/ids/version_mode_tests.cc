// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::VersionMode: what each logic version changes, and its batty rope.
#include <wh/ids/version_mode.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

using wh::ids::version_mode;
using wh::ids::VersionMode;

TEST_CASE("most logic versions change nothing", "[version_mode]") {
    CHECK(version_mode(-1) == VersionMode::PLAIN);
    CHECK(version_mode(0) == VersionMode::PLAIN);
    CHECK(version_mode(10) == VersionMode::PLAIN);
    CHECK(version_mode(18) == VersionMode::PLAIN);
    CHECK(version_mode(500) == VersionMode::PLAIN);
    CHECK(version_mode(501) == VersionMode::PLAIN);
}

TEST_CASE("the early versions each change one thing", "[version_mode]") {
    CHECK(version_mode(11) == VersionMode::BATTY_ROPE_1);
    CHECK(version_mode(12) == VersionMode::BATTY_ROPE_2);
    CHECK(version_mode(13) == VersionMode::UNCHANGED);
    CHECK(version_mode(15) == VersionMode::ROPE_PUSH_BATTY_ROPE_3);
    CHECK(version_mode(25) == VersionMode::ONE_AND_A_HALF_SPEED);
    CHECK(version_mode(39) == VersionMode::RUBBERWORM);
    CHECK(version_mode(40) == VersionMode::RUBBERWORM_BATTY_ROPE);
    CHECK(version_mode(41) == VersionMode::PLAIN);
}

TEST_CASE("a release's runs repeat seven versions apart", "[version_mode]") {
    for (const std::int32_t first : {108, 115, 122}) {
        CHECK(version_mode(first) == VersionMode::ROPE_PUSH_BATTY_ROPE_7);
        CHECK(version_mode(first + 2) == VersionMode::RUBBERWORM_FASTER_ROPE_7);
        CHECK(version_mode(first + 4) == VersionMode::ENEMY_PHASING_3);
        CHECK(version_mode(first + 5) == VersionMode::PLAIN);
    }

    CHECK(version_mode(129) == VersionMode::PLAIN);
    CHECK(version_mode(232) == VersionMode::ROPE_PUSH_BATTY_ROPE_9);
    CHECK(version_mode(477) == VersionMode::ROPE_PUSH_BATTY_ROPE_9);
    CHECK(version_mode(481) == VersionMode::ENEMY_PHASING_3);
    CHECK(version_mode(484) == VersionMode::PLAIN);
}

TEST_CASE("a mode's batty rope", "[version_mode]") {
    using enum VersionMode;

    struct Rope {
        VersionMode mode;
        std::uint8_t rope;
    };

    const std::array<Rope, 23> expected{{
        {PLAIN, 0},
        {UNCHANGED, 0},
        {BATTY_ROPE_1, 1},
        {BATTY_ROPE_2, 2},
        {ROPE_PUSH_BATTY_ROPE_3, 3},
        {ROPE_PUSH_BATTY_ROPE_5, 5},
        {ROPE_PUSH_BATTY_ROPE_6, 6},
        {ROPE_PUSH_BATTY_ROPE_7, 7},
        {ROPE_PUSH_BATTY_ROPE_8, 8},
        {ROPE_PUSH_BATTY_ROPE_9, 9},
        {RUBBERWORM, 0},
        {RUBBERWORM_BATTY_ROPE, 5},
        {RUBBERWORM_SLOWER, 5},
        {RUBBERWORM_FASTER, 5},
        {RUBBERWORM_FASTER_ROPE, 5},
        {RUBBERWORM_FASTER_ROPE_6, 6},
        {RUBBERWORM_FASTER_ROPE_7, 7},
        {RUBBERWORM_FASTER_ROPE_8, 8},
        {RUBBERWORM_FASTER_ROPE_9, 9},
        {ONE_AND_A_HALF_SPEED, 0},
        {PHASING_2, 0},
        {PHASING_1, 0},
        {ENEMY_PHASING_3, 0},
    }};

    for (const auto& [mode, rope] : expected) {
        CHECK(wh::ids::batty_rope(mode) == rope);
    }
}

TEST_CASE("the whole table, versions 0 to 500, stays as it is", "[version_mode]") {
    // How many versions have each mode, in the modes' order.
    constexpr std::array<std::int32_t, 23> COUNTS{221, 3, 1, 1, 1, 3,  3,  3,  11, 36, 1, 1,
                                                  2,   1, 1, 3, 3, 11, 36, 57, 1,  51, 50};
    std::array<std::int32_t, 23> counts{};
    // And the modes in order, as a 64-bit FNV-1a hash of their values.
    constexpr std::uint64_t FNV_OFFSET = 0xCBF29CE484222325ULL;
    constexpr std::uint64_t FNV_PRIME = 0x100000001B3ULL;
    std::uint64_t hash = FNV_OFFSET;

    for (std::int32_t version = 0; version <= wh::ids::version_modes::LAST_VERSION; ++version) {
        const auto mode = std::to_underlying(version_mode(version));
        ++counts.at(mode);
        hash = (hash ^ std::uint64_t{mode}) * FNV_PRIME;
    }

    CHECK(counts == COUNTS);
    CHECK(hash == 0xAB8FBBA374003B55ULL);
}
