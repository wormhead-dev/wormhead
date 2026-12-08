// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::PaletteSlots and the match's three banks: the first run of free
// indices long enough, and the banks carved in order.
#include <wh/renderer/art/palette_slots.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>

using wh::renderer::PaletteSlots;

TEST_CASE("index 0 and 255 are taken; a run is the first long enough", "[palette-slots]") {
    PaletteSlots slots;
    CHECK_FALSE(slots.is_free(0));
    CHECK(slots.is_free(1));
    CHECK(slots.is_free(254));
    CHECK_FALSE(slots.is_free(255));
    CHECK(slots.take(3) == std::uint8_t{1});
    slots.give_back(2, 2);
    // Index 2 alone is too short for two: the run starts again after 3.
    CHECK(slots.take(2) == std::uint8_t{4});
    CHECK(slots.take(1) == std::uint8_t{2});
}

TEST_CASE("a run that meets the end of the list is not given", "[palette-slots]") {
    PaletteSlots slots;
    CHECK(slots.take(254) == std::uint8_t{1});
    CHECK_FALSE(slots.take(1).has_value());
    slots.give_back(1, 254);
    CHECK(slots.take(105) == std::uint8_t{1});
    CHECK_FALSE(wh::renderer::create_bank(slots, 200).has_value());
}

TEST_CASE("the three banks: 105, 32 and 112 indices from 1", "[palette-slots]") {
    PaletteSlots slots;
    const auto banks = wh::renderer::create_sprite_banks(slots, false, 0);
    REQUIRE(banks.has_value());
    CHECK(banks.value().sprites.first_index() == 1);
    CHECK(banks.value().sprites.last_index() == 105);
    CHECK(banks.value().water.first_index() == 106);
    CHECK(banks.value().water.last_index() == 137);
    CHECK(banks.value().landscape.first_index() == 138);
    CHECK(banks.value().landscape.last_index() == 249);
}

TEST_CASE("a numbered archive's sprites take 110, and before logic -1 104", "[palette-slots]") {
    PaletteSlots numbered;
    const auto wide = wh::renderer::create_sprite_banks(numbered, true, -5);
    REQUIRE(wide.has_value());
    CHECK(wide.value().sprites.last_index() == 110);
    CHECK(wide.value().landscape.last_index() == 254);
    PaletteSlots old;
    const auto narrow = wh::renderer::create_sprite_banks(old, false, -2);
    REQUIRE(narrow.has_value());
    CHECK(narrow.value().sprites.last_index() == 104);
    CHECK(narrow.value().water.first_index() == 105);
}

TEST_CASE("a bank the list has no room for leaves no banks", "[palette-slots]") {
    for (const std::int32_t taken : {160, 120, 90}) {
        PaletteSlots slots;
        REQUIRE(slots.take(taken).has_value());
        CHECK_FALSE(wh::renderer::create_sprite_banks(slots, false, 0).has_value());
    }
}
