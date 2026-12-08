// SPDX-License-Identifier: GPL-3.0-or-later
// An animated sprite's record, from the file to the frames' pixels; the
// surfaces themselves belong to the renderer.
#include <wh/assets/sprites/device_sprite.hh>

#include <byte_stream.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::assets {

namespace {

constexpr std::size_t COLOURS_OFFSET = 12;
constexpr std::size_t COUNT_OFFSET = 10;
constexpr std::size_t FRAME_ENTRY_SKIP = 4;  // the frame's pixel offset, read and dropped
// The colours go into a 728-byte buffer in WA.exe.
constexpr std::size_t LARGEST_PALETTE = 728 / 3;
constexpr std::size_t DICTIONARY_SIZE = 256;
constexpr std::size_t REMAP_GROUP = 4;

std::int16_t as_signed(std::uint16_t value) { return static_cast<std::int16_t>(value); }

}  // namespace

std::expected<DeviceSprite, DeviceSpriteError> read_device_sprite(std::span<const std::uint8_t> record,
                                                                  PaletteRegistry& registry) {
    ByteStream stream(record);
    stream.seek(COUNT_OFFSET);
    const auto colour_count = stream.u16();
    if (!colour_count) {
        return std::unexpected(DeviceSpriteError::TRUNCATED);
    }

    if (*colour_count > LARGEST_PALETTE) {
        return std::unexpected(DeviceSpriteError::PALETTE_TOO_LARGE);
    }

    stream.seek(COLOURS_OFFSET);
    const auto triples = stream.take(static_cast<std::size_t>(*colour_count) * 3);
    if (!triples) {
        return std::unexpected(DeviceSpriteError::TRUNCATED);
    }

    // File pixel v takes dictionary[v]: 0 stays 0, v is colour v - 1.
    std::array<std::uint8_t, DICTIONARY_SIZE> dictionary{};

    for (std::size_t index = 0; index < *colour_count; ++index) {
        const Rgb colour{(*triples)[3 * index], (*triples)[3 * index + 1], (*triples)[3 * index + 2]};
        const bool black = colour.red == 0 && colour.green == 0 && colour.blue == 0;
        dictionary[index + 1] = black ? std::uint8_t{0} : registry.index_byte(colour);
    }

    DeviceSprite sprite;
    const auto header = stream.u32();
    const auto playback = stream.u16();
    const auto width = stream.u16();
    const auto height = stream.u16();
    const auto frame_count = stream.u16();
    if (!header || !playback || !width || !height || !frame_count) {
        return std::unexpected(DeviceSpriteError::TRUNCATED);
    }

    sprite.header = *header;
    sprite.playback = *playback;
    sprite.width = as_signed(*width);
    sprite.height = as_signed(*height);
    sprite.frame_count = as_signed(*frame_count);

    // The stream is read a byte at a time up to a multiple of 4.
    while (stream.position() % REMAP_GROUP != 0) {
        if (!stream.u8()) {
            return std::unexpected(DeviceSpriteError::TRUNCATED);
        }
    }

    for (std::int16_t frame = 0; frame < sprite.frame_count; ++frame) {
        if (!stream.take(FRAME_ENTRY_SKIP)) {
            return std::unexpected(DeviceSpriteError::TRUNCATED);
        }

        const auto left = stream.u16();
        const auto top = stream.u16();
        const auto right = stream.u16();
        const auto bottom = stream.u16();
        if (!left || !top || !right || !bottom) {
            return std::unexpected(DeviceSpriteError::TRUNCATED);
        }

        sprite.frames.push_back({.left = as_signed(*left),
                                 .top = as_signed(*top),
                                 .right = as_signed(*right),
                                 .bottom = as_signed(*bottom)});
    }

    for (DeviceFrame& frame : sprite.frames) {
        const std::int32_t frame_width = frame.width();
        const std::int32_t frame_height = frame.height();
        if (frame_width == 0 || frame_height == 0) {
            continue;
        }

        if (frame_width < 0 || frame_height < 0) {
            return std::unexpected(DeviceSpriteError::NEGATIVE_FRAME_SIZE);
        }

        const auto columns = static_cast<std::size_t>(frame_width);
        const auto pixels = stream.take(columns * static_cast<std::size_t>(frame_height));
        if (!pixels) {
            return std::unexpected(DeviceSpriteError::TRUNCATED);
        }

        frame.pixels.assign(pixels->begin(), pixels->end());
        const std::size_t mapped = columns - (columns % REMAP_GROUP);

        for (std::size_t row = 0; row < static_cast<std::size_t>(frame_height); ++row) {
            const auto start = frame.pixels.begin() + static_cast<std::ptrdiff_t>(row * columns);
            std::ranges::transform(start, start + static_cast<std::ptrdiff_t>(mapped), start,
                                   [&](std::uint8_t pixel) { return dictionary[pixel]; });
        }
    }

    return sprite;
}

}  // namespace wh::assets
