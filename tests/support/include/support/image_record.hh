// SPDX-License-Identifier: GPL-3.0-or-later
// Test helpers: an .img record (wh::assets::read_image's format) and a
// land.dat (wh::assets::read_land's).
#pragma once

#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/rgb.hh>

#include <support/sprite_record.hh>

#include <cstdint>
#include <string>
#include <vector>

namespace wh::renderer::testing {

// An uncompressed picture: 8-bit with `colours` (file pixel v is colour
// v - 1), or 1-bit without a palette. `aligned` skips to the next multiple
// of 4 before the pixels, as the archives' loader reads.
inline std::vector<std::uint8_t> image_record(std::uint16_t width, std::uint16_t height,
                                              const std::vector<assets::Rgb>& colours,
                                              const std::vector<std::uint8_t>& rows, bool one_bit = false,
                                              bool aligned = true) {
    constexpr std::uint16_t WITH_PALETTE = 0x8000;
    RecordBytes record;
    record.u32(assets::IMAGE_MAGIC);
    record.u32(0);
    record.u16(one_bit ? std::uint16_t{1} : static_cast<std::uint16_t>(8 | WITH_PALETTE));

    if (!one_bit) {
        record.u16(static_cast<std::uint16_t>(colours.size()));

        for (const assets::Rgb& colour : colours) {
            record.u8(colour.red);
            record.u8(colour.green);
            record.u8(colour.blue);
        }
    }

    record.u16(width);
    record.u16(height);

    if (aligned) {
        record.align4();
    }

    for (const std::uint8_t byte : rows) {
        record.u8(byte);
    }

    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

struct LandRecord {
    std::uint32_t water_bottom_percent = 0;
    std::uint32_t theme_art_flag = 0;
    std::vector<std::uint8_t> art{};        // an image_record(..., aligned = false)
    std::vector<std::uint8_t> collision{};  // likewise
    std::vector<std::uint8_t> mask{};       // likewise
};

inline std::vector<std::uint8_t> land_record(const LandRecord& land) {
    RecordBytes record;
    record.u32(assets::LAND_MAGIC);
    record.u32(0);
    record.u32(0);
    record.u32(0);
    record.u32(0);  // no border
    record.u32(land.water_bottom_percent);
    record.u32(land.theme_art_flag);
    record.u32(0);  // no spawn points
    for (const auto* picture : {&land.art, &land.collision, &land.mask}) {
        for (const std::uint8_t byte : *picture) {
            record.u8(byte);
        }
    }

    for (const std::string directory : {"Data\\Level\\Test", "Data\\water\\blue"}) {
        record.u8(static_cast<std::uint8_t>(directory.size()));

        for (const char letter : directory) {
            record.u8(static_cast<std::uint8_t>(letter));
        }
    }

    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

}  // namespace wh::renderer::testing
