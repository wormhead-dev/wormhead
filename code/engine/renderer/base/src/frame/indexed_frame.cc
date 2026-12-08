// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/frame/indexed_frame.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

namespace wh::renderer {

namespace {

constexpr std::uint8_t OPAQUE = 0xFF;
constexpr std::size_t RGBA_BYTES = 4;
constexpr std::size_t PALETTE_SIZE = 256;
static_assert(std::endian::native == std::endian::little);

std::size_t area(std::int32_t width, std::int32_t height) {
    return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

// A colour as one word: red, green and blue from the low byte.
std::uint32_t colour_word(const assets::Rgb& colour) {
    return std::bit_cast<std::uint32_t>(std::array<std::uint8_t, RGBA_BYTES>{colour.red, colour.green, colour.blue, 0});
}

// Each row's colours: a LaneHash of its pixels' palette words.
std::vector<std::uint64_t> row_hashes(const IndexedFrame& frame) {
    std::array<std::uint32_t, PALETTE_SIZE> words{};
    std::ranges::transform(frame.palette, words.begin(), colour_word);
    const auto width = static_cast<std::size_t>(frame.width);
    const std::span<const std::uint8_t> pixels(frame.indices);
    std::vector<std::uint64_t> rows(static_cast<std::size_t>(frame.height));
    for (std::size_t row = 0; row < rows.size(); ++row) {
        const auto line = pixels.subspan(row * width, width);
        LaneHash hash;
        hash.add_each(line.size(), [&](std::size_t at) { return words[line[at]]; });
        rows[row] = hash.value();
    }

    return rows;
}

// shown_below from the rows' hashes.
std::uint64_t rows_below(std::span<const std::uint64_t> rows, std::int32_t width, std::int32_t top) {
    const auto below =
        rows.subspan(static_cast<std::size_t>(std::clamp(top, 0, static_cast<std::int32_t>(rows.size()))));
    LaneHash shown;
    shown.add(static_cast<std::uint32_t>(width));
    shown.add(static_cast<std::uint32_t>(below.size()));
    constexpr std::uint32_t WORD_BITS = 32;
    shown.add_each(below.size() * 2, [&](std::size_t at) {
        const std::uint64_t row = below[at / 2];
        return static_cast<std::uint32_t>(at % 2 == 0 ? row : row >> WORD_BITS);
    });
    return shown.value();
}

}  // namespace

std::uint64_t LaneHash::value() const {
    constexpr std::uint64_t FOLD_PRIME = 0x9E3779B97F4A7C15ULL;
    std::uint64_t hash = 0xCBF29CE484222325ULL;

    for (const std::uint32_t lane : lanes_) {
        hash = (hash ^ lane) * FOLD_PRIME;
    }

    return (hash ^ count_) * FOLD_PRIME;
}

IndexedFrame capture_frame(const ImageView& back_buffer, const Palette& palette) {
    assert(back_buffer.width >= 0 && back_buffer.height >= 0);
    IndexedFrame frame{.width = back_buffer.width,
                       .height = back_buffer.height,
                       .indices = std::vector<std::uint8_t>(area(back_buffer.width, back_buffer.height)),
                       .palette = palette};
    for (std::int32_t y = 0; y < frame.height; ++y) {
        const auto row_start = static_cast<std::ptrdiff_t>(area(frame.width, y));

        if (const auto row = back_buffer.row(0, y, frame.width)) {
            std::ranges::copy(*row, frame.indices.begin() + row_start);
            continue;
        }

        for (std::int32_t x = 0; x < frame.width; ++x) {
            frame.indices[area(frame.width, y) + static_cast<std::size_t>(x)] = back_buffer.at(x, y).value_or(0);
        }
    }

    return frame;
}

FrameHashes frame_hashes(const IndexedFrame& frame, std::int32_t below_top) {
    LaneHash indices;
    indices.add(static_cast<std::uint32_t>(frame.width));
    indices.add(static_cast<std::uint32_t>(frame.height));
    const std::span<const std::uint8_t> bytes(frame.indices);
    constexpr std::size_t WORD_BYTES = sizeof(std::uint32_t);
    const std::size_t whole = bytes.size() / WORD_BYTES;
    indices.add_each(whole, [&](std::size_t word_at) {
        std::uint32_t word = 0;
        std::memcpy(&word, bytes.subspan(word_at * WORD_BYTES, WORD_BYTES).data(), WORD_BYTES);
        return word;
    });

    if (const auto tail = bytes.subspan(whole * WORD_BYTES); !tail.empty()) {
        std::uint32_t word = 0;
        std::memcpy(&word, tail.data(), tail.size());
        indices.add(word);
    }

    LaneHash palette;
    palette.add_each(frame.palette.size(), [&](std::size_t at) { return colour_word(frame.palette[at]); });
    const std::vector<std::uint64_t> rows = row_hashes(frame);
    return {.indices = indices.value(),
            .palette = palette.value(),
            .shown = rows_below(rows, frame.width, 0),
            .below = rows_below(rows, frame.width, below_top)};
}

std::uint64_t shown_below(const IndexedFrame& frame, std::int32_t top) {
    return rows_below(row_hashes(frame), frame.width, top);
}

RgbaImage to_rgba(const ImageView& indices, const Palette& palette, IndexZero index_zero) {
    assert(indices.width >= 0 && indices.height >= 0);
    // Each index's four bytes as one word, in the bytes' own order.
    std::array<std::uint32_t, PALETTE_SIZE> words{};

    for (std::size_t index = 0; index < PALETTE_SIZE; ++index) {
        const assets::Rgb& colour = palette[index];
        const bool see_through = index == 0 && index_zero == IndexZero::SEE_THROUGH;
        words[index] = std::bit_cast<std::uint32_t>(std::array<std::uint8_t, RGBA_BYTES>{
            colour.red, colour.green, colour.blue, see_through ? std::uint8_t{0} : OPAQUE});
    }

    std::vector<std::uint32_t> colours(area(indices.width, indices.height));
    const auto colour_of = [&](std::uint8_t index) { return words[index]; };

    for (std::int32_t y = 0; y < indices.height; ++y) {
        const auto row_start = static_cast<std::ptrdiff_t>(area(indices.width, y));

        if (const auto row = indices.row(0, y, indices.width)) {
            std::ranges::transform(*row, colours.begin() + row_start, colour_of);
            continue;
        }

        for (std::int32_t x = 0; x < indices.width; ++x) {
            colours[area(indices.width, y) + static_cast<std::size_t>(x)] = colour_of(indices.at(x, y).value_or(0));
        }
    }

    RgbaImage image{.width = indices.width,
                    .height = indices.height,
                    .pixels = std::vector<std::uint8_t>(colours.size() * RGBA_BYTES)};
    std::memcpy(image.pixels.data(), colours.data(), image.pixels.size());
    return image;
}

}  // namespace wh::renderer
