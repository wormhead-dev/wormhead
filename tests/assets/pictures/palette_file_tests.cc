// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::palette_file: entries from offset 24 whatever the file says,
// ranges, short files and the strict screen palette.
#include <wh/assets/pictures/palette_file.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::assets::PaletteFileEntry;
using wh::assets::PaletteFileError;
using wh::assets::Rgb;
using wh::assets::ScreenPaletteError;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

// A RIFF "PAL " file with `count` entries, entry i = (i, 2i, 3i, 0).
Bytes riff_palette(std::uint16_t count) {
    BytesBuilder file;
    file.text("RIFF").u32(0).text("PAL data").u32(4u + 4u * count).u16(0x300).u16(count);

    for (std::uint16_t index = 0; index < count; ++index) {
        file.u8(static_cast<std::uint8_t>(index))
            .u8(static_cast<std::uint8_t>(2 * index))
            .u8(static_cast<std::uint8_t>(3 * index))
            .u8(0);
    }

    file.patch_u32(4, static_cast<std::uint32_t>(file.size() - 8));
    return file.take();
}

}  // namespace

TEST_CASE("a palette is read from offset 24, entry by entry", "[palette_file]") {
    const auto read = wh::assets::read_palette_file(riff_palette(256));
    REQUIRE(read.has_value());
    CHECK(read->first == 0);
    CHECK(read->last == 255);
    REQUIRE(read->entries[100].has_value());
    CHECK(read->entries[100].value() == PaletteFileEntry{Rgb{100, 200, 44}, 0});
    const auto colours = wh::assets::read_screen_palette(riff_palette(256));
    REQUIRE(colours.has_value());
    CHECK((*colours)[3] == Rgb{3, 6, 9});
}

TEST_CASE("a short palette leaves the rest to the caller", "[palette_file]") {
    const auto two = wh::assets::read_palette_file(riff_palette(2));
    REQUIRE(two.has_value());
    CHECK(two->entries[1].value() == PaletteFileEntry{Rgb{1, 2, 3}, 0});
    CHECK_FALSE(two->entries[2].has_value());
    CHECK(two->partial_entry_bytes == 0);
    CHECK(wh::assets::read_screen_palette(riff_palette(2)).error() == ScreenPaletteError::SHORT_FILE);
    CHECK(wh::assets::read_screen_palette(Bytes{}).error() == ScreenPaletteError::SHORT_FILE);

    Bytes cut = riff_palette(2);
    cut.push_back(9);
    cut.push_back(8);
    const auto partial = wh::assets::read_palette_file(cut);
    REQUIRE(partial.has_value());
    CHECK(partial->partial_entry_bytes == 2);
    CHECK_FALSE(partial->entries[2].has_value());
}

TEST_CASE("a range reads only its entries, from their own offsets", "[palette_file]") {
    const auto water = wh::assets::read_palette_file(riff_palette(256), 0x78, 0x7F);
    REQUIRE(water.has_value());
    CHECK_FALSE(water->entries[0x77].has_value());
    CHECK(water->entries[0x78].value() == PaletteFileEntry{Rgb{0x78, 0xF0, 0x68}, 0});
    CHECK(water->entries[0x7F].has_value());
    CHECK_FALSE(water->entries[0x80].has_value());
    const auto clamped = wh::assets::read_palette_file(riff_palette(256), 0, 0x100);
    REQUIRE(clamped.has_value());
    CHECK(clamped->last == 255);
    CHECK(wh::assets::read_palette_file(riff_palette(256), 5, 4).error() == PaletteFileError::BAD_RANGE);
    CHECK(wh::assets::read_palette_file(riff_palette(256), -1, 4).error() == PaletteFileError::BAD_RANGE);
}

TEST_CASE("nothing of the RIFF structure is checked", "[palette_file]") {
    Bytes junk(24 + 1024, 0x11);
    const auto colours = wh::assets::read_screen_palette(junk);
    REQUIRE(colours.has_value());
    CHECK((*colours)[255] == Rgb{0x11, 0x11, 0x11});
}
