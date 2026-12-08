// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_sprite: uncompressed and compressed records, the
// in-place index table and its quirks, blend ranges, frame choice by phase
// and every error.
#include <wh/assets/sprites/sprite.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::FrameRounding;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::Sprite;
using wh::assets::SpriteError;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

constexpr std::uint16_t RAW_FLAGS = 0x8008;
constexpr std::uint16_t COMPRESSED_FLAGS = 0xC008;

const Rgb RED{200, 10, 20};
const Rgb GREEN{30, 200, 40};
const Rgb BLUE{50, 60, 200};

struct FrameSpec {
    std::uint32_t offset;
    std::int16_t left, top, right, bottom;
};

// The fields after the colours (and slots) up to the frame table.
void frame_header(BytesBuilder& record, std::uint16_t playback, std::uint16_t frame_count_word,
                  const std::vector<FrameSpec>& frames) {
    record.u32(0x1234).u16(playback).u16(4).u16(2).u16(frame_count_word).align4();

    for (const FrameSpec& frame : frames) {
        record.u32(frame.offset).s16(frame.left).s16(frame.top).s16(frame.right).s16(frame.bottom);
    }
}

// An uncompressed sprite with red and green, frames 2x2 at 0 and 3x1 at 4.
// The colours end at 18, the header at 30, the frame table runs 32 to 56.
BytesBuilder raw_sprite(std::vector<std::uint8_t> pixels = {1, 2, 0, 1, 2, 5, 1, 0}) {
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(2).rgb(RED).rgb(GREEN);
    frame_header(record, 0, 2, {{0, 0, 0, 2, 2}, {4, 1, 1, 4, 2}});
    record.bytes(pixels);
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record;
}

constexpr std::size_t RAW_PIXEL_AREA = 56;

// A compressed sprite with red, one slot of `decoded_size` pixels and two
// frames: 2x1 at 0 and 2x2 at 2. Colours end at 15, the slot count at 17,
// the slot table runs 20 to 32, the header 32 to 44, frames 44 to 68.
BytesBuilder compressed_sprite(std::vector<std::uint8_t> stream = {0x01, 0x00, 0x01, 0x01, 0x00, 0x01, 0x80, 0x00},
                               std::uint32_t decoded_size = 6, std::uint32_t frame1_offset = 2,
                               std::uint32_t slot_offset = 0) {
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(COMPRESSED_FLAGS).u16(1).rgb(RED);
    record.u16(1).align4().u32(slot_offset).u32(0).u32(decoded_size);
    frame_header(record, 1, 2, {{0, 0, 0, 2, 1}, {frame1_offset, 0, 0, 2, 2}});
    record.bytes(stream);
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record;
}

Sprite read(const Bytes& record, PaletteRegistry& registry) {
    auto sprite = wh::assets::read_sprite(record, registry);
    REQUIRE(sprite.has_value());
    return std::move(*sprite);
}

Bytes frame_pixels(const Sprite& sprite, std::size_t index) {
    const auto frame = sprite.frame(index);
    REQUIRE(frame.has_value());
    CHECK(frame->pixels.size() == static_cast<std::size_t>(frame->width * frame->height));
    return frame->pixels;
}

void check_read_error(const Bytes& record, SpriteError error) {
    PaletteRegistry registry(1, 254);
    const auto sprite = wh::assets::read_sprite(record, registry);
    REQUIRE_FALSE(sprite.has_value());
    CHECK(sprite.error() == error);
}

void check_frame_error(const Bytes& record, std::size_t index, SpriteError error) {
    PaletteRegistry registry(1, 254);
    const Sprite sprite = read(record, registry);
    const auto frame = sprite.frame(index);
    REQUIRE_FALSE(frame.has_value());
    CHECK(frame.error() == error);
}

// A sprite with `frames` frames and the given playback, for frame choice.
Sprite choice_sprite(std::uint16_t playback, std::uint16_t frame_count_word) {
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(0);
    record.u32(0).u16(playback).u16(1).u16(1).u16(frame_count_word).align4();
    std::size_t frames = frame_count_word;

    if ((frame_count_word & 0x8000) != 0) {
        frames = 1;
    }

    for (std::size_t frame = 0; frame < frames; ++frame) {
        record.u32(0).s16(0).s16(0).s16(1).s16(1);
    }

    record.zeros(4);
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    PaletteRegistry registry(1, 254);
    return read(record.take(), registry);
}

}  // namespace

