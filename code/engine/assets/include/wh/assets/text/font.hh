// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::font -- WA.exe 3.8.1's in-match bitmap fonts: the FNT records
// of the Gfx archives, the extra glyphs of Data\Gfx\FontExt\*.fex, the
// clock's two built glyphs, and measuring and drawing text the way WA.exe
// does.
//
// Record layout, little endian, offsets from its start:
//   0   "FNT\x1A" (never read)
//   4   u32 size: the pixels are mapped up to here
//   8   u16 flags (0x8008, never read)
//   10  u16 colour count n (at most 255), then n RGB triples
//   12+3n   256 bytes: per character byte, glyph index + 1, 0 for none
//   268+3n  u16 cell height (the line height), u16 glyph count
//   aligned to 4 from the record start: per glyph 12 bytes: u16 left of
//       the ink in the designer's cell (never read), u16 top, u16 width,
//       u16 height, u32 offset of its pixels from the pixel area
//   then the pixel area: each glyph width * height bytes, row by row.
// File pixel 0 is black, not transparent: WA.exe adds black to the registry
// before the record's colours, and value v maps to colour v - 1. Glyphs are
// drawn as opaque rectangles, top rows below the line top, one pixel apart;
// a character without a glyph (space included) advances cell / 5 + 1.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::assets {

inline constexpr std::uint32_t FONT_MAGIC = 0x1A544E46;  // "FNT\x1A"

struct FontGlyph {
    std::uint16_t cell_left = 0;  // never read by WA.exe's drawing
    std::uint16_t top = 0;        // rows below the line top
    std::uint16_t width = 0;
    std::uint16_t height = 0;
};

enum class FontError : std::uint8_t {
    TRUNCATED_HEADER,             // the colours, character map or sizes run past the record
    TOO_MANY_COLOURS,             // over 255 (the game crashes)
    NEGATIVE_CELL_HEIGHT,         // 0x8000 or more, which WA.exe reads as negative
    NEGATIVE_GLYPH_COUNT,         // 0x8000 or more, likewise
    TRUNCATED_GLYPH_TABLE,        // the glyph table runs past the record
    NO_PIXEL_GROUPS,              // the size field leaves no group of 4 pixel bytes (WA.exe loops 2^32 times)
    SIZE_FIELD_PAST_RECORD,       // the mapped pixels run past the record
    PIXEL_ABOVE_COLOUR_COUNT,     // a mapped byte above n (the game shows it in an unset colour)
    CHARMAP_ENTRY_PAST_GLYPHS,    // a character names a glyph the font does not have
    GLYPH_PIXELS_OUTSIDE_RECORD,  // a glyph's pixels run past the record
    GLYPH_BELOW_CELL,             // top + height over the cell height (WA.exe draws below its surface)
    // Extensions and built glyphs.
    EXTENSION_BLANK_CELL,         // a .fex cell without ink (WA.exe gives it a 65,525-pixel width)
    EXTENSION_CELL_MISMATCH,      // the extension was read for another cell height
    EXTENSION_PAST_CHARMAP,       // more glyphs than the character map's byte can number
    MISSING_CLOCK_GLYPHS,         // '-', '8' or ':' is missing, or is not a record glyph
    CLOCK_COLON_WIDER_THAN_CELL,  // WA.exe's copies would run past its new glyphs
    SAMPLE_OUTSIDE_PIXELS,        // a clock sample byte lies past the pixel area
};

// One glyph's pixels, width bytes per row, palette indices.
struct GlyphImage {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

// An 8-bit surface to draw text into.
struct TextSurface {
    std::span<std::uint8_t> pixels;  // at least stride * height bytes
    std::int32_t stride = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
};

// The game's text-drawing flags' bit 1.
enum class TextDirection : std::uint8_t {
    FORWARD,   // x is the left edge
    BACKWARD,  // x is one past the right edge; the text is laid out from its end
};

struct GlyphPlacement {
    std::size_t byte = 0;   // index into the text
    std::size_t glyph = 0;
    std::int32_t x = 0;     // left edge on the surface
};

struct TextLayout {
    std::vector<GlyphPlacement> glyphs;
    std::int32_t advance = 0;
    // WA.exe's return value: forward, the byte it stopped at (the length when
    // everything fits); backward, the byte it stopped at, or -1.
    std::int32_t stopped_at = 0;
};

enum class DrawError : std::uint8_t {
    OUTSIDE_SURFACE,      // x or y negative, or the line below the surface (WA.exe returns 0, advance unwritten)
    SURFACE_TOO_SMALL,    // the pixel span holds fewer than stride * height bytes, or stride < width
    START_PAST_RIGHT_EDGE,  // backward from beyond the surface's width (the game may crash)
};

struct FontExtension;

class Font {
public:
    [[nodiscard]] std::int16_t line_height() const { return cell_height_; }

    // trunc(cell / 5) + 1.
    [[nodiscard]] std::int16_t space_advance() const { return space_advance_; }

    [[nodiscard]] std::span<const Rgb> colours() const { return colours_; }

    [[nodiscard]] std::span<const std::uint8_t, 256> char_map() const { return char_map_; }

