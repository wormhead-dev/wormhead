// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::build_island and register_map_palette: the land.dat they
// make, read back, and every refusal.
#include <wh/assets/landgen/island.hh>
#include <wh/assets/maps/land.hh>

#include <support/archive_builder.hh>
#include <support/level_archive_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using wh::assets::build_island;
using wh::assets::build_named_island;
using wh::assets::DirArchive;
using wh::assets::IslandRequest;
using wh::assets::Land;
using wh::assets::LandBuildError;
using wh::assets::LandWriteError;
using wh::assets::MapPicture;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::archive_bytes;
using wh::assets::test::GIRDER_COLOUR;
using wh::assets::test::img_file;
using wh::assets::test::level_archive;
using wh::assets::test::level_records;
using wh::assets::test::spoilt;
using wh::assets::test::without;

namespace {

const Rgb SKY{0, 0, 0};
const Rgb EARTH{110, 70, 30};
const Rgb STONE{128, 128, 128};

// A width x height map: palette {black, earth, stone, ...extra}, land from
// row `ground` down (earth, with a stone stripe in column 5).
MapPicture map_picture(std::uint32_t width, std::uint32_t height, std::uint32_t ground,
                       std::uint16_t extra_colours = 0) {
    MapPicture picture;
    picture.width = width;
    picture.height = height;
    picture.palette[0] = SKY;
    picture.palette[1] = EARTH;
    picture.palette[2] = STONE;

    for (std::uint16_t extra = 0; extra < extra_colours; ++extra) {
        picture.palette[std::size_t{3} + extra] = Rgb{static_cast<std::uint8_t>(extra), 1, 2};
    }

    picture.palette_count = static_cast<std::uint16_t>(3 + extra_colours);
    picture.pixels.assign(static_cast<std::size_t>(width) * height, 0);

    for (std::uint32_t y = ground; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            picture.pixels[y * width + x] = x == 5 ? 2 : 1;
        }
    }

    return picture;
}

IslandRequest request(std::uint16_t quota = 0) {
    return IslandRequest{.theme_directory = "Data\\Custom\\Snow",
                         .water_directory = "Data\\water\\blue",
                         .water_percent = 0,
                         .object_seed = 0,
                         .border = 0,
                         .spawn_limit = 32,
                         .spawn_quota = quota};
}

Land read_back(const std::vector<std::uint8_t>& file) {
    PaletteRegistry registry(1, 255);
    auto land = wh::assets::read_land(file, registry);
    REQUIRE(land);
    return std::move(*land);
}

// map_picture's picture as a named map's .img file: three colours of its
// palette, then a fourth so that the pixels start on a whole dword.
std::vector<std::uint8_t> named_picture(std::uint32_t width, std::uint32_t height, std::uint32_t ground) {
    const MapPicture picture = map_picture(width, height, ground);
    return img_file(static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height),
                    {EARTH, STONE, SKY, Rgb{1, 2, 3}},
                    [&](std::uint16_t x, std::uint16_t y) { return picture.pixels[std::size_t{y} * width + x]; });
}

LandBuildError error_of(const MapPicture& picture, const IslandRequest& island, const DirArchive& level) {
    const auto file = build_island(picture, island, level);
    REQUIRE_FALSE(file);
    return file.error().error;
}

}  // namespace

TEST_CASE("the map palette's entries 1..count go into a reset registry, entry count black", "[landgen]") {
    MapPicture picture = map_picture(640, 32, 32);
    picture.palette[3] = Rgb{9, 9, 9};  // past the count: WA.exe's copy has black there
    PaletteRegistry registry(1, 255);
    CHECK(registry.find_or_add(Rgb{50, 50, 50}) == 1);
    const auto table = wh::assets::register_map_palette(picture, registry);
    CHECK(table[0] == 0);
    CHECK(table[1] == 1);
    CHECK(table[2] == 2);
    CHECK(table[3] == 3);
    CHECK(table[4] == 0);
    CHECK(registry.colour(1) == EARTH);
    CHECK(registry.colour(3) == SKY);

    PaletteRegistry small(1, 2);
    const auto full = wh::assets::register_map_palette(picture, small);
    CHECK(full[3] == wh::assets::FULL_REGISTRY_INDEX);
}

