// SPDX-License-Identifier: GPL-3.0-or-later
// A theme Level.dir for the land builder's tests: soil.img, grass.img and
// the three bridge pictures, each an 8-bit picture with its own colours,
// laid out for the archive loaders; any of them can be left out or spoilt.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/rgb.hh>

#include <support/archive_builder.hh>
#include <support/bytes_builder.hh>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wh::assets::test {

// An uncompressed 8-bit picture with a palette, pixel (x, y) being
// ink(x, y) (0 transparent, v the palette's colour v - 1).
template <class Ink>
Bytes palette_picture(std::uint16_t width, std::uint16_t height, const std::vector<Rgb>& colours, Ink ink) {
    BytesBuilder image;
    image.u32(IMAGE_MAGIC).u32(0).u16(0x8008).u16(static_cast<std::uint16_t>(colours.size()));

    for (const Rgb& colour : colours) {
        image.rgb(colour);
    }

    image.u16(width).u16(height).align4();

    for (std::uint16_t y = 0; y < height; ++y) {
        for (std::uint16_t x = 0; x < width; ++x) {
            image.u8(ink(x, y));
        }
    }

    image.patch_u32(4, static_cast<std::uint32_t>(image.size()));
    return image.take();
}

// The same picture as an .img file the game reads: no alignment before the
// pixels.
template <class Ink>
Bytes img_file(std::uint16_t width, std::uint16_t height, const std::vector<Rgb>& colours, Ink ink) {
    BytesBuilder image;
    image.u32(IMAGE_MAGIC).u32(0).u16(0x8008).u16(static_cast<std::uint16_t>(colours.size()));

    for (const Rgb& colour : colours) {
        image.rgb(colour);
    }

    image.u16(width).u16(height);

    for (std::uint16_t y = 0; y < height; ++y) {
        for (std::uint16_t x = 0; x < width; ++x) {
            image.u8(ink(x, y));
        }
    }

    image.patch_u32(4, static_cast<std::uint32_t>(image.size()));
    return image.take();
}

inline const Rgb SOIL_COLOUR{120, 80, 40};
inline const Rgb GRASS_COLOUR{40, 200, 60};
inline const Rgb GIRDER_COLOUR{200, 200, 210};
inline const Rgb BRIDGE_END_COLOUR{150, 100, 100};

// soil.img 4x4; grass.img 136 x 4, its pixel (128, 0) the girder colour;
// bridge.img a 64 x 8 bar; the ends 8 x 8.
inline std::vector<ArchiveRecord> level_records() {
    const auto solid = [](std::uint16_t, std::uint16_t) { return std::uint8_t{1}; };
    return {
        {"soil.img", palette_picture(4, 4, {SOIL_COLOUR}, solid)},
        {"grass.img", palette_picture(136, 4, {GRASS_COLOUR, GIRDER_COLOUR},
                                      [](std::uint16_t x, std::uint16_t y) {
                                          return static_cast<std::uint8_t>(x == 128 && y == 0 ? 2 : 1);
                                      })},
        {"bridge-l.img", palette_picture(8, 8, {BRIDGE_END_COLOUR}, solid)},
        {"bridge.img", palette_picture(64, 8, {GIRDER_COLOUR}, solid)},
        {"bridge-r.img", palette_picture(8, 8, {BRIDGE_END_COLOUR}, solid)},
    };
}

inline const Rgb TEXTURE_COLOUR{90, 60, 30};
inline const Rgb ROCK_COLOUR{70, 70, 75};

inline Bytes text_record(const std::string& text) {
    Bytes bytes;

    for (const char character : text) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    return bytes;
}

// What a generated map's theme adds: text.img 256 x 256 in two shades, and
// one object, "rock", 16 x 16, weight 1, drawn behind the terrain into the
// collision mask, resting on its bottom.
inline std::vector<ArchiveRecord> terrain_records() {
    std::vector<ArchiveRecord> records = level_records();
    records.push_back(
        {"text.img", palette_picture(256, 256, {TEXTURE_COLOUR, SOIL_COLOUR}, [](std::uint16_t x, std::uint16_t y) {
             return static_cast<std::uint8_t>(1 + (x / 16 + y / 16) % 2);
         })});
    records.push_back({"index.txt", text_record("rock\r\n")});
    records.push_back({"rock.inf", text_record("1 0 0 1 0 3\r\n")});
    records.push_back({"rock.img", palette_picture(16, 16, {ROCK_COLOUR},
                                                   [](std::uint16_t, std::uint16_t) { return std::uint8_t{1}; })});
    return records;
}

// The records without `name`, or with its picture spoilt (a bad magic).
inline std::vector<ArchiveRecord> without(std::vector<ArchiveRecord> records, const std::string& name) {
    std::erase_if(records, [&](const ArchiveRecord& record) { return record.name == name; });
    return records;
}

inline std::vector<ArchiveRecord> spoilt(std::vector<ArchiveRecord> records, const std::string& name) {
    for (ArchiveRecord& record : records) {
        if (record.name == name) {
            record.record[0] = 'X';
        }
    }

    return records;
}

inline DirArchive level_archive(const std::vector<ArchiveRecord>& records = level_records()) {
    auto archive = DirArchive::open(archive_bytes(records));
    return std::move(archive).value();
}

}  // namespace wh::assets::test
