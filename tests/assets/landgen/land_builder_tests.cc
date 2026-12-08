// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::build_land_file: the dispatch by map kind, the gates, the
// directories, and the island it hands the map to.
#include <wh/assets/landgen/island.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/ltri_picture.hh>

#include <support/level_archive_builder.hh>
#include <support/ltri_encoder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::assets::build_land_file;
using wh::assets::DirArchive;
using wh::assets::IslandRequest;
using wh::assets::LandBuildError;
using wh::assets::LandLimits;
using wh::assets::LandSource;
using wh::assets::MapHeader;
using wh::assets::MapPicture;
using wh::assets::NamedMap;
using wh::assets::TerrainRef;
using wh::assets::ThmFile;
using wh::assets::ThmType;
using wh::assets::test::img_file;
using wh::assets::test::level_archive;
using wh::assets::test::terrain_records;

namespace {

constexpr std::uint32_t SNOW = 21;

ThmFile png_map(std::int32_t water_percent = 5) {
    MapPicture picture;
    picture.width = 640;
    picture.height = 400;
    picture.palette[1] = {110, 70, 30};
    picture.palette_count = 2;
    picture.pixels.assign(std::size_t{640} * 400, 0);
    std::fill(picture.pixels.begin() + std::ptrdiff_t{300} * 640, picture.pixels.end(), std::uint8_t{1});
    ThmFile map;
    map.type = ThmType::PNG;
    map.header = MapHeader{.seed = 0x1234,
                           .object_seed = 99,
                           .cavern = 1,
                           .variant = -1,
                           .no_indestructible_border = 0,
                           .objects_percent = 0,
                           .bridges_percent = 0,
                           .water_percent = water_percent,
                           .terrain_word = SNOW,
                           .reserved = 0,
                           .spawn_quota = 18};
    map.picture = std::move(picture);
    return map;
}

// What build_land_file should hand the island for `map`.
IslandRequest island_request(const ThmFile& map, std::int32_t water_percent, std::int32_t spawn_limit) {
    return IslandRequest{.theme_directory = "Data\\Custom\\Snow",
                         .water_directory = "Data\\water\\blue",
                         .water_percent = water_percent,
                         .object_seed = map.header.seed,
                         .border = map.header.cavern,
                         .spawn_limit = spawn_limit,
                         .spawn_quota = map.header.spawn_quota};
}

}  // namespace

TEST_CASE("the theme directory is Custom for PNG maps and Level for the others", "[landgen]") {
    CHECK(wh::assets::land_theme_directory(ThmType::PNG, SNOW) == "Data\\Custom\\Snow");
    CHECK(wh::assets::land_theme_directory(ThmType::GENERATED, 0) == "Data\\Level\\-Beach");
    CHECK(wh::assets::land_theme_directory(ThmType::DRAWN, 28, "E:\\Data") == "E:\\Data\\Level\\Urban");
    CHECK_FALSE(wh::assets::land_theme_directory(ThmType::PNG, 29));
    CHECK(wh::assets::land_level_archive_path(ThmType::PNG, SNOW) == "Data\\Custom\\Snow\\Level.dir");
    CHECK_FALSE(wh::assets::land_level_archive_path(ThmType::PNG, 29));
    CHECK(wh::assets::land_water_directory() == "Data\\water\\blue");
    CHECK(wh::assets::land_water_directory("D:\\Data") == "D:\\Data\\water\\blue");
}

TEST_CASE("an island's spawn limit: the gate's 300, else the quota above 32 from logic 72, else 32", "[landgen]") {
    using wh::assets::island_spawn_limit;
    LandLimits gate;
    gate.spawn_limit = 300;
    CHECK(island_spawn_limit(gate, 18) == 300);
    CHECK(island_spawn_limit({}, 18) == 32);
    CHECK(island_spawn_limit({}, 200) == 32);
    LandLimits raised;
    raised.quota_raises_spawn_limit = true;
    CHECK(island_spawn_limit(raised, 200) == 200);
    CHECK(island_spawn_limit(raised, 32) == 32);
}

