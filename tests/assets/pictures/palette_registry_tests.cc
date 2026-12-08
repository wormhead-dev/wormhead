// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::PaletteRegistry: index order, reuse, a full range, the index-0
// quirk, reset and the nearest colour.
#include <wh/assets/pictures/palette_registry.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;

namespace {

Rgb grey(std::uint8_t level) { return {level, level, level}; }

}  // namespace

TEST_CASE("new colours take the range's indices from the lowest up", "[palette_registry]") {
    PaletteRegistry registry(10, 20);
    CHECK(registry.free_count() == 11);
    CHECK_FALSE(registry.changed());
    CHECK(registry.find_or_add(grey(1)) == 10);
    CHECK(registry.find_or_add(grey(2)) == 11);
    CHECK(registry.find_or_add(Rgb{1, 2, 3}) == 12);
    CHECK(registry.colour(12) == Rgb{1, 2, 3});
    CHECK(registry.in_use(11));
    CHECK_FALSE(registry.in_use(13));
    CHECK(registry.added().size() == 3);
    CHECK(registry.added()[2] == 12);
    CHECK(registry.free_count() == 8);
    CHECK(registry.changed());
    CHECK(registry.first_index() == 10);
    CHECK(registry.last_index() == 20);
}

TEST_CASE("a colour the registry has keeps its index", "[palette_registry]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(grey(7)) == 1);
    REQUIRE(registry.find_or_add(grey(8)) == 2);
    registry.clear_changed();
    CHECK(registry.find_or_add(grey(7)) == 1);
    CHECK(registry.index_byte(grey(8)) == 2);
    CHECK(registry.added().size() == 2);
    CHECK_FALSE(registry.changed());
}

TEST_CASE("a full range gives no index, and loaders write 0xFF", "[palette_registry]") {
    PaletteRegistry registry(5, 6);
    CHECK(registry.find_or_add(grey(1)) == 5);
    CHECK(registry.find_or_add(grey(2)) == 6);
    CHECK_FALSE(registry.find_or_add(grey(3)).has_value());
    CHECK(registry.index_byte(grey(3)) == wh::assets::FULL_REGISTRY_INDEX);
    CHECK(registry.find_or_add(grey(2)) == 6);
}

TEST_CASE("a colour given index 0 is never found again", "[palette_registry]") {
    // The registry skips index 0 while it searches.
    PaletteRegistry registry(0, 255);
    CHECK(registry.free_count() == 256);
    CHECK(registry.find_or_add(grey(9)) == 0);
    CHECK(registry.find_or_add(grey(9)) == 1);
    CHECK(registry.find_or_add(grey(9)) == 1);
}

TEST_CASE("the whole byte range holds 256 colours", "[palette_registry]") {
    PaletteRegistry registry(0, 255);

    for (unsigned level = 0; level < 256; ++level) {
        CHECK(registry.find_or_add(Rgb{static_cast<std::uint8_t>(level), 0, 1}) == level);
    }

    CHECK(registry.free_count() == 0);
    CHECK_FALSE(registry.find_or_add(grey(200)).has_value());
}

TEST_CASE("a range that starts above its end has no free index", "[palette_registry]") {
    PaletteRegistry registry(9, 8);
    CHECK(registry.free_count() == 0);
    CHECK_FALSE(registry.find_or_add(grey(1)).has_value());
}

TEST_CASE("reset frees the range and leaves the colours and the change flag", "[palette_registry]") {
    PaletteRegistry registry(1, 3);
    REQUIRE(registry.find_or_add(grey(40)) == 1);
    REQUIRE(registry.find_or_add(grey(41)) == 2);
    registry.reset();
    CHECK(registry.free_count() == 3);
    CHECK(registry.added().empty());
    CHECK_FALSE(registry.in_use(1));
    CHECK(registry.colour(2) == grey(41));
    CHECK(registry.changed());
    // Forgotten colours are added again, from the lowest index.
    CHECK(registry.find_or_add(grey(41)) == 1);
}

TEST_CASE("the nearest colour weighs red 3, green 5 and blue 2 and keeps the first of a tie", "[palette_registry]") {
    PaletteRegistry registry(1, 254);
    CHECK_FALSE(registry.find_nearest(grey(0)).has_value());
    REQUIRE(registry.find_or_add(Rgb{100, 100, 100}) == 1);
    REQUIRE(registry.find_or_add(Rgb{110, 100, 100}) == 2);  // 30 from (120, 100, 100)
    REQUIRE(registry.find_or_add(Rgb{120, 106, 100}) == 3);  // 30 too: the earlier one wins
    REQUIRE(registry.find_or_add(Rgb{120, 100, 116}) == 4);  // 32
    const auto nearest = registry.find_nearest(Rgb{120, 100, 100});
    REQUIRE(nearest.has_value());
    CHECK(nearest.value().index == 2);
    CHECK(nearest.value().error == 30 * 100 / 765);
    const auto exact = registry.find_nearest(Rgb{120, 106, 100});
    REQUIRE(exact.has_value());
    CHECK(exact.value().index == 3);
    CHECK(exact.value().error == 0);
    const auto far = registry.find_nearest(Rgb{255, 255, 255});
    REQUIRE(far.has_value());
    CHECK(far.value().index == 4);
    CHECK(far.value().error == (3 * 135 + 5 * 155 + 2 * 139) * 100 / 765);
}

TEST_CASE("the nearest colour never answers index 0", "[palette_registry]") {
    PaletteRegistry registry(0, 254);
    REQUIRE(registry.find_or_add(grey(50)) == 0);
    CHECK_FALSE(registry.find_nearest(grey(50)).has_value());
    REQUIRE(registry.find_or_add(grey(200)) == 1);
    const auto nearest = registry.find_nearest(grey(50));
    REQUIRE(nearest.has_value());
    CHECK(nearest.value().index == 1);
    registry.reset();
    CHECK_FALSE(registry.find_nearest(grey(200)).has_value());
}