TEST_CASE("an uncompressed sprite maps its pixels through the in-place index table", "[sprite]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(BLUE) == 1);
    const Bytes record = raw_sprite().take();
    const Sprite sprite = read(record, registry);
    CHECK_FALSE(sprite.compressed());
    CHECK(sprite.flags() == RAW_FLAGS);
    CHECK(sprite.size_field() == record.size());
    CHECK(sprite.animation_rate() == 0x1234);
    CHECK(sprite.playback() == 0);
    CHECK(sprite.width() == 4);
    CHECK(sprite.height() == 2);
    CHECK(sprite.frame_count_word() == 2);
    CHECK_FALSE(sprite.has_blend());
    CHECK(sprite.palette().size() == 2);
    CHECK(sprite.palette()[1] == GREEN);
    CHECK(sprite.slots().empty());
    CHECK(sprite.frame_table_offset() == 32);
    CHECK(sprite.pixel_area_offset() == RAW_PIXEL_AREA);
    REQUIRE(sprite.frames().size() == 2);
    CHECK(sprite.frames()[1].pixel_offset == 4);
    CHECK(sprite.frames()[1].width() == 3);
    CHECK(sprite.frames()[1].height() == 1);
    // red and green were new: 2 and 3. The table starts with 0 at byte 10.
    CHECK(sprite.index_table()[0] == 0);
    CHECK(sprite.index_table()[1] == 2);
    CHECK(sprite.index_table()[2] == 3);
    CHECK(sprite.record().size() == record.size());
    CHECK(frame_pixels(sprite, 0) == Bytes{2, 3, 0, 2});
    // Pixel 5 is above the colour count: it maps to record byte 15, green's red.
    CHECK(frame_pixels(sprite, 1) == Bytes{3, 30, 2});
    CHECK(sprite.record()[RAW_PIXEL_AREA + 7] == 0);
}

TEST_CASE("pixels past the last whole group of four stay unmapped", "[sprite]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(BLUE) == 1);
    // The size field covers 7 pixel bytes: one group of four is mapped.
    const Bytes record = raw_sprite().patch_u32(4, RAW_PIXEL_AREA + 7).take();
    const Sprite sprite = read(record, registry);
    CHECK(frame_pixels(sprite, 0) == Bytes{2, 3, 0, 2});
    CHECK(frame_pixels(sprite, 1) == Bytes{2, 5, 1});
}

TEST_CASE("over 255 colours write the index table on past its end", "[sprite]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(300);

    for (unsigned colour = 0; colour < 300; ++colour) {
        record.rgb(Rgb{static_cast<std::uint8_t>(colour), static_cast<std::uint8_t>(colour >> 8), 7});
    }

    frame_header(record, 0, 1, {{0, 0, 0, 1, 1}});
    record.bytes({255, 0, 0, 0});
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    const Sprite sprite = read(record.take(), registry);
    CHECK(sprite.index_table()[254] == 254);
    CHECK(sprite.index_table()[255] == wh::assets::FULL_REGISTRY_INDEX);
    CHECK(sprite.record()[10 + 300] == wh::assets::FULL_REGISTRY_INDEX);
    CHECK(frame_pixels(sprite, 0) == Bytes{wh::assets::FULL_REGISTRY_INDEX});
    CHECK(registry.free_count() == 0);
}

TEST_CASE("a compressed sprite decodes each frame from its slot", "[sprite]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(BLUE) == 1);
    const Sprite sprite = read(compressed_sprite().take(), registry);
    CHECK(sprite.compressed());
    CHECK(sprite.playback() == 1);
    CHECK(sprite.slot_table_offset() == 20);
    CHECK(sprite.frame_table_offset() == 44);
    CHECK(sprite.pixel_area_offset() == 68);
    REQUIRE(sprite.slots().size() == 1);
    CHECK(sprite.slots()[0].decoded_size == 6);
    // red is 2; the stream's literals 1 0 1 1 0 1 go through the table.
    CHECK(frame_pixels(sprite, 0) == Bytes{2, 0});
    CHECK(frame_pixels(sprite, 1) == Bytes{2, 2, 0, 2});
}

