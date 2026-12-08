// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder's files for the menu's stage (game::MenuStage), for the
// app's tests: Gfx0.dir with the sprites a worm and a grave show, each frame
// a solid block in the sprite's own colour and a row shorter than the frame
// before, so a picture's count of a colour tells the sprite and the frame;
// and the -Farm theme's Level.dir with a text.img of one colour and a
// grass.img with a turf tile of another and an underside tile of a third.
// Gfx0.dir holds the menu's scene's clouds too (support/menu_scene_files.hh).
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/ids/sprite_ids.hh>

#include <support/archive_builder.hh>
#include <support/level_archive_builder.hh>
#include <support/menu_scene_files.hh>
#include <support/sprite_record.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::testing {

inline constexpr std::string_view STAGE_THEME_LEVEL = "DATA\\Level\\-Farm\\Level.dir";

// A sprite's box, and its first frame's block: frame f is STAGE_SPRITE_WIDTH
// by STAGE_SPRITE_HEIGHT - f.
inline constexpr std::uint16_t STAGE_SPRITE_WIDTH = 8;
inline constexpr std::uint16_t STAGE_SPRITE_HEIGHT = 40;
// A frame a step of the stage's 50 a second.
inline constexpr std::uint32_t STAGE_SPRITE_RATE = 50 * 0x10000;
inline constexpr std::uint16_t STAGE_LOOPS = std::to_underlying(assets::SpritePlayback::LOOP);
inline constexpr std::uint16_t STAGE_THERE_AND_BACK = static_cast<std::uint16_t>(
    std::to_underlying(assets::SpritePlayback::LOOP) | std::to_underlying(assets::SpritePlayback::PING_PONG));

// The colour sprite_record gives a file's pixel `ink`, 1 to 9.
constexpr assets::Rgb stage_ink(std::uint8_t ink) {
    return {.red = ink, .green = static_cast<std::uint8_t>(ink * 7), .blue = static_cast<std::uint8_t>(ink * 13)};
}

// The sprites' colours: a worm at rest, the graves, a weapon coming out and
// held, and the other reactions.
inline constexpr std::uint8_t STAGE_REST_INK = 2;
inline constexpr std::uint8_t STAGE_GRAVE_INK = 3;
inline constexpr std::uint8_t STAGE_OTHER_GRAVE_INK = 4;
inline constexpr std::uint8_t STAGE_DRAW_INK = 5;
inline constexpr std::uint8_t STAGE_AIM_INK = 6;
inline constexpr std::uint8_t STAGE_JOY_INK = 7;
inline constexpr std::uint8_t STAGE_SALUTE_INK = 8;
inline constexpr std::uint8_t STAGE_RADIO_INK = 9;
inline constexpr std::uint8_t STAGE_LOOK_INK = 1;

inline constexpr assets::Rgb STAGE_ROCK{.red = 90, .green = 96, .blue = 104};
inline constexpr assets::Rgb STAGE_TURF{.red = 40, .green = 160, .blue = 30};
inline constexpr assets::Rgb STAGE_UNDERSIDE{.red = 110, .green = 20, .blue = 30};

struct StageSpriteFile {
    ids::Sprite sprite = ids::Sprite::WBRTH1;
    std::uint8_t ink = STAGE_REST_INK;
    std::size_t frames = 1;
    std::uint16_t playback = 0;
};

// The pixels frame `frame` of a stage sprite shows.
constexpr std::size_t stage_frame_pixels(std::size_t frame) {
    return static_cast<std::size_t>(STAGE_SPRITE_WIDTH) * (STAGE_SPRITE_HEIGHT - frame);
}

inline std::vector<std::uint8_t> stage_sprite_record(const StageSpriteFile& file) {
    std::vector<renderer::testing::FrameRecord> frames;
    frames.reserve(file.frames);
    for (std::size_t frame = 0; frame < file.frames; ++frame) {
        frames.push_back({.left = 0,
                          .top = 0,
                          .right = static_cast<std::int16_t>(STAGE_SPRITE_WIDTH),
                          .bottom = static_cast<std::int16_t>(STAGE_SPRITE_HEIGHT - frame),
                          .pixels = std::vector<std::uint8_t>(stage_frame_pixels(frame), file.ink)});
    }

    return renderer::testing::sprite_record(STAGE_SPRITE_WIDTH, STAGE_SPRITE_HEIGHT, frames, file.playback, 0,
                                            STAGE_SPRITE_RATE);
}

