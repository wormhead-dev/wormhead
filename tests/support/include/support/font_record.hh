// SPDX-License-Identifier: GPL-3.0-or-later
// Test helper: an FNT record (wh::assets::read_font's format) with two
// colours and the given glyphs, each `width` by `height` of colour 1 (file
// pixel 2 is the second colour).
#pragma once

#include <wh/assets/text/font.hh>

#include <support/sprite_record.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace wh::renderer::testing {

struct GlyphRecord {
    std::uint8_t character = 0;
    std::uint16_t top = 0;
    std::uint16_t width = 1;
    std::uint16_t height = 1;
};

inline std::vector<std::uint8_t> font_record(std::uint16_t cell, const std::vector<GlyphRecord>& glyphs) {
    RecordBytes record;
    record.u32(assets::FONT_MAGIC);
    record.u32(0);
    record.u16(0x8008);
    record.u16(2);
    constexpr std::array<std::uint8_t, 6> COLOURS{200, 0, 0, 0, 0, 200};

    for (const std::uint8_t channel : COLOURS) {
        record.u8(channel);
    }

    std::array<std::uint8_t, 256> char_map{};

    for (std::size_t glyph = 0; glyph < glyphs.size(); ++glyph) {
        char_map.at(glyphs[glyph].character) = static_cast<std::uint8_t>(glyph + 1);
    }

    for (const std::uint8_t entry : char_map) {
        record.u8(entry);
    }

    record.u16(cell);
    record.u16(static_cast<std::uint16_t>(glyphs.size()));
    record.align4();
    std::uint32_t offset = 0;

    for (const GlyphRecord& glyph : glyphs) {
        record.u16(0);
        record.u16(glyph.top);
        record.u16(glyph.width);
        record.u16(glyph.height);
        record.u32(offset);
        offset += static_cast<std::uint32_t>(glyph.width) * glyph.height;
    }

    for (const GlyphRecord& glyph : glyphs) {
        for (std::uint32_t pixel = 0; pixel < static_cast<std::uint32_t>(glyph.width) * glyph.height; ++pixel) {
            record.u8(pixel % 2 == 0 ? 1 : 2);
        }
    }

    record.u32(0);
    record.align4();
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

}  // namespace wh::renderer::testing
