// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::frontend_font -- the 13 bitmap fonts of WA.exe 3.8.1's front
// end, how the menus measure and lay out text with them (tabs included) and
// the colour ramp they are drawn through.
//
// A sheet is an 8-bit BMP (Graphics\StdFont2.bmp ...), one cell-height band
// per character of a charset, top to bottom. Each glyph is its band's ink
// box; it advances by the ink width plus the font's spacing, space and 0xA0
// by a quarter of the cell. Text glyphs use palette indices 0xFC-0xFF, which
// a colour other than 0 maps through a 16-entry ramp. The match's HUD fonts
// are another format (font.hh).
#pragma once

#include <wh/assets/pictures/bmp.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::assets {

enum class FrontendFont : std::uint8_t {
    STD,
    MED,
    BIG,
    SML,
    NUMBERS,
    NUMBERS_SECOND,  // Numbers.bmp again, a separate object
    NUMBERS_PLAIN,
    NUMBERS_ON_BLUE,
    NUM_SMALL,
    NUM_SMALL_PLAIN,
    NUM_SMALL_ON_BLUE,
    NUMBERS_MAP_EDITOR,
    NUMBERS_WEAPON_EDITOR,
};
inline constexpr std::size_t FRONTEND_FONT_COUNT = 13;

enum class FontCharset : std::uint8_t {
    MASTER,  // 220 characters
    DIGITS,  // "0123456789"
};

struct FrontendFontSpec {
    FrontendFont font = FrontendFont::STD;
    std::string_view file;  // from the game folder
    std::int32_t cell_height = 0;
    FontCharset charset = FontCharset::MASTER;
    std::int32_t advance_spacing = 0;
    bool all_codes = false;  // characters outside the charset take the band after it
};

// The fonts in the order the front end loads them.
[[nodiscard]] std::span<const FrontendFontSpec, FRONTEND_FONT_COUNT> frontend_fonts();
[[nodiscard]] const FrontendFontSpec& frontend_font(FrontendFont font);
[[nodiscard]] std::span<const std::uint8_t> font_charset(FontCharset charset);

struct GameGlyph {
    bool present = false;  // drawn; a code without a glyph still advances
    std::int32_t advance = 0;
    std::int32_t top = 0;  // rows below the text's top, after WA.exe's normalisation
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::optional<std::uint16_t> band;  // the sheet band it was cut from
    std::vector<std::uint8_t> pixels;   // width * height, 0 transparent

    friend bool operator==(const GameGlyph&, const GameGlyph&) = default;
};

// A glyph as the menus draw it.
struct TextGlyph {
    std::size_t byte = 0;  // index into the text
    std::uint8_t code = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const TextGlyph&, const TextGlyph&) = default;
};

struct TextSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend bool operator==(const TextSize&, const TextSize&) = default;
};

enum class GameFontError : std::uint8_t {
    EMPTY_SHEET,      // no width (WA.exe's scans would loop 2^32 times)
    BAD_CELL_HEIGHT,  // not positive (likewise)
    BLANK_GLYPH,      // a character's band has no ink (WA.exe copies a negative size)
};

struct GameFontFailure {
    GameFontError error = GameFontError::EMPTY_SHEET;
    std::uint8_t code = 0;  // for BLANK_GLYPH
};

class GameFont {
public:
    [[nodiscard]] const GameGlyph& glyph(std::uint8_t code) const { return glyphs_[code]; }

    [[nodiscard]] std::int32_t cell_height() const { return cell_height_; }

    // One more than the tallest ink, from the highest top.
    [[nodiscard]] std::int32_t max_glyph_height() const { return max_glyph_height_; }

    // The advances' mean, truncated; 8 of it is the default tab stop.
    [[nodiscard]] std::int32_t average_advance() const { return average_advance_; }

    // The sum of the advances up to the first NUL, as every measurer adds them.
    [[nodiscard]] std::int32_t width(std::string_view text) const;
    // A text's picture: at least 1 wide, max_glyph_height + 1 tall.
    [[nodiscard]] TextSize sprite_size(std::string_view text) const;
    // Where each glyph is drawn when the text starts at (x, y).
    [[nodiscard]] std::vector<TextGlyph> layout(std::string_view text, std::int32_t x = 0, std::int32_t y = 0) const;
    // A width with tabs: a tab jumps to the next of two or more stops (else
    // the last), or to the next multiple of one stop (8 average advances
    // when there is none). Returns the width from x.
    [[nodiscard]] std::int32_t width_with_tabs(std::string_view text, std::span<const std::int32_t> stops,
                                               std::int32_t x = 0) const;

private:
    friend std::expected<GameFont, GameFontFailure> build_game_font(const BmpPicture&, std::int32_t,
                                                                    std::span<const std::uint8_t>, std::int32_t, bool);

    std::array<GameGlyph, 256> glyphs_{};
    std::int32_t cell_height_ = 0;
    std::int32_t max_glyph_height_ = 0;
    std::int32_t average_advance_ = 0;
};

// The font as the game builds it from a sheet read with BmpReader::WINDOWS.
// Its quirks are kept: the tops of codes 0 to the charset's length less one
// (not of the charset's characters) are lowered by the smallest top.
[[nodiscard]] std::expected<GameFont, GameFontFailure> build_game_font(const BmpPicture& sheet,
                                                                       std::int32_t cell_height,
                                                                       std::span<const std::uint8_t> charset,
                                                                       std::int32_t advance_spacing, bool all_codes);
[[nodiscard]] std::expected<GameFont, GameFontFailure> build_game_font(const BmpPicture& sheet, FrontendFont font);

// ---- colours

inline constexpr std::uint8_t FONT_INK_FIRST = 0xFC;  // ink indices 0xFC-0xFF
inline constexpr std::size_t FONT_INK_COUNT = 4;
inline constexpr std::size_t TEXT_COLOUR_COUNT = 16;

// The ramp the front end builds: per colour, what ink indices 0xFC-0xFF
// become.
[[nodiscard]] std::span<const std::array<std::uint8_t, FONT_INK_COUNT>, TEXT_COLOUR_COUNT> text_colour_ramp();

enum class TextColourError : std::uint8_t {
    PAST_RAMP,  // colour 16 or more: WA.exe would read past its 16-colour ramp
};

// The 256-entry table a glyph is drawn through in colour 1-15: zero (not
// drawn) except the ink indices. No table for colour 0, which draws the
// pixels as they are.
[[nodiscard]] std::expected<std::optional<std::array<std::uint8_t, 256>>, TextColourError> text_colour_table(
    std::uint8_t colour);

}  // namespace wh::assets
