// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_device_sprite: black colours become the colour key, the
// frames' pixels follow the table in order, only whole groups of four pixels
// per row are mapped, and every error.
#include <wh/assets/sprites/device_sprite.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::DeviceSpriteError;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::BytesBuilder;

namespace {

const Rgb RED{200, 10, 20};
const Rgb BLACK{0, 0, 0};
const Rgb GREEN{30, 200, 40};

// Red, black and green; three frames: 5x2, an empty one, 2x1.
BytesBuilder sprite(std::int16_t frame_count = 3) {
    BytesBuilder record;
    record.u32(0x1A525053).u32(0).u16(0x8008).u16(3).rgb(RED).rgb(BLACK).rgb(GREEN);
    record.u32(7).u16(1).s16(9).s16(5).s16(frame_count).align4();
    record.u32(99).s16(0).s16(0).s16(5).s16(2);
    record.u32(99).s16(1).s16(1).s16(1).s16(3);
    record.u32(99).s16(2).s16(0).s16(4).s16(1);
    record.bytes({1, 2, 3, 0, 1, 2, 2, 1, 3, 1});
    record.bytes({3, 1});
    return record;
}

}  // namespace

TEST_CASE("a device sprite maps whole groups of four and keeps black as the key", "[device sprite]") {
    PaletteRegistry registry(1, 254);
    const auto read = wh::assets::read_device_sprite(sprite().take(), registry);
    REQUIRE(read.has_value());
    CHECK(read->header == 7);
    CHECK(read->playback == 1);
    CHECK(read->width == 9);
    CHECK(read->height == 5);
    CHECK(read->frame_count == 3);
    REQUIRE(read->frames.size() == 3);
    // Red took index 1, green 2; black took none.
    CHECK(registry.added().size() == 2);
    CHECK(read->frames[0].pixels == std::vector<std::uint8_t>{1, 0, 2, 0, 1, 0, 0, 1, 2, 1});
    CHECK(read->frames[1].pixels.empty());
    CHECK(read->frames[1].width() == 0);
    // Two pixels wide: no whole group, so the file's values stay.
    CHECK(read->frames[2].pixels == std::vector<std::uint8_t>{3, 1});
    CHECK(read->frames[2].height() == 1);
}

TEST_CASE("a negative frame count reads no frames", "[device sprite]") {
    PaletteRegistry registry(1, 254);
    const auto read = wh::assets::read_device_sprite(sprite(-2).take(), registry);
    REQUIRE(read.has_value());
    CHECK(read->frame_count == -2);
    CHECK(read->frames.empty());
}

TEST_CASE("a device sprite that does not read says why", "[device sprite]") {
    const auto error = [](const std::vector<std::uint8_t>& record) {
        PaletteRegistry registry(1, 254);
        return wh::assets::read_device_sprite(record, registry).error();
    };
    const std::vector<std::uint8_t> whole = sprite().take();

    // Cut anywhere: every field, colour, frame entry and pixel row runs short.
    for (std::size_t cut = 0; cut < whole.size(); ++cut) {
        CHECK(error(std::vector<std::uint8_t>(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(cut))) ==
              DeviceSpriteError::TRUNCATED);
    }

    BytesBuilder large;
    large.u32(0).u32(0).u16(0).u16(243).zeros((std::size_t{243} * 3) + 64);
    CHECK(error(large.get()) == DeviceSpriteError::PALETTE_TOO_LARGE);
    BytesBuilder fits;
    fits.u32(0).u32(0).u16(0).u16(242).zeros(std::size_t{242} * 3).u32(0).u16(0).s16(0).s16(0).s16(0).align4();
    PaletteRegistry registry(1, 254);
    CHECK(wh::assets::read_device_sprite(fits.get(), registry).has_value());

    for (const std::int16_t right : {std::int16_t{2}, std::int16_t{6}}) {
        BytesBuilder negative;
        negative.u32(0).u32(0).u16(0).u16(0).u32(0).u16(0).s16(1).s16(1).s16(1).align4();
        negative.u32(0).s16(4).s16(2).s16(right).s16(0);
        CHECK(error(negative.get()) == DeviceSpriteError::NEGATIVE_FRAME_SIZE);
    }
}

TEST_CASE("a colour with only its red at 0 is not black, and a frame with no height is empty", "[device sprite]") {
    BytesBuilder record;
    record.u32(0).u32(0).u16(0).u16(2).rgb({0, 5, 0}).rgb({0, 0, 5});
    record.u32(0).u16(0).s16(4).s16(1).s16(2).align4();
    record.u32(0).s16(0).s16(0).s16(4).s16(1);
    record.u32(0).s16(0).s16(1).s16(4).s16(1);
    record.bytes({1, 2, 0, 0});
    PaletteRegistry registry(1, 254);
    const auto read = wh::assets::read_device_sprite(record.get(), registry);
    REQUIRE(read.has_value());
    CHECK(read->frames[0].pixels == std::vector<std::uint8_t>{1, 2, 0, 0});
    CHECK(read->frames[1].pixels.empty());
}