TEST_CASE("a PNG map builds the island the game makes for it", "[landgen]") {
    const DirArchive level = level_archive();
    const ThmFile map = png_map();
    const auto file = build_land_file(map, {}, {.level = level});
    REQUIRE(file);
    const auto direct = wh::assets::build_island(map.picture.value(), island_request(map, 5, 32), level);
    REQUIRE(direct);
    CHECK(*file == *direct);

    const auto other_root = build_land_file(map, {}, {.level = level, .data_root = "E:\\Data"});
    REQUIRE(other_root);
    IslandRequest moved = island_request(map, 5, 32);
    moved.theme_directory = R"(E:\Data\Custom\Snow)";
    moved.water_directory = R"(E:\Data\water\blue)";
    CHECK(*other_root == wh::assets::build_island(map.picture.value(), moved, level).value());
}

TEST_CASE("the water clamp applies above the cap, read unsigned, and makes a negative water 0", "[landgen]") {
    const DirArchive level = level_archive();
    LandLimits capped;
    capped.water_percent_cap = 50;

    for (const auto& [water, expected] : {std::pair{40, 40}, std::pair{50, 50}, std::pair{60, 50}, std::pair{-5, 0}}) {
        const ThmFile map = png_map(water);
        const auto file = build_land_file(map, capped, {.level = level});
        REQUIRE(file);
        CHECK(*file == wh::assets::build_island(map.picture.value(), island_request(map, expected, 32), level).value());
    }

    const ThmFile wet = png_map(60);
    CHECK(build_land_file(wet, {}, {.level = level}).value() ==
          wh::assets::build_island(wet.picture.value(), island_request(wet, 60, 32), level).value());
}

TEST_CASE("maps the library cannot build yet are refused by kind", "[landgen]") {
    const DirArchive level = level_archive();
    const auto refusal = [&](const LandSource& source) {
        const auto file = build_land_file(source, {}, {.level = level});
        REQUIRE_FALSE(file);
        return file.error().error;
    };
    ThmFile far_generated = png_map();
    far_generated.type = ThmType::GENERATED;
    far_generated.header.terrain_word = 29;
    CHECK(refusal(far_generated) == LandBuildError::UNKNOWN_TERRAIN);
    ThmFile drawn = png_map();
    drawn.type = ThmType::DRAWN;
    CHECK(refusal(drawn) == LandBuildError::DRAWN_MAP_UNDECODED);
    ThmFile no_picture = png_map();
    no_picture.picture.reset();
    CHECK(refusal(no_picture) == LandBuildError::PICTURE_INVALID);
    ThmFile far_terrain = png_map();
    far_terrain.header.terrain_word = 29;
    CHECK(refusal(far_terrain) == LandBuildError::UNKNOWN_TERRAIN);
}

TEST_CASE("a drawn map goes to the drawn-map generator with its header, a seed of -1 and its picture", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    wh::assets::test::Encoder encoder;

    for (int row = 0; row < 696; ++row) {
        if (row < 500) {
            encoder.white_row(1920);
        } else {
            encoder.runs(0, 0, 1920);
        }
    }

    ThmFile drawn = png_map(5);
    drawn.type = ThmType::DRAWN;
    drawn.picture.reset();
    drawn.ltri_picture = encoder.finish(1920, 696);
    drawn.header.objects_percent = 40;
    drawn.header.bridges_percent = 60;
    const auto picture = wh::assets::ltri::decode(drawn.ltri_picture);
    REQUIRE(picture);
    const auto expected =
        wh::assets::build_custom_bitmap(wh::assets::TerrainRequest{.theme_directory = "Data\\Level\\Snow",
                                                                   .water_directory = "Data\\water\\blue",
                                                                   .edge = -1,
                                                                   .water_percent = 5,
                                                                   .seed = 0xFFFFFFFF,
                                                                   .object_seed = drawn.header.object_seed,
                                                                   .cavern = drawn.header.cavern,
                                                                   .variant = 0,
                                                                   .objects_percent = 40,
                                                                   .bridges_percent = 60,
                                                                   .spawn_limit = 32},
                                        level, *picture);
    REQUIRE(expected);
    const auto file = build_land_file(drawn, {}, {.level = level});
    REQUIRE(file);
    CHECK(*file == *expected);
    drawn.header.terrain_word = 29;
    CHECK(build_land_file(drawn, {}, {.level = level}).error().error == LandBuildError::UNKNOWN_TERRAIN);
}

