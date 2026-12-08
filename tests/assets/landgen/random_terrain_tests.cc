// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::build_random_terrain: the land.dat it makes, read back, and
// every refusal. Its bytes were checked against WA.exe's on 916 maps.
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>

#include <support/archive_builder.hh>
#include <support/level_archive_builder.hh>
#include <support/ltri_encoder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using wh::assets::build_random_terrain;
using wh::assets::DirArchive;
using wh::assets::Land;
using wh::assets::LandBuildError;
using wh::assets::LandWriteError;
using wh::assets::PaletteRegistry;
using wh::assets::TerrainRequest;
using wh::assets::test::level_archive;
using wh::assets::test::spoilt;
using wh::assets::test::terrain_records;
using wh::assets::test::text_record;
using wh::assets::test::without;

namespace {

TerrainRequest request(std::int32_t cavern = 0, std::int32_t variant = 0) {
    return TerrainRequest{.theme_directory = "Data\\Level\\Snow",
                          .water_directory = "Data\\water\\blue",
                          .edge = -1,
                          .water_percent = 10,
                          .seed = 0x1234,
                          .object_seed = 0x5678,
                          .cavern = cavern,
                          .variant = variant,
                          .objects_percent = 100,
                          .bridges_percent = 100,
                          .spawn_limit = 32};
}

Land read_back(const std::vector<std::uint8_t>& file) {
    PaletteRegistry registry(1, 255);
    auto land = wh::assets::read_land(file, registry);
    REQUIRE(land);
    return std::move(*land);
}

LandBuildError error_of(const TerrainRequest& terrain, const DirArchive& level) {
    const auto file = build_random_terrain(terrain, level);
    REQUIRE_FALSE(file);
    return file.error().error;
}

}  // namespace

namespace {

// The land.dat each variant of a `cavern` makes, read back: 1920 x 696, the
// cavern flag as its border, 18 for the theme art.
void check_lands(std::int32_t cavern) {
    const DirArchive level = level_archive(terrain_records());
    for (const std::int32_t variant : {0, 1, 2, 3, 9}) {
        CAPTURE(variant);
        const auto file = build_random_terrain(request(cavern, variant), level);
        REQUIRE(file);
        const Land land = read_back(*file);
        CHECK(land.width == 1920);
        CHECK(land.height == 696);
        CHECK(land.border == (cavern == 0 ? 0u : 1u));
        CHECK(land.water_bottom_percent == 10);
        CHECK(land.theme_art_flag == 18);
        CHECK(land.spawn_points.size() >= 18);
        CHECK(land.theme_directory == "Data\\Level\\Snow");
    }
}

}  // namespace

// One test a cavern flag, each quick: a map is slow to make.
TEST_CASE("a generated map's land.dat: 1920 x 696, no border, 18 for the theme art", "[landgen]") { check_lands(0); }

TEST_CASE("a generated cavern's land.dat: 1920 x 696, the cavern flag 1 as its border, 18 for the theme art",
          "[landgen]") {
    check_lands(1);
}

TEST_CASE("a generated cavern's land.dat: 1920 x 696, the cavern flag 5 as its border, 18 for the theme art",
          "[landgen]") {
    check_lands(5);
}

TEST_CASE("a generated map's bytes are its request's, and an old terrain version needs no bridges", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());

    // The same request gives the same bytes; another seed other bytes.
    TerrainRequest other = request();
    other.seed = 0x4321;
    CHECK(build_random_terrain(request(), level).value() == build_random_terrain(request(), level).value());
    CHECK(build_random_terrain(request(), level).value() != build_random_terrain(other, level).value());
    // Old terrain versions keep the grass rows; no bridges or objects asked.
    TerrainRequest plain = request(-3, -1);
    plain.edge = -2;
    plain.objects_percent = 0;
    plain.bridges_percent = 0;
    CHECK(build_random_terrain(plain, level_archive(without(terrain_records(), "bridge.img"))));
}

TEST_CASE("a generated map needs the theme's texture, grass, bridges and objects", "[landgen]") {
    const auto refused = [](const std::vector<wh::assets::test::ArchiveRecord>& records,
                            const TerrainRequest& terrain) {
        const auto file = build_random_terrain(terrain, level_archive(records));
        REQUIRE_FALSE(file);
        return file.error();
    };
    CHECK(refused(without(terrain_records(), "text.img"), request()).detail == "text.img");
    CHECK(refused(spoilt(terrain_records(), "text.img"), request()).detail == "text.img");
    std::vector<wh::assets::test::ArchiveRecord> small_texture = without(terrain_records(), "text.img");
    small_texture.push_back(
        {"text.img", wh::assets::test::palette_picture(16, 16, {wh::assets::test::TEXTURE_COLOUR},
                                                       [](std::uint16_t, std::uint16_t) { return std::uint8_t{1}; })});
    CHECK(refused(small_texture, request()).detail == "text.img");
    CHECK(refused(spoilt(terrain_records(), "soil.img"), request()).detail == "soil.img");
    CHECK(refused(without(terrain_records(), "grass.img"), request()).detail == "grass.img");
    CHECK(refused(without(terrain_records(), "rock.inf"), request()).detail == "rock");

    for (const std::string name : {"bridge-l.img", "bridge.img", "bridge-r.img"}) {
        CHECK(refused(without(terrain_records(), name), request()).detail == "bridge.img");
    }

    std::vector<wh::assets::test::ArchiveRecord> weightless = without(terrain_records(), "rock.inf");
    weightless.push_back({"rock.inf", text_record("0 0 0 1 0 3\r\n")});
    CHECK(refused(weightless, request()).detail == "index.txt");
    TerrainRequest no_objects = request();
    no_objects.objects_percent = 3;
    CHECK(build_random_terrain(no_objects, level_archive(weightless)));
}

