// SPDX-License-Identifier: GPL-3.0-or-later
// The palette and the drop shadow as the palette shaders' uniform rows.
#include <palette_rows.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/palette/palette.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

using wh::gpu::palette_rows;
using wh::gpu::PaletteRows;
using wh::gpu::shadow_row;
using wh::renderer::Palette;
using wh::renderer::gpu::DropShadow;

TEST_CASE("the palette's colours fill the rows in order, four to a row, red in the low byte", "[gpu]") {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette.at(index) = {.red = static_cast<std::uint8_t>(index),
                             .green = static_cast<std::uint8_t>(255 - index),
                             .blue = static_cast<std::uint8_t>(index / 2)};
    }

    const PaletteRows rows = palette_rows(palette);

    REQUIRE(rows.size() == 64);
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const auto red = static_cast<std::uint32_t>(index);
        const auto green = static_cast<std::uint32_t>(255 - index);
        const auto blue = static_cast<std::uint32_t>(index / 2);
        CHECK(rows.at(index / 4).at(index % 4) == (red | (green << 8U) | (blue << 16U)));
    }
}

TEST_CASE("the drop shadow's row says how it falls and what it keeps, and is all zero without one", "[gpu]") {
    CHECK(shadow_row(std::nullopt) == std::array<std::int32_t, 4>{0, 0, 0, 0});
    CHECK(shadow_row(DropShadow{.right = 3, .down = -2, .kept = 100}) == std::array<std::int32_t, 4>{3, -2, 100, 1});
    // The background keeps at most all of its colour.
    CHECK(shadow_row(DropShadow{.right = 2, .down = 2, .kept = 999}) == std::array<std::int32_t, 4>{2, 2, 256, 1});
}
