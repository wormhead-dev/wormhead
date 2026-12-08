// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::load_game_data and open_archive on a game folder these tests
// write (support/synthetic_game.hh): which archive the display chose, which
// pictures the match reads from it, and how a missing or spoilt one stops
// the load. The installed game's archives are compared with WA.exe's own
// tables in game_data_loader_tests.cc.
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/sim/setup/collision_shapes.hh>

#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

using wh::match_setup::GameDataError;
using wh::match_setup::GfxArchive;
using wh::match_setup::test::ArchiveRecord;
using wh::match_setup::test::gfx_records;
using wh::match_setup::test::SyntheticGame;

namespace {

constexpr std::string_view LEVEL_DIRECTORY = "Data\\Level\\Test";
constexpr std::string_view LEVEL_PATH = "Data\\Level\\Test\\Level.dir";

// The primary archive with cdrom.spr, which the match registers by itself.
std::vector<ArchiveRecord> gfx_with_sprite() {
    std::vector<ArchiveRecord> records = gfx_records();
    records.push_back({"cdrom.spr", wh::match_setup::test::one_frame_sprite(3)});
    return records;
}

// load_game_data's error on a folder with `gfx` as its Gfx.dir, a water
// archive and a theme's archive.
GameDataError error_with(const std::vector<ArchiveRecord>& gfx) {
    const SyntheticGame game;
    game.install(gfx, LEVEL_PATH, {});
    const auto loaded = wh::match_setup::load_game_data(game.folder(), GfxArchive::GFX, LEVEL_DIRECTORY, 500);
    REQUIRE_FALSE(loaded.has_value());
    return loaded.error();
}

}  // namespace

TEST_CASE("the game data comes from the archive the display chose, the water's and the theme's", "[setup][game data]") {
    for (const auto& [archive, path] :
         {std::pair{GfxArchive::GFX, "DATA\\Gfx\\Gfx.dir"}, std::pair{GfxArchive::GFX0, "DATA\\Gfx\\Gfx0.dir"},
          std::pair{GfxArchive::GFX1, "DATA\\Gfx\\Gfx1.dir"}}) {
        CAPTURE(path);
        const SyntheticGame game;
        game.archive(path, gfx_with_sprite());
        game.archive("DATA\\Gfx\\Water.dir", {});
        game.archive(LEVEL_PATH, {{"debris.spr", wh::match_setup::test::one_frame_sprite(5)}});
        const auto loaded = wh::match_setup::load_game_data(game.folder(), archive, LEVEL_DIRECTORY, 500);
        REQUIRE(loaded.has_value());
        const wh::sim::setup::GameData& data = loaded.value();
        CHECK(data.glyphs[wh::assets::CDROM_SPRITE] == wh::sim::GlyphTiming{.speed = 3, .wraps = 1, .divisor = 1});
        CHECK(data.glyphs[wh::assets::DEBRIS_SPRITE] == wh::sim::GlyphTiming{.speed = 5, .wraps = 1, .divisor = 1});
        CHECK(data.shapes[wh::sim::setup::FIRST_AIM_ARROW_SHAPE].has_value());
        CHECK(data.target_images[0].has_value());
        CHECK(data.arrow_images[31].has_value());
        // No theme's archive: none of its sprites.
        const auto plain = wh::match_setup::load_game_data(game.folder(), archive, "", 500);
        REQUIRE(plain.has_value());
        CHECK_FALSE(plain.value().glyphs[wh::assets::DEBRIS_SPRITE].has_value());
    }
}

TEST_CASE("an archive that is missing or does not open stops the game data", "[setup][game data]") {
    const auto load = [](const SyntheticGame& game) {
        return wh::match_setup::load_game_data(game.folder(), GfxArchive::GFX, LEVEL_DIRECTORY, 500);
    };
    {
        const SyntheticGame game;
        game.archive("DATA\\Gfx\\Water.dir", {});
        CHECK(load(game).error() == GameDataError::ARCHIVE_MISSING);
        game.write("DATA\\Gfx\\Gfx.dir", {1, 2, 3});
        CHECK(load(game).error() == GameDataError::ARCHIVE_MISSING);
    }

    {
        const SyntheticGame game;
        game.archive("DATA\\Gfx\\Gfx.dir", gfx_records());
        CHECK(load(game).error() == GameDataError::ARCHIVE_MISSING);
        game.archive("DATA\\Gfx\\Water.dir", {});
        // The theme's archive is missing.
        CHECK(load(game).error() == GameDataError::ARCHIVE_MISSING);
    }
}

TEST_CASE("a picture or sprite the match reads that does not read stops the game data", "[setup][game data]") {
    using wh::match_setup::test::spoilt_record;
    using wh::match_setup::test::without_record;
    std::vector<ArchiveRecord> short_sprite = gfx_records();
    short_sprite.push_back({"cdrom.spr", {1, 2, 3, 4, 5, 6, 7, 8}});
    CHECK(error_with(short_sprite) == GameDataError::SPRITE_UNREADABLE);
    CHECK(error_with(without_record(gfx_records(), "masks.img")) == GameDataError::MASKS_UNREADABLE);
    CHECK(error_with(spoilt_record(gfx_records(), "masks.img")) == GameDataError::MASKS_UNREADABLE);
    CHECK(error_with(without_record(gfx_records(), "arrow05.img")) == GameDataError::MASKS_UNREADABLE);
    CHECK(error_with(without_record(gfx_records(), "stopsign.img")) == GameDataError::TARGETS_UNREADABLE);
    CHECK(error_with(without_record(gfx_records(), "grds3.img")) == GameDataError::TARGETS_UNREADABLE);
    CHECK(error_with(without_record(gfx_records(), "grdl3.img")) == GameDataError::TARGETS_UNREADABLE);
    // A record that runs past the archive's end.
    const SyntheticGame game;
    game.write("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::archive_with_record_outside(gfx_records(), "masks.img"));
    game.archive("DATA\\Gfx\\Water.dir", {});
    const auto loaded = wh::match_setup::load_game_data(game.folder(), GfxArchive::GFX, "", 500);
    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error() == GameDataError::MASKS_UNREADABLE);
}

TEST_CASE("an archive opens only when its file reads as one", "[setup][game data]") {
    const SyntheticGame game;
    game.archive("DATA\\Gfx\\Gfx.dir", {{"masks.img", {1, 2, 3}}});
    game.write("DATA\\Gfx\\Water.dir", {1, 2, 3});
    const auto folder = game.folder();

    const auto archive = wh::match_setup::open_archive(folder, wh::match_setup::gfx_archive_path(GfxArchive::GFX));
    CHECK(archive.value().find("masks.img"));
    CHECK_FALSE(wh::match_setup::open_archive(folder, wh::match_setup::WATER_ARCHIVE_PATH));
    CHECK_FALSE(wh::match_setup::open_archive(folder, "DATA\\Gfx\\Gfx0.dir"));
}

TEST_CASE("each primary archive has its own path", "[setup][game data]") {
    CHECK(wh::match_setup::gfx_archive_path(GfxArchive::GFX0) == "DATA\\Gfx\\Gfx0.dir");
    CHECK(wh::match_setup::gfx_archive_path(GfxArchive::GFX1) == "DATA\\Gfx\\Gfx1.dir");
    CHECK(wh::match_setup::gfx_archive_path(GfxArchive::GFX) == "DATA\\Gfx\\Gfx.dir");
}