TEST_CASE("a compressed frame's slot is its offset's signed top byte", "[sprite]") {
    check_frame_error(compressed_sprite({0x01, 0x80, 0x00}, 6, 0xFF000000).take(), 1, SpriteError::SLOT_OUT_OF_RANGE);
    check_frame_error(compressed_sprite({0x01, 0x80, 0x00}, 6, 0x01000000).take(), 1, SpriteError::SLOT_OUT_OF_RANGE);
}

TEST_CASE("compressed slot failures", "[sprite]") {
    check_frame_error(compressed_sprite({0x01, 0x01, 0x01}).take(), 0, SpriteError::TRUNCATED_SLOT);
    check_frame_error(compressed_sprite({0x88, 0x00, 0x80, 0x00}).take(), 0, SpriteError::SLOT_COPY_BEFORE_START);
    check_frame_error(compressed_sprite({0x01, 0x01, 0x01, 0x80, 0x00}, 2).take(), 0, SpriteError::SLOT_OVERFLOW);
    check_frame_error(compressed_sprite({0x01, 0x80, 0x00}, 6, 2, 100).take(), 0, SpriteError::SLOT_OUTSIDE_RECORD);
    // The slot decodes to 6 pixels; frame 1 wants 4 from offset 5, then from 7.
    check_frame_error(compressed_sprite({0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x80, 0x00}, 6, 5).take(), 1,
                      SpriteError::FRAME_OUTSIDE_PIXELS);
    check_frame_error(compressed_sprite({0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x80, 0x00}, 6, 7).take(), 1,
                      SpriteError::FRAME_OUTSIDE_PIXELS);
}

TEST_CASE("uncompressed frame failures", "[sprite]") {
    check_frame_error(raw_sprite().take(), 2, SpriteError::FRAME_OUT_OF_RANGE);
    BytesBuilder backwards;
    backwards.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(0);
    frame_header(backwards, 0, 2, {{0, 2, 0, 1, 1}, {0, 0, 2, 1, 1}});
    backwards.zeros(4).patch_u32(4, static_cast<std::uint32_t>(backwards.size()));
    check_frame_error(backwards.get(), 0, SpriteError::NEGATIVE_FRAME_SIZE);
    check_frame_error(backwards.get(), 1, SpriteError::NEGATIVE_FRAME_SIZE);
    BytesBuilder outside;
    outside.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(0);
    frame_header(outside, 0, 1, {{2, 0, 0, 2, 2}});
    outside.zeros(4).patch_u32(4, static_cast<std::uint32_t>(outside.size()));
    check_frame_error(outside.get(), 0, SpriteError::FRAME_OUTSIDE_PIXELS);
    BytesBuilder far_away;
    far_away.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(0);
    frame_header(far_away, 0, 1, {{0xFFFFFFF0, 0, 0, 1, 1}});
    far_away.zeros(4).patch_u32(4, static_cast<std::uint32_t>(far_away.size()));
    check_frame_error(far_away.get(), 0, SpriteError::FRAME_OUTSIDE_PIXELS);
}

TEST_CASE("an empty frame has no pixels", "[sprite]") {
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).u16(0);
    frame_header(record, 0, 1, {{0, 3, 3, 3, 9}});
    record.zeros(4).patch_u32(4, static_cast<std::uint32_t>(record.size()));
    PaletteRegistry registry(1, 254);
    const Sprite sprite = read(record.take(), registry);
    CHECK(frame_pixels(sprite, 0).empty());
}

TEST_CASE("the remapped area must hold a whole group inside the record", "[sprite]") {
    check_read_error(raw_sprite().patch_u32(4, RAW_PIXEL_AREA + 3).take(), SpriteError::REMAPPED_AREA_INVALID);
    check_read_error(raw_sprite().patch_u32(4, RAW_PIXEL_AREA - 1).take(), SpriteError::REMAPPED_AREA_INVALID);
    check_read_error(raw_sprite().patch_u32(4, RAW_PIXEL_AREA + 12).take(), SpriteError::REMAPPED_AREA_INVALID);
}

