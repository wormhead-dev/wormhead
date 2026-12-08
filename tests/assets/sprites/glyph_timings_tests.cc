// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::match_glyph_timings and static_timing on archives built here:
// which sprites the match registers, from which archive, with which frame
// limit, and how a record that does not read stops it. The installed game's
// archives are compared with WA.exe's own tables in tests/match-setup.
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/assets/sprites/sprite_table.hh>

#include <support/archive_builder.hh>
#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using wh::assets::AnimationTiming;
using wh::assets::DirArchive;
using wh::assets::GlyphTimings;
using wh::assets::SpriteError;
using wh::assets::SpritePlayback;
using wh::assets::test::archive_bytes;
using wh::assets::test::ArchiveRecord;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

// An uncompressed sprite with no colours and `frames` 1x1 frames.
Bytes sprite(std::uint32_t rate, std::uint16_t playback, std::uint16_t frames) {
    BytesBuilder record;
    record.u32(wh::assets::SPRITE_MAGIC).u32(0).u16(0x8008).u16(0);
    record.u32(rate).u16(playback).u16(1).u16(1).u16(frames).align4();

    for (std::uint16_t frame = 0; frame < frames; ++frame) {
        record.u32(0).s16(0).s16(0).s16(1).s16(1);
    }

    record.zeros(4);
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

// Too short for a sprite header.
Bytes not_a_sprite() { return {1, 2, 3, 4, 5, 6, 7, 8}; }

DirArchive archive(const std::vector<ArchiveRecord>& records) {
    auto opened = DirArchive::open(archive_bytes(records));
    REQUIRE(opened.has_value());
    return std::move(*opened);
}

// An archive whose record `name` claims to run past the end of the file.
DirArchive archive_with_record_outside(const std::vector<ArchiveRecord>& records, const std::string& name) {
    Bytes bytes = archive_bytes(records);
    const auto table = static_cast<std::size_t>(bytes[8]) | static_cast<std::size_t>(bytes[9]) << 8 |
                       static_cast<std::size_t>(bytes[10]) << 16 | static_cast<std::size_t>(bytes[11]) << 24;
    const auto found =
        std::search(bytes.begin() + static_cast<std::ptrdiff_t>(table), bytes.end(), name.begin(), name.end());
    REQUIRE(found != bytes.end());
    std::fill(found - 4, found, std::uint8_t{0x7F});
    auto opened = DirArchive::open(std::move(bytes));
    REQUIRE(opened.has_value());
    return std::move(*opened);
}

std::string gfx_file() { return std::string(wh::assets::gfx_sprites().front().file); }

std::uint16_t gfx_id() { return wh::assets::gfx_sprites().front().id; }

std::string bungee_file() { return std::string(wh::assets::bungee_sprites().front().file); }

std::uint16_t bungee_id() { return wh::assets::bungee_sprites().front().id; }

std::string water_file() { return std::string(wh::assets::water_sprites().front().file); }

std::uint16_t water_id() { return wh::assets::water_sprites().front().id; }

std::size_t registered(const GlyphTimings& timings) {
    return static_cast<std::size_t>(
        std::ranges::count_if(timings, [](const auto& timing) { return timing.has_value(); }));
}

}  // namespace

TEST_CASE("a static sprite's timing is its rate, its loop bit and its frames", "[glyph timings]") {
    wh::assets::PaletteRegistry registry(1, 255);
    const Bytes looping = sprite(0x1234, std::to_underlying(SpritePlayback::LOOP), 5);
    CHECK(wh::assets::static_timing(wh::assets::read_sprite(looping, registry).value()) ==
          AnimationTiming{.speed = 0x1234, .wraps = 1, .divisor = 5});
    // Back and forth runs through 2n - 1 frames.
    const Bytes ping_pong = sprite(7, std::to_underlying(SpritePlayback::PING_PONG), 5);
    CHECK(wh::assets::static_timing(wh::assets::read_sprite(ping_pong, registry).value()) ==
          AnimationTiming{.speed = 7, .wraps = 0, .divisor = 9});
}

