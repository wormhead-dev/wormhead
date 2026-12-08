// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's text driver over the match's own fonts
// (wh::assets::Font): the display driver's font table (ids 1..31), its string
// drawing and character measuring; and the size a text picture is made at
#pragma once

#include <wh/assets/text/font.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace wh::renderer::match_view {

// The display driver's font table holds 31 fonts.
inline constexpr std::size_t FONT_TABLE_SIZE = 31;

class FontTextDriver final : public TextDriver {
public:
    // `fonts[id - 1]` is font id's, null for none; at most 31.
    explicit FontTextDriver(std::span<const assets::Font* const> fonts) : fonts_(fonts) {}

    // The id's low word picks the font, bit 1 of its third byte draws backward
    // from x. The line's height is written even where WA.exe then stops (x or y
    // negative, the line past the surface's bottom, or a backward start past
    // its right edge); the width it leaves unwritten there is 0 here.
    [[nodiscard]] std::optional<Drawn> draw_string(std::int32_t font, renderer::IndexedSurface& surface, std::int32_t x,
                                                   std::int32_t y, std::string_view text) override;
    [[nodiscard]] std::optional<std::int32_t> char_advance(std::int32_t font, std::uint8_t character) override;

    // The font with `id` (1..31), or nothing.
    [[nodiscard]] const assets::Font* font(std::int32_t id) const;

private:
    std::span<const assets::Font* const> fonts_;
};

struct TextImageSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const TextImageSize&, const TextImageSize&) = default;
};

enum class TextSizeError : std::uint8_t {
    STYLE_OUT_OF_TABLE,  // the style's first font past the 50-entry table
    NO_FONT,             // the driver has no such font (WA.exe goes on with unwritten metrics)
    NO_SURFACE,          // a surface 0 or fewer pixels wide (WA.exe divides by it)
};

// A picture for `kind` characters of the style's first font's widest (plus 7),
// or -kind pixels; no wider than the surface, taller by as many lines as the
// width needed instead; and a pixel taller.
[[nodiscard]] std::expected<TextImageSize, TextSizeError> text_image_size(const FontTextDriver& fonts,
                                                                          std::int32_t kind, std::int32_t style,
                                                                          std::int32_t surface_width);

}  // namespace wh::renderer::match_view