TEST_CASE("a truncated record fails, after adding the colours it read", "[sprite]") {
    check_read_error({}, SpriteError::TRUNCATED);
    check_read_error(BytesBuilder().u32(wh::assets::SPRITE_MAGIC).u32(0).u16(RAW_FLAGS).get(), SpriteError::TRUNCATED);
    const Bytes whole = raw_sprite().take();
    PaletteRegistry registry(1, 254);
    const auto sprite = wh::assets::read_sprite(std::span(whole).first(40), registry);
    REQUIRE_FALSE(sprite.has_value());
    CHECK(sprite.error() == SpriteError::TRUNCATED);
    CHECK(registry.added().size() == 2);

    // Every shorter prefix fails too.
    for (std::size_t size = 0; size < RAW_PIXEL_AREA; ++size) {
        check_read_error(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)),
                         SpriteError::TRUNCATED);
    }

    const Bytes compressed = compressed_sprite().take();

    for (std::size_t size = 0; size < 68; ++size) {
        check_read_error(Bytes(compressed.begin(), compressed.begin() + static_cast<std::ptrdiff_t>(size)),
                         SpriteError::TRUNCATED);
    }
}

TEST_CASE("a blend sprite has one frame and a blend range", "[sprite]") {
    const Sprite sprite = choice_sprite(0, 0x8000 | (3 << 8) | 7);
    CHECK(sprite.has_blend());
    CHECK(sprite.frames().size() == 1);
    CHECK(sprite.blend_start() == 3 * 2048);
    CHECK(sprite.blend_end() == 7 * 2048);
    CHECK(sprite.frame_for_phase(0x8000, FrameRounding::TRUNCATE).blend == 6144 + 4096);
    CHECK(sprite.frame_for_phase(0x8000, FrameRounding::ROUND).frame == 0);
    const Sprite falling = choice_sprite(0, 0x8000 | (7 << 8) | 3);
    CHECK(falling.frame_for_phase(0x4000, FrameRounding::TRUNCATE).blend == 14336 - 2048);
}

TEST_CASE("a phase picks a frame, clamped, wrapped or bounced", "[sprite]") {
    const Sprite once = choice_sprite(0, 4);
    CHECK(once.frame_for_phase(0, FrameRounding::TRUNCATE).frame == 0);
    CHECK(once.frame_for_phase(0x3FFF, FrameRounding::TRUNCATE).frame == 0);
    CHECK(once.frame_for_phase(0x4000, FrameRounding::TRUNCATE).frame == 1);
    CHECK(once.frame_for_phase(0xFFFF, FrameRounding::TRUNCATE).frame == 3);
    CHECK(once.frame_for_phase(0x10000, FrameRounding::TRUNCATE).frame == 3);
    CHECK(once.frame_for_phase(-5, FrameRounding::TRUNCATE).frame == 0);
    CHECK(once.frame_for_phase(0x3FFF, FrameRounding::ROUND).frame == 1);
    CHECK(once.frame_for_phase(0xF000, FrameRounding::ROUND).frame == 0);
    CHECK(once.frame_for_phase(0x4000, FrameRounding::TRUNCATE).blend == 0);

    const Sprite looping = choice_sprite(1, 4);
    CHECK(looping.frame_for_phase(0x14000, FrameRounding::TRUNCATE).frame == 1);
    CHECK(looping.frame_for_phase(-0x4000, FrameRounding::TRUNCATE).frame == 3);

    const Sprite bouncing = choice_sprite(3, 4);
    CHECK(bouncing.frame_for_phase(0x4000, FrameRounding::TRUNCATE).frame == 2);
    CHECK(bouncing.frame_for_phase(0x8000, FrameRounding::TRUNCATE).frame == 3);
    CHECK(bouncing.frame_for_phase(0xC000, FrameRounding::TRUNCATE).frame == 1);

    const Sprite bouncing_once = choice_sprite(2, 4);
    CHECK(bouncing_once.frame_for_phase(0x20000, FrameRounding::TRUNCATE).frame == 0);
}

TEST_CASE("a registration's frame limit lowers the frames a phase runs through", "[sprite]") {
    Sprite sprite = choice_sprite(0, 4);
    CHECK(sprite.frame_count() == 4);
    sprite.limit_frame_count(0);
    sprite.limit_frame_count(9);
    CHECK(sprite.frame_count() == 4);
    sprite.limit_frame_count(2);
    CHECK(sprite.frame_count() == 2);
    CHECK(sprite.frames().size() == 4);
    CHECK(sprite.frame_for_phase(0xFFFF, FrameRounding::TRUNCATE).frame == 1);
    CHECK(choice_sprite(0, 0x8000 | 0x0102).frame_count() == 1);
}
