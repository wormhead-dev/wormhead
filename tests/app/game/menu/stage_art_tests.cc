// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/stage_art.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <support/archive_builder.hh>
#include <support/menu_stage_files.hh>
#include <support/sprite_record.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using wh::assets::DirArchive;
using wh::assets::FrameRounding;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::ArchiveRecord;
using wh::game::stage_island;
using wh::game::stage_phase;
using wh::game::stage_sprite;
using wh::game::StageIsland;
using wh::game::StageSprite;
using wh::ids::Sprite;
using wh::testing::STAGE_ROCK;
using wh::testing::STAGE_TURF;
using wh::testing::STAGE_UNDERSIDE;

namespace {

constexpr std::int32_t WIDTH = 240;
constexpr std::int32_t HEIGHT = 88;
constexpr std::int32_t GROUND = 46;
// A bank as a match's landscape has: some of the palette, never index 0.
constexpr std::uint8_t BANK_FIRST = 10;
constexpr std::uint8_t BANK_LAST = 120;
constexpr std::uint8_t CLEAR = 0;

DirArchive archive_of(const std::vector<ArchiveRecord>& records) {
    auto archive = DirArchive::open(wh::assets::test::archive_bytes(records));
    REQUIRE(archive.has_value());
    return std::move(*archive);
}

std::uint8_t pixel(const StageIsland& island, std::int32_t x, std::int32_t y) {
    return island.picture.pixels.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(island.picture.stride)) +
                                    static_cast<std::size_t>(x));
}

// The island's pixels in `colour`, by the bank that read it.
std::size_t count(const StageIsland& island, const PaletteRegistry& bank, Rgb colour) {
    return static_cast<std::size_t>(std::ranges::count_if(
        island.picture.pixels, [&](std::uint8_t index) { return index != CLEAR && bank.colour(index) == colour; }));
}

}  // namespace

TEST_CASE("a stage sprite is how its file in the Gfx archive plays", "[game]") {
    const DirArchive gfx = archive_of(wh::testing::stage_gfx_records(wh::testing::stage_sprite_files()));

    const auto rest = stage_sprite(gfx, Sprite::WBRTH1);
    REQUIRE(rest.has_value());
    CHECK(rest.value().rate == wh::testing::STAGE_SPRITE_RATE);
    CHECK(rest.value().loops);
    CHECK(rest.value().there_and_back);
    CHECK(rest.value().frames == 4);

    const auto aim = stage_sprite(gfx, Sprite::WBAZ);
    REQUIRE(aim.has_value());
    CHECK_FALSE(aim.value().loops);
    CHECK_FALSE(aim.value().there_and_back);
    CHECK(aim.value().frames == 32);
}

TEST_CASE("a sprite the archive hasn't, or that doesn't read, is no stage sprite", "[game]") {
    const DirArchive gfx =
        archive_of({{"wbrth1.spr", {1, 2, 3, 4}}, {"wbaz.spr", wh::renderer::testing::sprite_record(8, 8, {})}});

    // Not in the archive, not a sprite, and a sprite without a frame.
    CHECK_FALSE(stage_sprite(gfx, Sprite::WWINNER));
    CHECK_FALSE(stage_sprite(gfx, Sprite::WBRTH1));
    CHECK_FALSE(stage_sprite(gfx, Sprite::WBAZ));
    // No sprite the Gfx table lists.
    CHECK_FALSE(stage_sprite(gfx, static_cast<Sprite>(0)));
}

TEST_CASE("a stage sprite's phase for a frame is one the display shows that frame at, however it rounds", "[game]") {
    for (const std::uint16_t playback :
         {std::uint16_t{0}, wh::testing::STAGE_LOOPS, wh::testing::STAGE_THERE_AND_BACK}) {
        for (const std::size_t frames :
             {std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{7}, std::size_t{32}}) {
            const wh::assets::Sprite read = wh::renderer::testing::read_test_sprite(wh::testing::stage_sprite_record(
                {.sprite = Sprite::WBRTH1, .ink = 1, .frames = frames, .playback = playback}));
            const StageSprite sprite{
                .rate = read.animation_rate(),
                .loops = (playback & wh::testing::STAGE_LOOPS) != 0,
                .there_and_back = playback == wh::testing::STAGE_THERE_AND_BACK,
                .frames = frames,
            };
            CAPTURE(playback, frames);

            for (std::size_t frame = 0; frame < frames; ++frame) {
                const std::int32_t phase = stage_phase(sprite, frame);
                CAPTURE(frame, phase);
                CHECK(phase >= 0);
                CHECK(phase <= 0xFFFF);
                CHECK(read.frame_for_phase(phase, FrameRounding::TRUNCATE).frame == frame);
                CHECK(read.frame_for_phase(phase, FrameRounding::ROUND).frame == frame);
            }

            // A frame past the last is the last.
            CHECK(stage_phase(sprite, frames + 5) == stage_phase(sprite, frames - 1));
        }
    }
}