namespace {

// A generated map: variant 2, 40% objects and 60% bridges.
ThmFile generated_map() {
    ThmFile generated = png_map(5);
    generated.type = ThmType::GENERATED;
    generated.picture.reset();
    generated.header.variant = 2;
    generated.header.objects_percent = 40;
    generated.header.bridges_percent = 60;
    return generated;
}

// The land.dat the random terrain makes of `generated` with `water`, `edge`
// and `limit`.
std::vector<std::uint8_t> terrain_of(const ThmFile& generated, const DirArchive& level, std::int32_t water,
                                     std::int32_t edge, std::int32_t limit) {
    return wh::assets::build_random_terrain(wh::assets::TerrainRequest{.theme_directory = "Data\\Level\\Snow",
                                                                       .water_directory = "Data\\water\\blue",
                                                                       .edge = edge,
                                                                       .water_percent = water,
                                                                       .seed = generated.header.seed,
                                                                       .object_seed = generated.header.object_seed,
                                                                       .cavern = generated.header.cavern,
                                                                       .variant = 2,
                                                                       .objects_percent = 40,
                                                                       .bridges_percent = 60,
                                                                       .spawn_limit = limit},
                                            level)
        .value();
}

}  // namespace

// A map is slow to make, so the cases are tests of their own.
TEST_CASE("a generated map goes to the random terrain with its header", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    const ThmFile generated = generated_map();
    CHECK(build_land_file(generated,
                          {.water_percent_cap = std::nullopt, .spawn_limit = 300, .quota_raises_spawn_limit = false},
                          {.level = level})
              .value() == terrain_of(generated, level, 5, -1, 300));
}

TEST_CASE("a generated map goes to the random terrain with the map's version tag", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    const ThmFile generated = generated_map();
    // The version tag: 43 for a terrain of version 1, -2 and -4 for -1 and -2.
    for (const auto& [version, edge] : {std::pair{1, 43}, std::pair{-1, -2}, std::pair{-2, -4}}) {
        ThmFile versioned = generated;
        versioned.header.terrain_word = SNOW | static_cast<std::uint32_t>(version) << 16;
        CHECK(build_land_file(versioned, {}, {.level = level}).value() == terrain_of(generated, level, 5, edge, 32));
    }
}

TEST_CASE("a generated map goes to the random terrain with the version tag 72 when the water is over 50", "[landgen]") {
    const DirArchive level = level_archive(terrain_records());
    // 72 when the water is over 50; the cap applies first.
    ThmFile wet = generated_map();
    wet.header.water_percent = 60;
    CHECK(build_land_file(wet, {}, {.level = level}).value() == terrain_of(wet, level, 60, 72, 32));
    CHECK(build_land_file(wet,
                          LandLimits{.water_percent_cap = 50, .spawn_limit = 32, .quota_raises_spawn_limit = false},
                          {.level = level})
              .value() == terrain_of(wet, level, 50, -1, 32));
}

TEST_CASE("a named map's file is under Image, its theme custom\\snow, and three names are caverns", "[landgen]") {
    CHECK(wh::assets::named_map_path("T17Space") == R"(Data\Image\T17Space.img)");
    CHECK(wh::assets::named_map_path("Tech", R"(E:\Data)") == R"(E:\Data\Image\Tech.img)");
    CHECK(wh::assets::named_map_theme_directory() == R"(Data\custom\snow)");

    for (const char* name : {"Horny", "Tech", "Junk"}) {
        CHECK(wh::assets::named_map_cavern(name));
    }

    for (const char* name : {"horny", "T17Space", ""}) {
        CHECK_FALSE(wh::assets::named_map_cavern(name));
    }

    // srand(12345): rand() gives 7584 and 19164.
    CHECK(wh::assets::roll_seed(12345) == 0x1DA04ADCu);
    CHECK(wh::assets::roll_seed(0) == 0x00261E27u);
}