TEST_CASE("a generated map the library cannot build as WA.exe does is refused", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    TerrainRequest limit = request();
    limit.spawn_limit = 302;
    CHECK(error_of(limit, level) == LandBuildError::SPAWN_LIMIT_TOO_LARGE);
    TerrainRequest tiny = request();
    tiny.outline_capacity = 10;
    CHECK(error_of(tiny, level) == LandBuildError::OUTLINE_OVERFLOW);
    // Water below 0% sends the spawn search past the collision mask.
    TerrainRequest flooded = request();
    flooded.water_percent = -100;
    CHECK(error_of(flooded, level) == LandBuildError::SPAWN_SEARCH_OUTSIDE_MASK);
    TerrainRequest long_name = request();
    long_name.theme_directory = std::string(256, 'x');
    const auto unwritable = build_random_terrain(long_name, level);
    REQUIRE_FALSE(unwritable);
    CHECK(unwritable.error().write_error == LandWriteError::DIRECTORY_TOO_LONG);
}

TEST_CASE("a seeded map's request is rolled from the rolling seed, the theme by the logic version", "[landgen]") {
    const auto seeded = wh::assets::seeded_terrain({.rolling_seed = 12345, .logic_version = 500});
    CHECK(seeded.request.seed == 12345);
    CHECK(seeded.request.object_seed == 0x1DA04ADCu);
    CHECK(seeded.request.variant == 3);
    CHECK(seeded.request.objects_percent == 69);
    CHECK(seeded.request.bridges_percent == 7);
    CHECK(seeded.request.cavern == 0);
    CHECK(seeded.request.water_percent == 0);
    CHECK(seeded.request.edge == -1);
    CHECK(seeded.request.spawn_limit == 32);
    CHECK(seeded.request.theme_directory == "Data\\Level\\" + std::string(wh::assets::terrain_name(1).value()));
    CHECK(seeded.request.water_directory == "Data\\water\\blue");
    CHECK(seeded.rolling_seed == 0x2EB8748Eu);
    CHECK(seeded.terrain == 1);
    // Logic -4 picks from all 29 terrains too; before 43, from 28.
    CHECK(wh::assets::seeded_terrain({.rolling_seed = 12345, .logic_version = -4}).request == seeded.request);
    const auto old = wh::assets::seeded_terrain({.rolling_seed = 12345, .logic_version = 42});
    CHECK(old.request.theme_directory == "Data\\Level\\" + std::string(wh::assets::terrain_name(23).value()));
    // Past "Tools" the index moves up one.
    const auto skipped = wh::assets::seeded_terrain({.rolling_seed = 26, .logic_version = 42});
    CHECK(skipped.request.theme_directory == "Data\\Level\\" + std::string(wh::assets::terrain_name(28).value()));
    // The land builder builds it from the theme archive the caller opens.
    const DirArchive level = level_archive(terrain_records());
    CHECK(wh::assets::build_land_file(wh::assets::SeededMap{.rolling_seed = 12345, .logic_version = 500}, {},
                                      {.level = level})
              .value() == build_random_terrain(seeded.request, level).value());
}

namespace {

// A drawn map: sky above row ground, land below, 1920 x 696.
wh::assets::ltri::Picture drawn(std::int32_t ground) {
    wh::assets::test::Encoder encoder;

    for (std::int32_t row = 0; row < 696; ++row) {
        if (row < ground) {
            encoder.white_row(1920);
        } else {
            encoder.runs(0, 0, 1920);
        }
    }

    auto picture = wh::assets::ltri::decode(encoder.finish(1920, 696));
    REQUIRE(picture);
    return std::move(*picture);
}

}  // namespace

TEST_CASE("a drawn map's land.dat: its picture's land, the cavern flag as its border", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    const wh::assets::ltri::Picture picture = drawn(400);

    for (const std::int32_t cavern : {0, 1}) {
        const auto file = wh::assets::build_custom_bitmap(request(cavern), level, picture);
        REQUIRE(file);
        const Land land = read_back(*file);
        CHECK(land.width == 1920);
        CHECK(land.height == 696);
        CHECK(land.border == static_cast<std::uint32_t>(cavern));
        REQUIRE(land.collision);
        const auto solid = [&](std::size_t x, std::size_t y) {
            return ((land.collision->pixels[y * land.collision->stride + x / 8] >> (7 - x % 8)) & 1U) != 0;
        };
        CHECK_FALSE(solid(960, 100));
        CHECK(solid(960, 600));
    }

    // Another picture, other bytes; no outline, so the seed's outline cannot
    // overflow.
    TerrainRequest tiny = request();
    tiny.outline_capacity = 0;
    CHECK(wh::assets::build_custom_bitmap(tiny, level, picture).value() !=
          wh::assets::build_custom_bitmap(tiny, level, drawn(300)).value());
}

TEST_CASE("a drawn map's picture must be 1920 x 696", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    wh::assets::ltri::Picture small;
    small.width = 16;
    small.height = 16;
    small.pixels.assign(256, 0);
    const auto file = wh::assets::build_custom_bitmap(request(), level, small);
    REQUIRE_FALSE(file);
    CHECK(file.error().error == LandBuildError::DRAWN_MAP_UNDECODED);
    wh::assets::ltri::Picture flat = small;
    flat.width = 1920;
    flat.pixels.assign(std::size_t{1920} * 16, 0);
    CHECK_FALSE(wh::assets::build_custom_bitmap(request(), level, flat));
    wh::assets::ltri::Picture short_pixels = drawn(400);
    short_pixels.pixels.pop_back();
    CHECK_FALSE(wh::assets::build_custom_bitmap(request(), level, short_pixels));
}
