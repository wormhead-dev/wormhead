// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's UI palette table (eleven entries): the palette indices the HUD
// draws its team colours, borders, backgrounds and highlights in. A numbered
// Gfx archive ships them as colours.img's first nine pixels; otherwise the
// match allocates them in the sprites' bank.
#pragma once

#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::renderer {

inline constexpr std::size_t UI_PALETTE_SIZE = 11;
// Entries 0 and 10 are never written by the table's fill.
using UiPalette = std::array<std::int32_t, UI_PALETTE_SIZE>;

// The numbered archive's colours.img: entries 1..9 are its pixels (0..8, 0).
[[nodiscard]] UiPalette ui_palette_from_colours(const assets::Image& colours);

// The frontend's colour option: the alternate team colours at 1, the standard
// ones at any other value.
enum class ColourSet : std::int32_t {
    STANDARD = 0,
    ALTERNATE = 1,
};

// The table's allocations, in the game's order: the first team's light red,
// then the four other team colours (of the colour set), the white variant,
// black, grey and white.
[[nodiscard]] UiPalette allocate_ui_palette(assets::PaletteRegistry& registry, ColourSet colour_set);

}  // namespace wh::renderer
