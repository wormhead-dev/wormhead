// SPDX-License-Identifier: GPL-3.0-or-later
// Test helper: an uncompressed .spr record (wh::assets::read_sprite's
// format) whose file pixel v becomes palette index v: it brings nine distinct
// colours, which a fresh registry from 1 hands out as 1 to 9.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/sprite.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace wh::renderer::testing {

struct FrameRecord {
    std::int16_t left = 0;
    std::int16_t top = 0;
    std::int16_t right = 0;
    std::int16_t bottom = 0;
    std::vector<std::uint8_t> pixels{};
};

class RecordBytes {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }

    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value));
        u8(static_cast<std::uint8_t>(value >> 8U));
    }

    void u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value));
        u16(static_cast<std::uint16_t>(value >> 16U));
    }

    void align4() {
        while (bytes_.size() % 4 != 0) {
            u8(0);
        }
    }

    [[nodiscard]] std::size_t size() const { return bytes_.size(); }

    void patch_u32(std::size_t offset, std::uint32_t value) {
        for (std::size_t index = 0; index < 4; ++index) {
            bytes_[offset + index] = static_cast<std::uint8_t>(value >> (8 * index));
        }
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

// A sprite `width` by `height` with these frames; `pixel_shift` moves every
// frame's pixel offset (past the record's end, to make a frame fail), and
// `rate` is the pace its file gives it.
inline std::vector<std::uint8_t> sprite_record(std::uint16_t width, std::uint16_t height,
                                               const std::vector<FrameRecord>& frames, std::uint16_t playback = 0,
                                               std::uint32_t pixel_shift = 0, std::uint32_t rate = 0x100) {
    constexpr std::uint16_t UNCOMPRESSED = 0x8008;
    constexpr std::uint16_t COLOURS = 9;
    RecordBytes record;
    record.u32(assets::SPRITE_MAGIC);
    record.u32(0);
    record.u16(UNCOMPRESSED);
    record.u16(COLOURS);

    for (std::uint8_t colour = 1; colour <= COLOURS; ++colour) {
        record.u8(colour);
        record.u8(static_cast<std::uint8_t>(colour * 7));
        record.u8(static_cast<std::uint8_t>(colour * 13));
    }

    record.u32(rate);
    record.u16(playback);
    record.u16(width);
    record.u16(height);
    record.u16(static_cast<std::uint16_t>(frames.size()));
    record.align4();
    std::uint32_t offset = pixel_shift;

    for (const FrameRecord& frame : frames) {
        record.u32(offset);
        record.u16(static_cast<std::uint16_t>(frame.left));
        record.u16(static_cast<std::uint16_t>(frame.top));
        record.u16(static_cast<std::uint16_t>(frame.right));
        record.u16(static_cast<std::uint16_t>(frame.bottom));
        offset += static_cast<std::uint32_t>(frame.pixels.size());
    }

    for (const FrameRecord& frame : frames) {
        for (const std::uint8_t pixel : frame.pixels) {
            record.u8(pixel);
        }
    }

    // A group of padding: WA.exe's remap needs at least one group of four.
    record.u32(0);
    record.align4();
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

inline assets::Sprite read_test_sprite(const std::vector<std::uint8_t>& record) {
    assets::PaletteRegistry registry(1, 254);
    auto sprite = assets::read_sprite(record, registry);
    REQUIRE(sprite.has_value());
    return std::move(*sprite);
}

}  // namespace wh::renderer::testing
