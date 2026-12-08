// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's sprite registration: a sprite read with its colours added to
// the bank, kept under its number; the tables' fallbacks; the surface
// sprites.
#include <wh/renderer/art/match_sprites.hh>

#include <support/sprite_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <variant>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::SpriteTableEntry;
using wh::renderer::SpriteKind;
using wh::renderer::SpriteSet;
using wh::renderer::testing::FrameRecord;
using wh::renderer::testing::sprite_record;
using wh::renderer::testing::test_archive;

namespace {

// A sprite of two 2 by 1 frames, pixels 1..4.
std::vector<std::uint8_t> two_frames(std::uint32_t pixel_shift = 0) {
    return sprite_record(2, 1,
                         {FrameRecord{.right = 2, .bottom = 1, .pixels = {1, 2}},
                          FrameRecord{.right = 2, .bottom = 1, .pixels = {3, 4}}},
                         0, pixel_shift);
}

wh::assets::DirArchive archive() {
    return test_archive({{.name = "a.spr", .record = two_frames()},
                         {.name = "b.spr", .record = two_frames()},
                         {.name = "bad.spr", .record = {1, 2, 3, 4}},
                         {.name = "shifted.spr", .record = two_frames(1000)},
                         {.name = "past.spr", .record = two_frames(), .extra_size = 0x100000}});
}

}  // namespace

TEST_CASE("a sprite registers under its number with its colours in the bank", "[match-sprites]") {
    const auto files = archive();
    SpriteSet sprites;
    PaletteRegistry bank(1, 105);
    CHECK(wh::renderer::register_static_sprite(sprites, 5, files, "missing.spr|a.spr", bank) == true);
    CHECK(sprites.kind(5) == SpriteKind::STATIC);
    CHECK(bank.added().size() == 9);
    const auto frame = sprites.static_frame(5, 0);
    REQUIRE(frame.has_value());
    CHECK(frame.value().pixels.width == 2);

    // An id already registered reads nothing and adds no colours.
    PaletteRegistry other(1, 105);
    CHECK(wh::renderer::register_static_sprite(sprites, 5, files, "b.spr", other) == false);
    CHECK(other.added().empty());
    // A name the archive lacks registers nothing.
    CHECK(wh::renderer::register_static_sprite(sprites, 6, files, "missing.spr", other) == false);
    CHECK(sprites.kind(6) == SpriteKind::NONE);
}

TEST_CASE("a registration's frame limit and rounding", "[match-sprites]") {
    const auto files = archive();
    SpriteSet sprites;
    PaletteRegistry bank(1, 105);
    CHECK(wh::renderer::register_static_sprite(sprites, 7, files, "a.spr", bank, {.frame_limit = 1, .flags = 1}) ==
          true);
    // One frame left: every phase picks it.
    CHECK(sprites.static_frame(7, 0x8000).value().pixels.pixels.front() ==
          sprites.static_frame(7, 0).value().pixels.pixels.front());
}

TEST_CASE("a record that does not register stops with its number and why", "[match-sprites]") {
    const auto files = archive();
    SpriteSet sprites;
    PaletteRegistry bank(1, 105);
    const auto bad = wh::renderer::register_static_sprite(sprites, 8, files, "bad.spr", bank);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().id == 8);
    CHECK(std::holds_alternative<wh::assets::SpriteError>(bad.error().error));
    const auto shifted = wh::renderer::register_static_sprite(sprites, 9, files, "shifted.spr", bank);
    REQUIRE_FALSE(shifted.has_value());
    CHECK(std::holds_alternative<wh::assets::SpriteError>(shifted.error().error));
    const auto past = wh::renderer::register_static_sprite(sprites, 10, files, "past.spr", bank);
    REQUIRE_FALSE(past.has_value());
    CHECK(std::holds_alternative<wh::assets::RecordError>(past.error().error));
    const auto beyond = wh::renderer::register_static_sprite(sprites, 0x400, files, "a.spr", bank);
    REQUIRE_FALSE(beyond.has_value());
    CHECK(std::holds_alternative<wh::renderer::SpriteSetError>(beyond.error().error));
}

TEST_CASE("a table tries an entry's fallback when its file registers nothing", "[match-sprites]") {
    const auto files = archive();
    const std::array<SpriteTableEntry, 3> table{{{.id = 20, .file = "missing.spr", .fallback = "a.spr"},
                                                 {.id = 21, .file = "b.spr", .fallback = "bad.spr"},
                                                 {.id = 22, .file = "missing.spr", .fallback = {}}}};
    SpriteSet sprites;
    PaletteRegistry bank(1, 105);
    REQUIRE(wh::renderer::register_sprite_table(sprites, table, files, bank).has_value());
    CHECK(sprites.kind(20) == SpriteKind::STATIC);
    CHECK(sprites.kind(21) == SpriteKind::STATIC);  // its fallback is never read
    CHECK(sprites.kind(22) == SpriteKind::NONE);

    // A frame limit for the whole table (the bungee worm's).
    SpriteSet limited;
    REQUIRE(wh::renderer::register_sprite_table(limited, table, files, bank, 1).has_value());
    CHECK(limited.kind(20) == SpriteKind::STATIC);
}

TEST_CASE("a table stops at a file or a fallback that fails", "[match-sprites]") {
    const auto files = archive();
    PaletteRegistry bank(1, 105);
    const std::array<SpriteTableEntry, 1> bad_file{{{.id = 30, .file = "bad.spr", .fallback = "a.spr"}}};
    SpriteSet first;
    CHECK(wh::renderer::register_sprite_table(first, bad_file, files, bank).error().id == 30);
    const std::array<SpriteTableEntry, 1> bad_fallback{{{.id = 31, .file = "missing.spr", .fallback = "bad.spr"}}};
    SpriteSet second;
    CHECK(wh::renderer::register_sprite_table(second, bad_fallback, files, bank).error().id == 31);
}

TEST_CASE("a surface sprite registers once, as the device table keeps it", "[match-sprites]") {
    const auto files = archive();
    SpriteSet sprites;
    PaletteRegistry bank(106, 137);
    CHECK(wh::renderer::register_surface_sprite(sprites, 620, files, "missing.spr|a.spr", bank) == true);
    CHECK(sprites.kind(620) == SpriteKind::DEVICE);
    CHECK_FALSE(bank.added().empty());
    CHECK(wh::renderer::register_surface_sprite(sprites, 620, files, "b.spr", bank) == false);
    CHECK(wh::renderer::register_surface_sprite(sprites, 621, files, "missing.spr", bank) == false);
    const auto bad = wh::renderer::register_surface_sprite(sprites, 622, files, "bad.spr", bank);
    REQUIRE_FALSE(bad.has_value());
    CHECK(std::holds_alternative<wh::assets::DeviceSpriteError>(bad.error().error));
    const auto past = wh::renderer::register_surface_sprite(sprites, 623, files, "past.spr", bank);
    REQUIRE_FALSE(past.has_value());
    CHECK(std::holds_alternative<wh::assets::RecordError>(past.error().error));
    const auto beyond = wh::renderer::register_surface_sprite(sprites, 0x400, files, "a.spr", bank);
    REQUIRE_FALSE(beyond.has_value());
    CHECK(std::holds_alternative<wh::renderer::SpriteSetError>(beyond.error().error));
}