TEST_CASE("the stage's island is cut from the theme's text.img, with its turf over it and its underside under",
          "[game]") {
    const DirArchive level = archive_of({wh::testing::stage_text_record(), wh::testing::stage_grass_record()});
    PaletteRegistry bank(BANK_FIRST, BANK_LAST);
    const auto island = stage_island(level, bank, WIDTH, HEIGHT, GROUND);
    REQUIRE(island.has_value());
    CHECK(island.value().picture.width == WIDTH);
    CHECK(island.value().picture.height == HEIGHT);
    CHECK(island.value().picture.pixels.size() == static_cast<std::size_t>(WIDTH) * HEIGHT);
    REQUIRE(island.value().ground.size() == static_cast<std::size_t>(WIDTH));

    // Every pixel is clear or one of the bank's.
    CHECK(std::ranges::all_of(island.value().picture.pixels, [&](std::uint8_t index) {
        return index == CLEAR || (index >= BANK_FIRST && index <= BANK_LAST && bank.in_use(index));
    }));
    // The sky shows over the island and under it.
    CHECK(pixel(island.value(), WIDTH / 2, 0) == CLEAR);
    CHECK(pixel(island.value(), WIDTH / 2, HEIGHT - 1) == CLEAR);
    CHECK(pixel(island.value(), 0, 0) == CLEAR);

    // The ground is about its row in the middle, lower at the ends.
    const std::int32_t middle = island.value().ground.at(static_cast<std::size_t>(WIDTH / 2));
    CHECK(middle >= GROUND);
    CHECK(middle <= GROUND + 3);
    CHECK(island.value().ground.front() > middle);
    CHECK(island.value().ground.back() > middle);

    // Rock inside, turf standing over the ground and the underside along
    // the bottom.
    CHECK(count(island.value(), bank, STAGE_ROCK) > static_cast<std::size_t>(WIDTH));
    CHECK(count(island.value(), bank, STAGE_TURF) > static_cast<std::size_t>(WIDTH));
    CHECK(count(island.value(), bank, STAGE_UNDERSIDE) > static_cast<std::size_t>(WIDTH / 2));
    CHECK(bank.colour(pixel(island.value(), WIDTH / 2, middle - 1)) == STAGE_TURF);
    CHECK(bank.colour(pixel(island.value(), WIDTH / 2, middle + 8)) == STAGE_ROCK);
}

TEST_CASE("without a grass.img the stage's island has bare edges, in the menu's ink", "[game]") {
    const DirArchive level = archive_of({wh::testing::stage_text_record()});
    PaletteRegistry bank(BANK_FIRST, BANK_LAST);
    const auto island = stage_island(level, bank, WIDTH, HEIGHT, GROUND);
    REQUIRE(island.has_value());
    CHECK(count(island.value(), bank, STAGE_TURF) == 0);
    CHECK(count(island.value(), bank, STAGE_UNDERSIDE) == 0);

    // The land's top row is ink, a colour of its own in the bank, and the
    // rock starts under it.
    const std::int32_t top = island.value().ground.at(static_cast<std::size_t>(WIDTH / 2));
    CHECK(pixel(island.value(), WIDTH / 2, top - 1) == CLEAR);
    const std::uint8_t ink = pixel(island.value(), WIDTH / 2, top);
    REQUIRE(ink != CLEAR);
    CHECK(bank.colour(ink) != STAGE_ROCK);
    CHECK(bank.colour(pixel(island.value(), WIDTH / 2, top + 1)) == STAGE_ROCK);
}

TEST_CASE("in a full bank the island's edge is the nearest colour the bank has", "[game]") {
    const DirArchive level = archive_of({wh::testing::stage_text_record()});
    // Room for the rock alone.
    PaletteRegistry bank(BANK_FIRST, BANK_FIRST);
    const auto island = stage_island(level, bank, WIDTH, HEIGHT, GROUND);
    REQUIRE(island.has_value());
    const std::int32_t top = island.value().ground.at(static_cast<std::size_t>(WIDTH / 2));
    CHECK(pixel(island.value(), WIDTH / 2, top) == BANK_FIRST);
}

TEST_CASE("a theme without a text.img that reads gives no island, and neither does a size of nothing", "[game]") {
    PaletteRegistry bank(BANK_FIRST, BANK_LAST);
    CHECK_FALSE(stage_island(archive_of({wh::testing::stage_grass_record()}), bank, WIDTH, HEIGHT, GROUND));
    CHECK_FALSE(stage_island(archive_of({{"text.img", {1, 2, 3, 4}}}), bank, WIDTH, HEIGHT, GROUND));

    const DirArchive level = archive_of({wh::testing::stage_text_record()});
    CHECK_FALSE(stage_island(level, bank, 0, HEIGHT, GROUND));
    CHECK_FALSE(stage_island(level, bank, WIDTH, 0, GROUND));
}
