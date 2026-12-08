// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::hud_fonts -- which fonts the match loads and how the HUD picks
// them, as WA.exe 3.8.1 sets them up.
//
// The match registers fonts 1-28 from the primary Gfx archive, extends fonts
// 1-23 with Data\Gfx\FontExt\{sml,std,med}2.fex in the team colour of their
// UI palette slot, and gives font 28 (the clock) its two built glyphs over
// UI palette slot 8.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace wh::assets {

struct HudFontFile {
    std::uint8_t id = 0;  // the display driver's font number, 1-28
    std::string_view file;
};

// The 28 fonts in registration order.
[[nodiscard]] std::span<const HudFontFile> hud_font_files();

// The font a HUD string of `family` (0 small, 1 standard, 2 medium, 3 large
// digits, 4 clock) and `colour` (0-9) uses; 0 for none (10 colours per
// family).
[[nodiscard]] std::uint8_t hud_text_font(std::size_t family, std::size_t colour);

// The 60 characters the extensions add, in cell order.
[[nodiscard]] std::span<const std::uint8_t> hud_font_extension_charset();

// The extension file of a font, for fonts 1-23
// ("Data\Gfx\FontExt\%s2.fex" with the font's face).
[[nodiscard]] std::optional<std::string_view> hud_font_extension_file(std::uint8_t font_id);

// The UI palette slot whose colour a font's extension is ramped to.
[[nodiscard]] std::optional<std::uint8_t> hud_font_extension_colour_slot(std::uint8_t font_id);

// Font 28, the clock, gets the built '.' and ';' over UI palette slot 8.
inline constexpr std::uint8_t CLOCK_FONT_ID = 28;
inline constexpr std::uint8_t CLOCK_BACKGROUND_SLOT = 8;

}  // namespace wh::assets