// The name the Gfx sprite table gives `sprite`'s file.
inline std::string stage_sprite_name(ids::Sprite sprite) {
    const auto entries = assets::gfx_sprites();
    const auto listed = std::ranges::find(entries, std::to_underlying(sprite), &assets::SpriteTableEntry::id);
    REQUIRE(listed != entries.end());
    return std::string(listed->file);
}

// A worm at rest, the first two graves, and each reaction's sprites.
inline std::vector<StageSpriteFile> stage_sprite_files() {
    using ids::Sprite;
    return {{.sprite = Sprite::WBRTH1, .ink = STAGE_REST_INK, .frames = 4, .playback = STAGE_THERE_AND_BACK},
            {.sprite = Sprite::GRAVE1, .ink = STAGE_GRAVE_INK, .frames = 1, .playback = STAGE_LOOPS},
            {.sprite = Sprite::GRAVE2, .ink = STAGE_OTHER_GRAVE_INK, .frames = 1, .playback = STAGE_LOOPS},
            {.sprite = Sprite::WBAZLNK, .ink = STAGE_DRAW_INK, .frames = 4},
            {.sprite = Sprite::WBAZ, .ink = STAGE_AIM_INK, .frames = 32},
            {.sprite = Sprite::WWINNER, .ink = STAGE_JOY_INK, .frames = 3},
            {.sprite = Sprite::WSELECT, .ink = STAGE_SALUTE_INK, .frames = 3},
            {.sprite = Sprite::WAIRLNK, .ink = STAGE_RADIO_INK, .frames = 2},
            {.sprite = Sprite::WAIRTLK, .ink = STAGE_RADIO_INK, .frames = 2},
            {.sprite = Sprite::WPEEK, .ink = STAGE_LOOK_INK, .frames = 3},
            {.sprite = Sprite::WOLOOK, .ink = STAGE_LOOK_INK, .frames = 3}};
}

// Gfx0.dir's records: the scene's clouds and `sprites`.
inline std::vector<assets::test::ArchiveRecord> stage_gfx_records(const std::vector<StageSpriteFile>& sprites) {
    std::vector<assets::test::ArchiveRecord> records = menu_gfx_records();
    for (const StageSpriteFile& file : sprites) {
        records.push_back({stage_sprite_name(file.sprite), stage_sprite_record(file)});
    }

    return records;
}

// The theme's text.img, all rock.
inline assets::test::ArchiveRecord stage_text_record() {
    return {"text.img", assets::test::palette_picture(16, 16, {STAGE_ROCK},
                                                      [](std::uint16_t, std::uint16_t) { return std::uint8_t{1}; })};
}

// The theme's grass.img: a turf tile and an underside tile, 64 wide each.
inline assets::test::ArchiveRecord stage_grass_record() {
    constexpr std::uint16_t TILE = 64;
    constexpr std::uint16_t ROWS = 8;
    return {"grass.img", assets::test::palette_picture(TILE * 2, ROWS, {STAGE_TURF, STAGE_UNDERSIDE},
                                                       [](std::uint16_t x, std::uint16_t) {
                                                           return x < TILE ? std::uint8_t{1} : std::uint8_t{2};
                                                       })};
}

// The stage's files in `game`'s folder, with `sprites` in Gfx0.dir.
inline void install_menu_stage_files(const match_setup::test::SyntheticGame& game,
                                     const std::vector<StageSpriteFile>& sprites = stage_sprite_files()) {
    game.archive(MENU_GFX_ARCHIVE, stage_gfx_records(sprites));
    game.archive(STAGE_THEME_LEVEL, {stage_text_record(), stage_grass_record()});
}

}  // namespace wh::testing
