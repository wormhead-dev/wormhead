// SPDX-License-Identifier: GPL-3.0-or-later
// The HUD's font tables, as WA.exe 3.8.1 sets them up (hud_fonts.hh).
#include <wh/assets/text/hud_fonts.hh>

namespace wh::assets {

namespace {

constexpr std::size_t STYLE_COLOURS = 10;
constexpr std::size_t STYLE_FAMILIES = 5;
constexpr std::uint8_t LAST_EXTENDED_FONT = 23;

constexpr std::array<HudFontFile, 28> FONT_FILES{{
    {1, "smlred1.fnt"},   {2, "smlblu1.fnt"},   {3, "smlgrn1.fnt"},  {4, "smlyel1.fnt"},   {5, "smlppl1.fnt"},
    {6, "smlcyn1.fnt"},   {7, "smlwht1.fnt"},   {8, "smlwht2.fnt"},  {9, "stdred1.fnt"},   {10, "stdblu1.fnt"},
    {11, "stdgrn1.fnt"},  {12, "stdyel1.fnt"},  {13, "stdppl1.fnt"}, {14, "stdcyn1.fnt"},  {15, "stdwht1.fnt"},
    {16, "stdwht2.fnt"},  {17, "medred1.fnt"},  {18, "medblu1.fnt"}, {19, "medgrn1.fnt"},  {20, "medyel1.fnt"},
    {21, "medppl1.fnt"},  {22, "medcyn1.fnt"},  {23, "medwht1.fnt"}, {24, "lnumred1.fnt"}, {25, "lnumwht1.fnt"},
    {26, "lnumred2.fnt"}, {27, "lnumwht2.fnt"}, {28, "digiwht.fnt"},
}};

// clang-format off
// Per family, the font for colours 0-9.
constexpr std::array<std::uint8_t, STYLE_FAMILIES * STYLE_COLOURS> STYLE_FONTS{
     1,  2,  3,  4,  5,  6,  7,  8,  1, 0,
     9, 10, 11, 12, 13, 14, 15, 16,  9, 0,
    17, 18, 19, 20, 21, 22, 23, 23, 17, 0,
    24, 25, 25, 25, 25, 25, 25, 27, 26, 0,
    28, 28, 28, 28, 28, 28, 28, 28, 28, 0,
};

// Spanish, Cyrillic (CP1251), Hungarian and Turkish letters, and 0x0A,
// drawn as an Enter-key arrow.
constexpr std::array<std::uint8_t, 60> EXTENSION_CHARSET{
    0xBF, 0xA1, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D,
    0x8E, 0x8F, 0x90, 0x91, 0x92, 0x93, 0x94, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E,
    0xA2, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3,
    0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0x0A, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE,
};

// The extension face of fonts 0-28 (0 sml, 1 std, 2 med, 3 bignum, 4 none).
constexpr std::array<std::uint8_t, 29> EXTENSION_FACE{
    5, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4,
};

// The colour of fonts 0-28, and the UI palette slot of each colour.
constexpr std::array<std::uint8_t, 29> FONT_COLOUR{
    10, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 9, 6, 8, 7, 6,
};
constexpr std::array<std::uint8_t, 10> COLOUR_SLOT{1, 2, 3, 4, 5, 6, 9, 7, 10, 11};
// clang-format on

constexpr std::array<std::string_view, 3> EXTENSION_FILES{
    R"(Data\Gfx\FontExt\sml2.fex)",
    R"(Data\Gfx\FontExt\std2.fex)",
    R"(Data\Gfx\FontExt\med2.fex)",
};

}  // namespace

std::span<const HudFontFile> hud_font_files() { return FONT_FILES; }

std::uint8_t hud_text_font(std::size_t family, std::size_t colour) {
    if (family >= STYLE_FAMILIES || colour >= STYLE_COLOURS) {
        return 0;
    }

    return STYLE_FONTS[family * STYLE_COLOURS + colour];
}

std::span<const std::uint8_t> hud_font_extension_charset() { return EXTENSION_CHARSET; }

std::optional<std::string_view> hud_font_extension_file(std::uint8_t font_id) {
    if (font_id < 1 || font_id > LAST_EXTENDED_FONT) {
        return std::nullopt;
    }

    return EXTENSION_FILES[EXTENSION_FACE[font_id]];
}

std::optional<std::uint8_t> hud_font_extension_colour_slot(std::uint8_t font_id) {
    if (font_id < 1 || font_id > LAST_EXTENDED_FONT) {
        return std::nullopt;
    }

    return COLOUR_SLOT[FONT_COLOUR[font_id]];
}

}  // namespace wh::assets
