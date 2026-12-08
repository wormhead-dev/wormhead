// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/map.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/ids/ascii.hh>
#include <wh/match_setup/live_request.hh>

#include <support/bytes_builder.hh>
#include <support/level_archive_builder.hh>
#include <support/png_builder.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using wh::game::build_match_map;
using wh::game::MAP_PICTURE_HEIGHT;
using wh::game::MAP_PICTURE_WIDTH;
using wh::match_setup::test::SyntheticGame;
using wh::testing::TempFolder;

constexpr std::uint32_t SEED = 0x1234'5678;
constexpr std::uint32_t OTHER_SEED = 0x0BAD'CAFE;
constexpr std::size_t RGBA = 4;
constexpr std::string_view LIBRARY_MAP = "Bridge";
constexpr std::uint32_t FOREST = 11;

wh::assets::MapHeader forest_header() {
    return wh::assets::MapHeader{.seed = SEED,
                                 .object_seed = OTHER_SEED,
                                 .cavern = 1,
                                 .variant = 2,
                                 .no_indestructible_border = 0,
                                 .objects_percent = 50,
                                 .bridges_percent = 0,
                                 .water_percent = 0,
                                 .terrain_word = wh::assets::pack_terrain({.index = FOREST, .version = 0}),
                                 .reserved = 0,
                                 .spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA};
}

// A map file of `type` holding `body`, as data\current.thm does.
wh::game::MapFile map_file(wh::assets::ThmType type, std::span<const std::uint8_t> body) {
    wh::assets::test::BytesBuilder file;
    file.u32(static_cast<std::uint32_t>(type)).bytes(body);
    return wh::game::MapFile{.thm = file.get()};
}

// A picture map saved as the Map editor saves one, under the Forest theme:
// earth in its bottom quarter.
wh::game::MapFile picture_map_file() {
    constexpr std::uint32_t WIDTH = 640;
    constexpr std::uint32_t HEIGHT = 128;
    constexpr std::uint32_t EARTH_FROM = 96;
    std::vector<std::uint8_t> pixels(std::size_t{WIDTH} * HEIGHT, 0);
    std::fill(pixels.begin() + std::ptrdiff_t{EARTH_FROM} * WIDTH, pixels.end(), std::uint8_t{1});
    wh::assets::MapHeader header = forest_header();
    header.variant = -1;
    header.cavern = 0;
    const std::array<wh::assets::Rgb, 2> palette{{{0, 0, 0}, {110, 70, 30}}};
    const auto chunk = wh::assets::write_map_chunk(header);
    wh::assets::test::PngBuilder png;
    png.ihdr(WIDTH, HEIGHT)
        .plte(palette)
        .chunk("waLV", chunk)
        .idat(wh::assets::test::deflate_bytes(wh::assets::test::raw_rows(pixels, WIDTH)))
        .iend();
    return map_file(wh::assets::ThmType::PNG, png.take());
}

}  // namespace

TEST_CASE("a seed's map is the random map the game rolls from it, on the game's themes", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const auto map = build_match_map(wh::game::seeded_map(SEED), game.folder().root());
    REQUIRE(map.has_value());

    CHECK(map->picture.width == MAP_PICTURE_WIDTH);
    CHECK(map->picture.height == MAP_PICTURE_HEIGHT);
    CHECK(map->picture.rgba.size() == static_cast<std::size_t>(MAP_PICTURE_WIDTH * MAP_PICTURE_HEIGHT) * RGBA);
    const wh::assets::SeededMap seeded{.rolling_seed = SEED, .logic_version = wh::match_setup::LIVE_LOGIC_VERSION};
    CHECK(map->theme == wh::game::theme_name(wh::assets::seeded_terrain(seeded).terrain));
    CHECK(map->worm_places > 0);

    // The same seed, the same map; another, another.
    CHECK(build_match_map(wh::game::seeded_map(SEED), game.folder().root()) == map);
    const auto other = build_match_map(wh::game::seeded_map(OTHER_SEED), game.folder().root());
    REQUIRE(other.has_value());
    CHECK(other->picture != map->picture);
}

TEST_CASE("a seed's map as a generated map's header is the same map, and a header is its own", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const auto seeded = wh::game::seeded_map(SEED);
    const wh::assets::MapHeader header = wh::game::map_header(seeded).value();
    CHECK(header.no_indestructible_border != 0);
    CHECK(header.spawn_quota == wh::assets::DEFAULT_SPAWN_QUOTA);
    CHECK(build_match_map(header, game.folder().root()) == build_match_map(seeded, game.folder().root()));

    CHECK(wh::game::map_header(header) == header);
}

TEST_CASE("the map library lists its 52 maps as WA's map list does, by name ignoring case", "[game]") {
    const std::vector<std::string_view> maps = wh::game::library_maps();
    REQUIRE(maps.size() == wh::assets::IMAGE_LANDSCAPE_COUNT);
    CHECK(std::ranges::is_sorted(maps, wh::ids::less_ignoring_case));
    for (const wh::assets::ImageLandscape& landscape : wh::assets::image_landscapes()) {
        CHECK(std::ranges::count(maps, landscape.name) == 1);
    }
}