TEST_CASE("the match registers cdrom.spr, the three tables and debris.spr", "[glyph timings]") {
    const DirArchive gfx =
        archive({{"cdrom.spr", sprite(3, 1, 2)}, {gfx_file(), sprite(4, 0, 3)}, {bungee_file(), sprite(5, 1, 20)}});
    const DirArchive water = archive({{water_file(), sprite(6, 2, 4)}});
    const DirArchive level = archive({{"debris.spr", sprite(8, 1, 6)}});

    const auto timings = wh::assets::match_glyph_timings({.gfx = gfx, .water = water, .level = &level}, 8);
    REQUIRE(timings.has_value());
    CHECK(registered(*timings) == 5);
    CHECK((*timings)[wh::assets::CDROM_SPRITE] == AnimationTiming{.speed = 3, .wraps = 1, .divisor = 2});
    CHECK((*timings)[gfx_id()] == AnimationTiming{.speed = 4, .wraps = 0, .divisor = 3});
    // From settings version 8 the bungee worm keeps 16 of its frames.
    CHECK((*timings)[bungee_id()] == AnimationTiming{.speed = 5, .wraps = 1, .divisor = 16});
    CHECK((*timings)[water_id()] == AnimationTiming{.speed = 6, .wraps = 0, .divisor = 7});
    CHECK((*timings)[wh::assets::DEBRIS_SPRITE] == AnimationTiming{.speed = 8, .wraps = 1, .divisor = 6});

    const auto older = wh::assets::match_glyph_timings({.gfx = gfx, .water = water}, 7);
    REQUIRE(older.has_value());
    CHECK((*older)[bungee_id()] == AnimationTiming{.speed = 5, .wraps = 1, .divisor = 20});
    CHECK_FALSE((*older)[wh::assets::DEBRIS_SPRITE].has_value());
}

TEST_CASE("a sprite an archive lacks is left out", "[glyph timings]") {
    const DirArchive empty = archive({});
    const auto timings = wh::assets::match_glyph_timings({.gfx = empty, .water = empty, .level = &empty}, 8);
    REQUIRE(timings.has_value());
    CHECK(registered(*timings) == 0);
}

TEST_CASE("a registered record that does not read stops the registration with its id", "[glyph timings]") {
    const DirArchive empty = archive({});
    const auto fails = [&](const DirArchive& gfx, const DirArchive& water, const DirArchive* level, std::uint16_t id,
                           SpriteError error) {
        const auto timings = wh::assets::match_glyph_timings({.gfx = gfx, .water = water, .level = level}, 8);
        REQUIRE_FALSE(timings.has_value());
        CHECK(timings.error().id == id);
        CHECK(timings.error().error == error);
    };
    fails(archive({{"cdrom.spr", not_a_sprite()}}), empty, nullptr, wh::assets::CDROM_SPRITE, SpriteError::TRUNCATED);
    fails(archive_with_record_outside({{"cdrom.spr", sprite(1, 0, 1)}}, "cdrom.spr"), empty, nullptr,
          wh::assets::CDROM_SPRITE, SpriteError::TRUNCATED);
    fails(archive({{gfx_file(), not_a_sprite()}}), empty, nullptr, gfx_id(), SpriteError::TRUNCATED);
    fails(archive_with_record_outside({{gfx_file(), sprite(1, 0, 1)}}, gfx_file()), empty, nullptr, gfx_id(),
          SpriteError::TRUNCATED);
    fails(archive({{bungee_file(), not_a_sprite()}}), empty, nullptr, bungee_id(), SpriteError::TRUNCATED);
    fails(empty, archive({{water_file(), not_a_sprite()}}), nullptr, water_id(), SpriteError::TRUNCATED);
    const DirArchive broken_level = archive({{"debris.spr", not_a_sprite()}});
    fails(empty, empty, &broken_level, wh::assets::DEBRIS_SPRITE, SpriteError::TRUNCATED);
    const DirArchive outside_level = archive_with_record_outside({{"debris.spr", sprite(1, 0, 1)}}, "debris.spr");
    fails(empty, empty, &outside_level, wh::assets::DEBRIS_SPRITE, SpriteError::TRUNCATED);
}
