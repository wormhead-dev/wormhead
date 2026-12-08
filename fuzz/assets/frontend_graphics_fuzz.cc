// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the front end's files: the input is read as a BMP by
// both readers, as a .pal and as a font sheet. A BMP that reads has width *
// height pixels and at most 256 colours and remaps to as many pixels; a
// sheet builds a font whose glyphs hold their own pixels and whose layout
// stays on its advances; a palette never claims more entries than it read.
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/pictures/frontend_frames.hh>
#include <wh/assets/pictures/palette_file.hh>
#include <wh/assets/text/frontend_font.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <exception>
#include <span>
#include <string_view>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::size_t MAX_SHEET_PIXELS = 1 << 20;  // keeps each run fast
constexpr std::int32_t MAX_CELL = 40;
constexpr std::string_view SAMPLE_TEXT = "Worms 3:16\t\xA0\n\x01\xFF";

std::array<assets::Rgb, assets::BMP_PALETTE_SIZE> greys() {
    std::array<assets::Rgb, assets::BMP_PALETTE_SIZE> palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const auto level = static_cast<std::uint8_t>(index);
        palette[index] = assets::Rgb{level, level, level};
    }

    return palette;
}

void check_font(const assets::BmpPicture& sheet, std::int32_t cell, assets::FontCharset charset, bool all_codes) {
    const auto font = assets::build_game_font(sheet, cell, assets::font_charset(charset), 1, all_codes);
    if (!font) {
        return;
    }

    for (std::size_t code = 0; code < 256; ++code) {
        const assets::GameGlyph& glyph = font->glyph(static_cast<std::uint8_t>(code));
        require(glyph.pixels.size() == static_cast<std::size_t>(glyph.width) * static_cast<std::size_t>(glyph.height));
        require(glyph.present == glyph.band.has_value());
        require(!glyph.present || (glyph.width > 0 && glyph.height > 0 && glyph.height <= cell));
    }

    require(font->sprite_size(SAMPLE_TEXT).width >= 1);
    std::int32_t pen = 0;

    for (const assets::TextGlyph& placed : font->layout(SAMPLE_TEXT)) {
        require(placed.x >= pen);
        pen = placed.x;
    }

    const std::array<std::int32_t, 2> stops{16, 64};
    static_cast<void>(font->width_with_tabs(SAMPLE_TEXT, stops));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);

    for (const auto reader : {assets::BmpReader::WINDOWS, assets::BmpReader::WA}) {
        const auto picture = assets::read_bmp(input, reader);
        if (!picture) {
            continue;
        }

        require(picture->width > 0 && picture->height > 0);
        require(picture->pixels.size() ==
                static_cast<std::size_t>(picture->width) * static_cast<std::size_t>(picture->height));
        require(picture->colour_table.size() <= assets::BMP_PALETTE_SIZE);
        const auto remapped = assets::remap_pixels(*picture, greys());
        if (remapped) {
            require(remapped->size() == picture->pixels.size());
        }

        if (reader == assets::BmpReader::WINDOWS && picture->pixels.size() <= MAX_SHEET_PIXELS) {
            const std::int32_t cell = 1 + static_cast<std::int32_t>(input.size() % MAX_CELL);
            check_font(*picture, cell, assets::FontCharset::DIGITS, false);
            check_font(*picture, cell, assets::FontCharset::MASTER, true);
        }
    }

    const auto palette = assets::read_palette_file(input, input.empty() ? 0 : input[0] % 8, 255);
    if (palette) {
        const auto present =
            std::ranges::count_if(palette->entries, [](const auto& entry) { return entry.has_value(); });
        require(static_cast<std::size_t>(present) <= static_cast<std::size_t>(palette->last - palette->first) + 1);
        require(palette->partial_entry_bytes < 4);
    }

    // Signed sizes from the first 12 bytes; every frame inside the strip.
    if (input.size() >= 12) {
        const auto signed_at = [&](std::size_t offset) {
            std::uint32_t value = 0;

            for (std::size_t index = 0; index < 4; ++index) {
                value |= std::uint32_t{input[offset + index]} << (8 * index);
            }

            return std::bit_cast<std::int32_t>(value);
        };
        const std::int32_t width = signed_at(0);
        const std::int32_t height = signed_at(4);
        const auto frames = assets::strip_frames(width, height, signed_at(8));
        if (frames) {
            require(frames->size() <= static_cast<std::size_t>(assets::MAX_STRIP_FRAMES));

            for (const assets::FrameRect& frame : *frames) {
                require(frame.x >= 0 && frame.y >= 0 && std::int64_t{frame.x} + frame.width <= width &&
                        std::int64_t{frame.y} + frame.height <= height);
            }
        }
    }

    return 0;
}