TEST_CASE("the preview's new random map rolls its header from its seed, as WA.exe's map preview does", "[landgen]") {
    // The seed's high word 7: a cavern, variant 3. Its five rolls give the
    // object seed, objects 76, bridges 73, terrain 4 and the rolling seed.
    constexpr std::uint32_t CAVERN_SEED = 0x0007'3039;
    const wh::assets::RandomMap cavern = wh::assets::random_map(CAVERN_SEED, false);
    const MapHeader expected{.seed = CAVERN_SEED,
                             .object_seed = 0x798B'231B,
                             .cavern = 1,
                             .variant = 3,
                             .no_indestructible_border = 1,
                             .objects_percent = 76,
                             .bridges_percent = 73,
                             .water_percent = 0,
                             .terrain_word = 4,
                             .reserved = 0,
                             .spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA};
    CHECK(cavern == wh::assets::RandomMap{.header = expected, .rolling_seed = 0x5C56'0B64});

    // High word 3: an island, variant 3; objects 97, bridges 18, terrain 20.
    const MapHeader island = wh::assets::random_map(0x0003'3039, false).header;
    CHECK(island.cavern == 0);
    CHECK(island.variant == 3);
    CHECK(island.objects_percent == 97);
    CHECK(island.bridges_percent == 18);
    CHECK(island.terrain() == TerrainRef{.index = 20, .version = 0});

    // "Tools" (26) gets version 1; 27 is stored as 26 with version 0, as the
    // newest list packs them.
    CHECK(wh::assets::random_map(2, false).header.terrain_word == 0x0001'001Au);
    CHECK(wh::assets::random_map(21, false).header.terrain_word == 0x0000'001Au);
    CHECK(wh::assets::random_map(21, false).header.terrain() == TerrainRef{.index = 27, .version = 0});

    // On Christmas Day the terrain is 21, and the rolls stay the same.
    const wh::assets::RandomMap christmas = wh::assets::random_map(CAVERN_SEED, true);
    CHECK(christmas.header.terrain_word == 21);
    CHECK(christmas.rolling_seed == cavern.rolling_seed);
}

TEST_CASE("a new random map's snow theme day is 25 December alone", "[landgen]") {
    CHECK(wh::assets::christmas_day(12, 25));
    CHECK_FALSE(wh::assets::christmas_day(12, 24));
    CHECK_FALSE(wh::assets::christmas_day(12, 26));
    CHECK_FALSE(wh::assets::christmas_day(11, 25));
    CHECK_FALSE(wh::assets::christmas_day(1, 25));
}

TEST_CASE("a named map is built as the game builds it", "[landgen]") {
    const DirArchive level = level_archive();
    const auto ink = [](std::uint16_t, std::uint16_t y) { return static_cast<std::uint8_t>(y >= 300 ? 1 : 0); };
    const std::vector<std::uint8_t> picture = img_file(640, 400, {{110, 70, 30}, {1, 2, 3}, {4, 5, 6}, {7, 8, 9}}, ink);

    for (const auto& [name, border] : {std::pair{"Junk", 1}, std::pair{"T17Space", 0}}) {
        CAPTURE(name);
        const NamedMap map{.name = name, .picture = picture, .rolling_seed = 0x1234};
        const auto file = build_land_file(map, {.water_percent_cap = 0, .spawn_limit = 300}, {.level = level});
        REQUIRE(file);
        const IslandRequest request{.theme_directory = R"(Data\custom\snow)",
                                    .water_directory = R"(Data\water\blue)",
                                    .water_percent = 0,
                                    .object_seed = 0x1234,
                                    .border = border,
                                    .spawn_limit = 32,
                                    .spawn_quota = 18};
        CHECK(*file == wh::assets::build_named_island(picture, request, level).value());
    }

    // The magic in any case passes for an .img (the picture's reader then
    // refuses it in lower case); anything else goes to the imaging library.
    std::vector<std::uint8_t> lower = picture;
    lower[0] = 'i';
    lower[2] = 'g';
    const auto unread =
        build_land_file(NamedMap{.name = "x", .picture = lower, .rolling_seed = 0}, {}, {.level = level});
    REQUIRE_FALSE(unread);
    CHECK(unread.error().error == LandBuildError::PICTURE_INVALID);

    for (const std::vector<std::uint8_t>& other :
         {std::vector<std::uint8_t>{'I', 'M'}, std::vector<std::uint8_t>{'B', 'M', 'G'},
          std::vector<std::uint8_t>{'I', 'X', 'G'}, std::vector<std::uint8_t>{'I', 'M', 'P'}}) {
        const auto file =
            build_land_file(NamedMap{.name = "x", .picture = other, .rolling_seed = 0}, {}, {.level = level});
        REQUIRE_FALSE(file);
        CHECK(file.error().error == LandBuildError::DRAWN_MAP_UNDECODED);
    }
}