TEST_CASE("an island's land.dat: the art from the picture, masks from the art, surface points", "[landgen]") {
    const MapPicture picture = map_picture(640, 400, 300);
    IslandRequest island = request(18);
    island.border = 5;
    island.water_percent = 10;
    island.spawn_limit = 3;
    const auto file = build_island(picture, island, level_archive());
    REQUIRE(file);
    const Land land = read_back(*file);
    CHECK(land.border == 1);
    CHECK(land.water_bottom_percent == 10);
    CHECK(land.theme_art_flag == 18);
    CHECK(land.width == 640);
    CHECK(land.height == 400);
    CHECK(land.spawn_points.size() == 3);
    CHECK(land.art.palette == std::vector<Rgb>{EARTH, STONE});
    REQUIRE(land.collision);
    REQUIRE(land.mask);

    for (const auto& [x, y] : {std::pair{0, 299}, std::pair{0, 300}, std::pair{5, 399}, std::pair{639, 300}}) {
        CHECK(land.collision.value().pixel(x, y) == (y >= 300 ? 1 : 0));
        CHECK(land.mask.value().pixel(x, y) == land.collision.value().pixel(x, y));
    }

    CHECK(land.theme_directory == "Data\\Custom\\Snow");
    CHECK(land.water_directory == "Data\\water\\blue");

    island.border = -3;
    const auto unbordered = build_island(picture, island, level_archive());
    REQUIRE(unbordered);
    CHECK(read_back(*unbordered).border == 0);
}

TEST_CASE("an island short of surface points gets girders in the theme's girder colour", "[landgen]") {
    const auto file = build_island(map_picture(640, 400, 400), request(2), level_archive());
    REQUIRE(file);
    const Land land = read_back(*file);
    CHECK(land.spawn_points.size() == 2);
    CHECK(land.art.palette == std::vector<Rgb>{GIRDER_COLOUR});
}

TEST_CASE("with a quota of 0 and over 65 colours the island uses a blank soil and grass", "[landgen]") {
    const auto broken_soil = level_archive(spoilt(level_records(), "soil.img"));
    CHECK(build_island(map_picture(640, 400, 300, 63), request(0), broken_soil));
    CHECK(error_of(map_picture(640, 400, 300, 62), request(0), broken_soil) == LandBuildError::THEME_UNREADABLE);
    // Without a quota the bridges are not read.
    CHECK(build_island(map_picture(640, 400, 300), request(0), level_archive(spoilt(level_records(), "bridge.img"))));
}

TEST_CASE("a theme picture that is missing is skipped until the generator needs it", "[landgen]") {
    const auto no_soil = level_archive(without(level_records(), "soil.img"));
    CHECK(build_island(map_picture(640, 400, 300), request(18), no_soil));

    const auto no_grass =
        build_island(map_picture(640, 400, 400), request(1), level_archive(without(level_records(), "grass.img")));
    REQUIRE_FALSE(no_grass);
    CHECK(no_grass.error().error == LandBuildError::THEME_UNREADABLE);
    CHECK(no_grass.error().detail == "grass.img");
    const auto no_girder =
        build_island(map_picture(640, 400, 400), request(1), level_archive(without(level_records(), "bridge.img")));
    REQUIRE_FALSE(no_girder);
    CHECK(no_girder.error().detail == "bridge.img");
}

TEST_CASE("a theme picture that does not read stops the island", "[landgen]") {
    for (const std::string name : {"grass.img", "bridge-r.img"}) {
        const auto file =
            build_island(map_picture(640, 400, 300), request(18), level_archive(spoilt(level_records(), name)));
        REQUIRE_FALSE(file);
        CHECK(file.error().error == LandBuildError::THEME_UNREADABLE);
        CHECK(file.error().detail == name);
    }

    // soil.img's record runs past the archive.
    auto bytes = archive_bytes(level_records());
    const std::string name = "soil.img";
    const auto entry = std::ranges::search(bytes, name).begin();
    const auto size_at = static_cast<std::size_t>(entry - bytes.begin()) - 4;
    bytes[size_at + 3] = 0x7F;
    const auto archive = DirArchive::open(std::move(bytes));
    REQUIRE(archive);
    const auto file = build_island(map_picture(640, 400, 300), request(18), *archive);
    REQUIRE_FALSE(file);
    CHECK(file.error().detail == "soil.img");
}

TEST_CASE("an island whose spawn search leaves the mask is refused", "[landgen]") {
    CHECK(error_of(map_picture(640, 64, 64), request(0), level_archive()) == LandBuildError::SPAWN_SEARCH_OUTSIDE_MASK);
}

