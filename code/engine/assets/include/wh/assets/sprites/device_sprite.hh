// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::device_sprite -- a .spr record as WA.exe 3.8.1 loads it onto
// display surfaces, one per frame, for an animated sprite. The match loads
// two this way: the water's layer.spr (sprite 620) and the theme's back.spr
// (621).
//
// This loader reads the same file as wh::assets::Sprite differently:
//   - a black colour gets no palette index: its pixels become 0, the colour
//     key the surfaces are drawn with;
//   - it ignores the frames' pixel offsets and the compression flag and reads
//     each frame's pixels in turn after the frame table, row by row;
//   - it maps only the first 4 * floor(width / 4) pixels of each row
//     through the palette (the game maps four bytes at a time); the last
//     one to three keep the file's values;
//   - every count and size is a signed 16-bit value.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets {

struct DeviceFrame {
    std::int16_t left = 0;
    std::int16_t top = 0;
    std::int16_t right = 0;
    std::int16_t bottom = 0;
    // (right - left) * (bottom - top) indices, a row after another; empty
    // for a frame of no area, which gets no surface.
    std::vector<std::uint8_t> pixels{};

    [[nodiscard]] std::int32_t width() const { return right - left; }

    [[nodiscard]] std::int32_t height() const { return bottom - top; }
};

struct DeviceSprite {
    std::uint32_t header = 0;    // the dword after the palette
    std::uint16_t playback = 0;  // SpritePlayback bits
    std::int16_t width = 0;      // the whole sprite's size, for centring
    std::int16_t height = 0;
    std::int16_t frame_count = 0;
    std::vector<DeviceFrame> frames{};  // frame_count of them, none when it is not positive
};

enum class DeviceSpriteError : std::uint8_t {
    TRUNCATED,           // a field, a colour, a frame entry or a pixel row runs past the record
    PALETTE_TOO_LARGE,   // more than 242 colours: WA.exe fails on them
    NEGATIVE_FRAME_SIZE  // a frame with a non-zero but negative area: its surface cannot be made
};

// Reads a .spr record onto surfaces as the game loads an animated sprite,
// giving each non-black colour an index from `registry` (the bank's).
[[nodiscard]] std::expected<DeviceSprite, DeviceSpriteError> read_device_sprite(std::span<const std::uint8_t> record,
                                                                                PaletteRegistry& registry);

}  // namespace wh::assets
