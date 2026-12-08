// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::TextImage -- a picture of a line of text that
// redraws only when what it shows changes: WA.exe's HUD text object and its
// rasterizer. The worms' names, team names, health and damage figures, the jet
// pack's fuel and the distance off the map are each one, and a frame's records
// name the picture it last drew.
//
// It draws through the display driver's text calls (TextDriver): with a border
// it fits the text on at most two lines, breaking at the last space that fits,
// and boxes it; a faded text is a copy with an ordered dither punched through
// it.
#pragma once

#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::renderer::match_view {

// The display driver's text drawing and character measuring. Each gives nothing
// for a font the driver does not have, where WA.exe returns 0 and writes
// nothing.
class TextDriver {
public:
    struct Drawn {
        std::int32_t stopped_at = 0;  // the byte the drawing stopped at
        std::int32_t width = 0;       // what the string drawing writes back
        std::int32_t height = 0;
    };

    virtual ~TextDriver() = default;

    [[nodiscard]] virtual std::optional<Drawn> draw_string(std::int32_t font, renderer::IndexedSurface& surface,
                                                           std::int32_t x, std::int32_t y, std::string_view text) = 0;
    // The character's advance.
    [[nodiscard]] virtual std::optional<std::int32_t> char_advance(std::int32_t font, std::uint8_t character) = 0;

protected:
    TextDriver() = default;
    TextDriver(const TextDriver&) = default;
    TextDriver(TextDriver&&) = default;
    TextDriver& operator=(const TextDriver&) = default;
    TextDriver& operator=(TextDriver&&) = default;
};

// The font of each of a style's ten slots, five styles of the game's table; the
// last, all font 28, is the style the retreat clock and the kill feed are built
// in.
inline constexpr std::size_t TEXT_STYLES = 5;
inline constexpr std::size_t TEXT_SLOTS = 10;
inline constexpr std::array<std::int32_t, TEXT_STYLES * TEXT_SLOTS> TEXT_FONTS{
    1,  2,  3,  4,  5, 6,  7,  8,  1,  0,  9,  10, 11, 12, 13, 14, 15, 16, 9,  0,  17, 18, 19, 20, 21,
    22, 23, 23, 17, 0, 24, 25, 25, 25, 25, 25, 25, 27, 26, 0,  28, 28, 28, 28, 28, 28, 28, 28, 28, 0};

// Each of the 29 fonts' style and slot, from the game's two tables.
inline constexpr std::size_t FONT_COUNT = 29;
inline constexpr std::array<std::int32_t, FONT_COUNT> FONT_FACES{5, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1,
                                                                 1, 1, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4};
inline constexpr std::array<std::int32_t, FONT_COUNT> FONT_SLOTS{10, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5,
                                                                 6,  7, 0, 1, 2, 3, 4, 5, 6, 9, 6, 8, 7, 6};

// What a text image is asked to show.
struct TextRequest {
    std::string_view text;
    std::int32_t slot = 0;        // the style's font slot, 0..9
    std::int32_t background = 0;  // the colour behind the text; 0 clears it
    std::int32_t border = 0;      // the box's colour; 0 for one line, unboxed
    std::int32_t alpha = 0;       // 16.16: from 1.0 opaque; below, dithered (at least 0.2)
};

// The picture a frame's record names, and how much of it the text covers.
struct TextResult {
    renderer::ImageId image{};
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const TextResult&, const TextResult&) = default;
};

enum class TextImageError : std::uint8_t {
    FONT_SLOT_OUT_OF_TABLE,  // style * 10 + slot outside the 40 fonts (WA.exe reads past its table)
    NO_FONT,                 // the driver has no such font (WA.exe goes on with unwritten sizes)
};

class TextImage {
public:
    // A picture `width` by `height` (text_image_size sizes it), drawing in
    // `style`; records name it `opaque`, and its faded copy `faded`.
    TextImage(std::int32_t width, std::int32_t height, std::int32_t style, renderer::ImageId opaque,
              renderer::ImageId faded);
    TextImage(const TextImage&) = delete;
    TextImage& operator=(const TextImage&) = delete;
    TextImage(TextImage&&) noexcept = default;
    TextImage& operator=(TextImage&&) noexcept = default;
    ~TextImage() = default;

    // The text drawn, if it changed.
    [[nodiscard]] std::expected<TextResult, TextImageError> render(const TextRequest& request, TextDriver& driver);
    // Nothing shown is kept, so the next request is drawn whatever it asks, and
    // the dither starts again from its first seed. The faded copy's buffer
    // stays.
    void restart();

    [[nodiscard]] const renderer::IndexedSurface& opaque() const { return opaque_; }

    // The faded copy, once a faded text was drawn.
    [[nodiscard]] const std::optional<renderer::IndexedSurface>& faded() const { return faded_; }

private:
    struct Shown {
        std::string text;  // at most 256 bytes, as strncpy keeps it
        std::int32_t slot = 0;
        std::int32_t background = 0;
        std::int32_t border = 0;
        std::int32_t alpha = 0;
        TextResult result;
    };

    [[nodiscard]] static Shown nothing_shown();

    std::int32_t width_;
    std::int32_t height_;
    std::int32_t style_;
    renderer::ImageId opaque_id_;
    renderer::ImageId faded_id_;
    std::vector<std::uint8_t> opaque_pixels_;
    renderer::IndexedSurface opaque_;
    std::vector<std::uint8_t> faded_pixels_;
    std::optional<renderer::IndexedSurface> faded_;
    std::uint32_t dither_seed_ = 0;
    // Nothing shown yet matches no request (slot 10, alpha -1).
    Shown shown_ = nothing_shown();
};

}  // namespace wh::renderer::match_view