TEST_CASE("an island too large for land.dat's directory bytes is refused by the writer", "[landgen]") {
    IslandRequest island = request(0);
    island.theme_directory = std::string(256, 'x');
    const auto file = build_island(map_picture(640, 400, 300), island, level_archive());
    REQUIRE_FALSE(file);
    CHECK(file.error().error == LandBuildError::UNWRITABLE);
    CHECK(file.error().write_error == LandWriteError::DIRECTORY_TOO_LONG);
}

TEST_CASE("pictures of a size no PNG map may have, 256 colours and huge spawn limits are refused", "[landgen]") {
    const DirArchive level = level_archive();

    for (const auto& [width, height] : {std::pair{632u, 32u}, std::pair{640u, 24u}, std::pair{0x7F00u, 32u},
                                        std::pair{640u, 0x7F60u}, std::pair{644u, 32u}, std::pair{640u, 36u}}) {
        MapPicture picture = map_picture(640, 32, 32);
        picture.width = width;
        picture.height = height;
        CHECK(error_of(picture, request(), level) == LandBuildError::PICTURE_INVALID);
    }

    MapPicture short_pixels = map_picture(640, 32, 32);
    short_pixels.pixels.pop_back();
    CHECK(error_of(short_pixels, request(), level) == LandBuildError::PICTURE_INVALID);

    MapPicture many = map_picture(640, 400, 300);
    many.palette_count = 256;
    CHECK(error_of(many, request(), level) == LandBuildError::PALETTE_TOO_LARGE);

    IslandRequest limit = request();
    limit.spawn_limit = 302;
    CHECK(error_of(map_picture(640, 400, 300), limit, level) == LandBuildError::SPAWN_LIMIT_TOO_LARGE);
    CHECK(error_of(map_picture(640, 400, 300), request(302), level) == LandBuildError::SPAWN_LIMIT_TOO_LARGE);
}

TEST_CASE("a named map's .img is the art as it reads, and style 5 builds the collision mask alone", "[landgen]") {
    const DirArchive level = level_archive();
    IslandRequest island = request(18);
    island.border = 1;
    const auto file = build_named_island(named_picture(640, 400, 300), island, level);
    REQUIRE(file);
    const Land land = read_back(*file);
    CHECK(land.border == 1);
    CHECK(land.theme_art_flag == 18);
    CHECK(land.width == 640);
    CHECK(land.height == 400);
    // The picture's colours, and the girders' the spawn search carves.
    CHECK(land.art.palette == std::vector<Rgb>{EARTH, STONE, GIRDER_COLOUR});
    REQUIRE(land.collision);
    REQUIRE(land.mask);

    for (const auto& [x, y] : {std::pair{0, 299}, std::pair{0, 300}, std::pair{5, 399}, std::pair{639, 300}}) {
        CHECK(land.collision.value().pixel(x, y) == (y >= 300 ? 1 : 0));
        CHECK(land.mask.value().pixel(x, y) == 0);
    }

    // The spawn search reads the collision mask: the points are the PNG
    // island's.
    const auto png = build_island(map_picture(640, 400, 300), island, level);
    REQUIRE(png);
    CHECK(land.spawn_points == read_back(*png).spawn_points);
}

TEST_CASE("a named map's .img that does not read or is not 8-bit, and huge spawn limits, are refused", "[landgen]") {
    const DirArchive level = level_archive();
    const auto error = [&](const std::vector<std::uint8_t>& picture, const IslandRequest& island) {
        const auto file = build_named_island(picture, island, level);
        REQUIRE_FALSE(file);
        return file.error().error;
    };
    CHECK(error({'I', 'M', 'G'}, request()) == LandBuildError::PICTURE_INVALID);
    // A 1-bit picture of 8 x 8 without a palette.
    std::vector<std::uint8_t> one_bit{'I', 'M', 'G', 0x1A, 22, 0, 0, 0, 1, 0, 8, 0, 8, 0};
    one_bit.resize(one_bit.size() + 8, 0xFF);
    CHECK(error(one_bit, request()) == LandBuildError::PICTURE_INVALID);
    IslandRequest limit = request();
    limit.spawn_limit = 302;
    CHECK(error(named_picture(640, 400, 300), limit) == LandBuildError::SPAWN_LIMIT_TOO_LARGE);
    // A picture 80 pixels wide: the spawn search's column wrap divides by
    // the width less 80.
    CHECK(error(named_picture(80, 400, 300), request()) == LandBuildError::SPAWN_SEARCH_OUTSIDE_MASK);
}
