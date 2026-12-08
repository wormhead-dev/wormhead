// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::load_land_art: land.dat's art in the landscape's bank, cleared
// under the water, and the level art or a blank tile.
#include <wh/renderer/art/land_art.hh>

#include <support/image_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::renderer::LandArtError;
using wh::renderer::testing::image_record;
using wh::renderer::testing::land_record;
using wh::renderer::testing::test_archive;

namespace {

constexpr Rgb RED{200, 0, 0};
constexpr Rgb GREEN{0, 200, 0};
constexpr Rgb BLUE{0, 0, 200};

std::vector<std::uint8_t> land(std::uint32_t theme_flag, bool masks = true) {
    const std::vector<std::uint8_t> art_rows(16, 1);
    const std::vector<std::uint8_t> mask_rows(4, 0x0F);  // pixel x is bit x
    return land_record({.water_bottom_percent = 50,
                        .theme_art_flag = theme_flag,
                        .art = image_record(4, 4, {RED, GREEN}, art_rows, false, false),
                        .collision = masks ? image_record(4, 4, {}, mask_rows, true, false)
                                           : image_record(4, 4, {RED}, art_rows, false, false),
                        .mask = masks ? image_record(4, 4, {}, mask_rows, true, false)
                                      : image_record(4, 4, {RED}, art_rows, false, false)});
}

wh::assets::DirArchive level_archive() {
    std::vector<std::uint8_t> grass_row(130, 1);
    grass_row.at(128) = 2;
    return test_archive({{.name = "soil.img", .record = image_record(2, 2, {BLUE}, {1, 0, 0, 1})},
                         {.name = "grass.img", .record = image_record(130, 1, {RED, GREEN}, grass_row)}});
}

}  // namespace

TEST_CASE("the land's colours go to the bank and its rows under the water are cleared", "[land-art]") {
    const auto level = level_archive();
    PaletteRegistry bank(138, 249);
    const auto art = wh::renderer::load_land_art(land(1), &level, bank, {});
    REQUIRE(art.has_value());
    const wh::assets::Land& read = art.value().land;
    CHECK(read.art.pixel(0, 0) == 138);  // red, the bank's first
    CHECK(read.art.pixel(3, 1) == 138);
    CHECK(read.art.pixel(0, 2) == 0);  // 4 * (100 - 50) / 100 = 2 down
    CHECK(read.collision.value().pixel(0, 1) == 1);
    CHECK(read.collision.value().pixel(0, 2) == 0);
    CHECK(read.mask.value().pixel(0, 3) == 0);
    // The level art: soil.img the tile, grass.img's (128, 0) the fill.
    CHECK(art.value().level_art);
    CHECK(art.value().tile.width == 2);
    CHECK(art.value().fill_index == bank.find_or_add(GREEN).value());
    CHECK(art.value().edge_index == 0);
    // Without the theme flag a bank with room left takes the level art too.
    PaletteRegistry roomy(138, 249);
    const auto unflagged = wh::renderer::load_land_art(land(0), &level, roomy, {});
    REQUIRE(unflagged.has_value());
    CHECK(unflagged.value().level_art);
}

TEST_CASE("a water percent past the word wraps as WA.exe's arithmetic does", "[land-art]") {
    const auto level = level_archive();
    PaletteRegistry bank(138, 249);
    const std::vector<std::uint8_t> art_rows(16, 1);
    const std::vector<std::uint8_t> mask_rows(4, 0x0F);
    const auto record = land_record({.water_bottom_percent = 0x80000000u,
                                     .theme_art_flag = 1,
                                     .art = image_record(4, 4, {RED, GREEN}, art_rows, false, false),
                                     .collision = image_record(4, 4, {}, mask_rows, true, false),
                                     .mask = image_record(4, 4, {}, mask_rows, true, false)});
    const auto art = wh::renderer::load_land_art(record, &level, bank, {});
    REQUIRE(art.has_value());
    // 4 * (100 - INT_MIN) wraps to 400: the water line is row 4, under the art.
    CHECK(art.value().land.art.pixel(0, 3) == 138);
    CHECK(art.value().land.collision.value().pixel(0, 3) == 1);
}

TEST_CASE("a full bank without the theme flag takes a blank tile and the UI's fill", "[land-art]") {
    PaletteRegistry bank(138, 249);

    for (std::uint8_t shade = 1; shade <= 65; ++shade) {
        static_cast<void>(bank.find_or_add(Rgb{shade, shade, shade}));
    }

    const auto art = wh::renderer::load_land_art(land(0, false), nullptr, bank,
                                                 {.ui_fill = 7, .secondary_edge = 9, .local_build_560_to_1130 = true});
    REQUIRE(art.has_value());
    CHECK_FALSE(art.value().level_art);
    CHECK_FALSE(art.value().land.collision.has_value());
    CHECK(art.value().tile.width == 256);
    CHECK(art.value().tile.pixel(10, 10) == 0xFB);  // its empty pixels, for a build of 560..1130
    CHECK(art.value().fill_index == 7);
    CHECK(art.value().edge_index == 9);
}

TEST_CASE("the land's art or the level art that does not read stops it", "[land-art]") {
    PaletteRegistry bank(138, 249);
    const std::vector<std::uint8_t> garbage{1, 2, 3};
    CHECK(wh::renderer::load_land_art(garbage, nullptr, bank, {}).error() == LandArtError::LAND_UNREADABLE);
    CHECK(wh::renderer::load_land_art(land(1), nullptr, bank, {}).error() == LandArtError::LEVEL_ARCHIVE_MISSING);
    const auto no_grass = test_archive({{.name = "soil.img", .record = image_record(2, 2, {BLUE}, {1, 0, 0, 1})}});
    CHECK(wh::renderer::load_land_art(land(1), &no_grass, bank, {}).error() == LandArtError::SOIL_MISSING);
    const auto bad_soil = test_archive({{.name = "soil.img", .record = {1, 2, 3, 4}},
                                        {.name = "grass.img", .record = image_record(2, 2, {BLUE}, {1, 0, 0, 1})}});
    CHECK(wh::renderer::load_land_art(land(1), &bad_soil, bank, {}).error() == LandArtError::SOIL_MISSING);
    const auto past_soil =
        test_archive({{.name = "soil.img", .record = image_record(2, 2, {BLUE}, {1, 0, 0, 1}), .extra_size = 0x100000},
                      {.name = "grass.img", .record = image_record(2, 2, {BLUE}, {1, 0, 0, 1})}});
    CHECK(wh::renderer::load_land_art(land(1), &past_soil, bank, {}).error() == LandArtError::SOIL_MISSING);
}
