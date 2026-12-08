// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's UI palette table: colours.img's pixels, or the table's
// allocations in the game's order.
#include <wh/renderer/art/ui_palette.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::renderer::ColourSet;
using wh::renderer::UiPalette;

TEST_CASE("colours.img's first nine pixels are entries 1 to 9", "[ui-palette]") {
    wh::assets::Image colours;
    colours.bits_per_pixel = 8;
    colours.width = 9;
    colours.height = 1;
    colours.stride = 12;
    colours.pixels = {11, 12, 13, 14, 15, 16, 17, 18, 19, 0, 0, 0};
    CHECK(wh::renderer::ui_palette_from_colours(colours) == UiPalette{0, 11, 12, 13, 14, 15, 16, 17, 18, 19, 0});
    // Past a narrower picture the pixels read 0.
    colours.width = 4;
    colours.stride = 4;
    colours.pixels = {21, 22, 23, 24};
    CHECK(wh::renderer::ui_palette_from_colours(colours) == UiPalette{0, 21, 22, 23, 24, 0, 0, 0, 0, 0, 0});
}

TEST_CASE("the allocated table takes black before grey", "[ui-palette]") {
    PaletteRegistry registry(1, 105);
    const UiPalette table = wh::renderer::allocate_ui_palette(registry, ColourSet::STANDARD);
    CHECK(table == UiPalette{0, 1, 2, 3, 4, 5, 6, 8, 7, 9, 0});
    CHECK(registry.colour(1) == Rgb{0xFF, 0x80, 0x80});
    CHECK(registry.colour(2) == Rgb{0x80, 0x80, 0xFF});
    CHECK(registry.colour(5) == Rgb{0xFF, 0x80, 0xFF});
    CHECK(registry.colour(6) == Rgb{0x80, 0xFF, 0xFF});
    CHECK(registry.colour(7) == Rgb{0, 0, 0});
    CHECK(registry.colour(8) == Rgb{0x9D, 0x9D, 0x9D});
    CHECK(registry.colour(9) == Rgb{0xFF, 0xFF, 0xFF});
}

TEST_CASE("colour set 1 has its own team colours and white", "[ui-palette]") {
    PaletteRegistry registry(1, 105);
    static_cast<void>(registry.find_or_add(Rgb{0, 0, 0}));  // black is there already
    const UiPalette table = wh::renderer::allocate_ui_palette(registry, ColourSet::ALTERNATE);
    CHECK(table == UiPalette{0, 2, 3, 4, 5, 6, 7, 8, 1, 9, 0});
    CHECK(registry.colour(3) == Rgb{0x00, 0x96, 0xFF});
    CHECK(registry.colour(7) == Rgb{0x50, 0xFF, 0xFF});
}

TEST_CASE("a full registry gives the full index", "[ui-palette]") {
    PaletteRegistry registry(1, 1);
    const UiPalette table = wh::renderer::allocate_ui_palette(registry, ColourSet::STANDARD);
    CHECK(table.at(1) == 1);
    CHECK(table.at(2) == wh::assets::FULL_REGISTRY_INDEX);
    CHECK(table.at(9) == wh::assets::FULL_REGISTRY_INDEX);
}