TEST_CASE("a map of the map library is built from its picture with the seed picked for it", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::testing::install_library_map(game, LIBRARY_MAP);
    const wh::game::LibraryMap library{.name = std::string(LIBRARY_MAP), .seed = SEED};
    const auto map = build_match_map(library, game.folder().root());
    REQUIRE(map.has_value());
    CHECK(map->picture.width == MAP_PICTURE_WIDTH);
    CHECK(map->worm_places > 0);
    // Its theme is none of the list's.
    CHECK(map->theme.empty());
    CHECK(build_match_map(library, game.folder().root()) == map);
    // Its objects are the seed's: another seed, another map.
    const auto reseeded = build_match_map(wh::game::LibraryMap{.name = std::string(LIBRARY_MAP), .seed = OTHER_SEED},
                                          game.folder().root());
    REQUIRE(reseeded.has_value());
    CHECK(reseeded->picture != map->picture);

    // It has no generated map's header.
    CHECK_FALSE(wh::game::map_header(library));

    // A name the library doesn't hold.
    const auto missing = build_match_map(wh::game::LibraryMap{.name = "Nowhere", .seed = SEED}, game.folder().root());
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error() == "the map library has no Nowhere");
}

TEST_CASE("a map file is built as the game builds data\\current.thm", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);

    // A generated map's file is the map its header makes.
    const wh::assets::MapHeader header = forest_header();
    const auto header_bytes = wh::assets::write_map_header(header);
    const wh::game::MapFile generated = map_file(wh::assets::ThmType::GENERATED, header_bytes);
    const auto built = build_match_map(generated, game.folder().root());
    REQUIRE(built.has_value());
    CHECK(built == build_match_map(header, game.folder().root()));
    CHECK(built->theme == "Forest");
    CHECK(wh::game::map_header(generated) == header);

    // A picture map, on its theme's Custom folder.
    const wh::game::MapFile picture = picture_map_file();
    game.archive(wh::assets::land_level_archive_path(wh::assets::ThmType::PNG, FOREST).value(),
                 wh::assets::test::terrain_records());
    const auto drawn = build_match_map(picture, game.folder().root());
    REQUIRE(drawn.has_value());
    CHECK(drawn->theme == "Forest");
    CHECK(drawn->worm_places > 0);
    CHECK(wh::game::map_header(picture).value().variant == -1);

    // A file the game's theme loader refuses.
    const wh::game::MapFile broken{.thm = {2, 0, 0}};
    const auto refused = build_match_map(broken, game.folder().root());
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == "the map file doesn't read");
    CHECK_FALSE(wh::game::map_header(broken));
}

TEST_CASE("a theme shows by the theme list's own name, so the dashed themes stay apart from their twins", "[game]") {
    constexpr std::uint32_t DASHED_DESERT = 1;
    constexpr std::uint32_t DESERT = 8;
    constexpr std::uint32_t DASHED_FOREST = 3;
    CHECK(wh::game::theme_name(DASHED_DESERT) == "-Desert");
    CHECK(wh::game::theme_name(DESERT) == "Desert");
    CHECK(wh::game::theme_name(DASHED_FOREST) != wh::game::theme_name(FOREST));
    CHECK(wh::game::theme_name(static_cast<std::uint32_t>(wh::assets::TERRAIN_COUNT)).empty());

    // A seed whose theme is one of the dashed five shows it with its dash.
    constexpr std::uint32_t BEACH_SEED = 0x1357'9BDF;
    const wh::assets::SeededMap seeded{.rolling_seed = BEACH_SEED,
                                       .logic_version = wh::match_setup::LIVE_LOGIC_VERSION};
    const auto listed = wh::assets::terrain_name(wh::assets::seeded_terrain(seeded).terrain);
    REQUIRE(listed.value().starts_with('-'));
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const auto map = build_match_map(wh::game::seeded_map(BEACH_SEED), game.folder().root());
    REQUIRE(map.has_value());
    CHECK(map->theme == listed.value());
}

TEST_CASE("a generated map is built from its header, on its theme", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const wh::assets::MapHeader header = forest_header();
    const auto map = build_match_map(header, game.folder().root());
    REQUIRE(map.has_value());
    CHECK(map->theme == "Forest");
    CHECK(map->worm_places > 0);
    CHECK(map->picture.width == MAP_PICTURE_WIDTH);

    // Another outline, another map.
    wh::assets::MapHeader other = header;
    other.variant = 0;
    CHECK(build_match_map(other, game.folder().root())->picture != map->picture);
}

TEST_CASE("a map can't be built without the game's themes, and says so", "[game]") {
    const TempFolder empty("wh-app-game-map");
    const auto map = build_match_map(wh::game::seeded_map(SEED), empty.root());
    REQUIRE_FALSE(map.has_value());
    CHECK(map.error().starts_with("the map can't be built: "));
}
