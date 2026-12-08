// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/ui_palette.hh>

namespace wh::renderer {

namespace {

using assets::Rgb;

constexpr std::int32_t COLOUR_PIXELS = 9;
// The table's colours (the game's COLORREFs, 0x00BBGGRR, as red, green, blue).
constexpr Rgb FIRST_TEAM{0xFF, 0x80, 0x80};
constexpr std::array<Rgb, 4> OTHER_TEAMS{
    {{0x80, 0x80, 0xFF}, {0x80, 0xFF, 0x80}, {0xFF, 0xFF, 0x80}, {0xFF, 0x80, 0xFF}}};
constexpr std::array<Rgb, 4> ALTERNATE_TEAMS{
    {{0x00, 0x96, 0xFF}, {0x00, 0xD0, 0x00}, {0xFF, 0xFF, 0x40}, {0xE8, 0x00, 0xE8}}};
constexpr Rgb WHITE_VARIANT{0x80, 0xFF, 0xFF};
constexpr Rgb ALTERNATE_WHITE_VARIANT{0x50, 0xFF, 0xFF};
constexpr Rgb BLACK{0, 0, 0};
constexpr Rgb GREY{0x9D, 0x9D, 0x9D};
constexpr Rgb WHITE{0xFF, 0xFF, 0xFF};
constexpr std::size_t WHITE_VARIANT_ENTRY = 6;
constexpr std::size_t GREY_ENTRY = 7;
constexpr std::size_t BLACK_ENTRY = 8;
constexpr std::size_t WHITE_ENTRY = 9;

}  // namespace

// The match loading's branch for a numbered archive.
UiPalette ui_palette_from_colours(const assets::Image& colours) {
    UiPalette table{};

    for (std::int32_t pixel = 0; pixel < COLOUR_PIXELS; ++pixel) {
        table.at(static_cast<std::size_t>(pixel) + 1) = colours.pixel(pixel, 0);
    }

    return table;
}

// The order of the allocations decides the indices.
UiPalette allocate_ui_palette(assets::PaletteRegistry& registry, ColourSet colour_set) {
    const bool alternate = colour_set == ColourSet::ALTERNATE;
    const std::array<Rgb, 4>& teams = alternate ? ALTERNATE_TEAMS : OTHER_TEAMS;
    UiPalette table{};
    table.at(1) = registry.index_byte(FIRST_TEAM);

    for (std::size_t team = 0; team < teams.size(); ++team) {
        table.at(team + 2) = registry.index_byte(teams.at(team));
    }

    table.at(WHITE_VARIANT_ENTRY) = registry.index_byte(alternate ? ALTERNATE_WHITE_VARIANT : WHITE_VARIANT);
    table.at(BLACK_ENTRY) = registry.index_byte(BLACK);
    table.at(GREY_ENTRY) = registry.index_byte(GREY);
    table.at(WHITE_ENTRY) = registry.index_byte(WHITE);
    return table;
}

}  // namespace wh::renderer