    [[nodiscard]] std::span<const FontGlyph> glyphs() const { return glyphs_; }

    // The record's own glyphs come first; added ones are drawn with the cell
    // as their source stride.
    [[nodiscard]] std::size_t record_glyph_count() const { return record_glyph_count_; }

    [[nodiscard]] std::optional<std::size_t> glyph_for(std::uint8_t character) const;
    [[nodiscard]] GlyphImage glyph_image(std::size_t index) const;

    // Space and 0xA0 advance by space_advance() even when mapped; another
    // character without a glyph gives nothing (where drawing advances by
    // space_advance()).
    [[nodiscard]] std::optional<std::int32_t> char_advance(std::uint8_t character) const;
    // The widest glyph + 1, at least space_advance().
    [[nodiscard]] std::int32_t max_char_width() const;

    // Drawing's walk without drawing: where each glyph goes and where it
    // stops. Forward a glyph needs 2 spare columns after it; the text ends
    // at its first NUL.
    [[nodiscard]] TextLayout layout(std::string_view text, std::int32_t x, std::int32_t surface_width,
                                    TextDirection direction) const;
    // Draws each glyph's whole rectangle at y + top.
    [[nodiscard]] std::expected<TextLayout, DrawError> draw(TextSurface& surface, std::int32_t x, std::int32_t y,
                                                            std::string_view text, TextDirection direction) const;

private:
    friend std::expected<Font, FontError> read_font(std::span<const std::uint8_t> record, PaletteRegistry& registry);
    friend std::expected<void, FontError> extend_font(Font& font, const FontExtension& extension,
                                                      const std::array<std::uint8_t, 256>& ramp);
    friend std::expected<void, FontError> add_clock_glyphs(Font& font, std::uint8_t background);

    // Appends a glyph with its pixels (width * height) and maps `character` to it.
    void add_glyph(const FontGlyph& box, std::vector<std::uint8_t> pixels, std::uint8_t character);

    std::vector<std::uint8_t> record_;  // after the in-place mapping
    std::size_t pixel_area_ = 0;
    std::vector<Rgb> colours_;
    std::array<std::uint8_t, 256> char_map_{};
    std::vector<FontGlyph> glyphs_;
    std::vector<std::vector<std::uint8_t>> glyph_pixels_;     // width * height each
    std::vector<std::optional<std::uint32_t>> record_offsets_;  // record glyphs: offset from the pixel area
    std::size_t record_glyph_count_ = 0;
    std::int16_t cell_height_ = 0;
    std::int16_t space_advance_ = 0;
};

// Parses a FNT record and maps its pixels to registry indices, black first.
// The colours are added before anything after them is checked, as in
// WA.exe.
[[nodiscard]] std::expected<Font, FontError> read_font(std::span<const std::uint8_t> record, PaletteRegistry& registry);

// A .fex file: no header, cells of cell-height columns and cell-height rows
// (one more row from a cell height of 16; WA.exe never reads it), one per
// character of the charset, raw intensities 0-255.
struct FontExtension {
    std::int16_t cell_height = 0;
    std::size_t rows_per_cell = 0;
    std::vector<std::uint8_t> charset;  // the characters the cells are for, in order
    // The cells' bytes as far as the file holds them, at most charset.size()
    // * rows_per_cell * cell_height; the bytes past them are 0 (intensity()).
    std::vector<std::uint8_t> intensities;
    std::vector<FontGlyph> glyphs;  // each cell's ink box

    // The intensity at `offset` in the cells, 0 past the file.
    [[nodiscard]] std::uint8_t intensity(std::size_t offset) const {
        return offset < intensities.size() ? intensities[offset] : std::uint8_t{0};
    }
};

// Reads a cell per character of `charset` (up to its first NUL, as WA.exe's
// strlen) for a font of `cell_height` (the first half of merging an
// extension). A short file leaves the missing bytes 0.
[[nodiscard]] std::expected<FontExtension, FontError> read_font_extension(std::span<const std::uint8_t> file,
                                                                          std::int16_t cell_height,
                                                                          std::span<const std::uint8_t> charset);

// WA.exe's colour ramp for extension glyphs: intensity i becomes the
// registry's nearest colour to (i * R / 255, i * G / 255, i * B / 255), 0 when
// it has none.
[[nodiscard]] std::array<std::uint8_t, 256> extension_ramp(const PaletteRegistry& registry, Rgb colour);

// Adds an extension's glyphs to a font: its character i gets glyph
// count + i, the pixels mapped through the ramp (the second half of merging
// an extension).
[[nodiscard]] std::expected<void, FontError> extend_font(Font& font, const FontExtension& extension,
                                                         const std::array<std::uint8_t, 256>& ramp);

// Gives the clock font '.' (the colon's lower dot over `background`) and ';'
// (the colon with the lit colour, sampled from '8', replaced by the unlit
// one, sampled from '-'), as WA.exe does for font 28.
[[nodiscard]] std::expected<void, FontError> add_clock_glyphs(Font& font, std::uint8_t background);

}  // namespace wh::assets
