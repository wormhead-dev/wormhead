// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <support/png_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace {

using wh::assets::MapHeader;
using wh::assets::MapPicture;
using wh::game::MapEdit;
using wh::match_setup::StepWay;
using wh::shopper_map_generator::ShopperStyle;

constexpr std::uint32_t SEED = 0x1234'5678;
constexpr std::uint32_t OBJECT_SEED = 0x0BAD'CAFE;

MapHeader header(std::int32_t bridges, std::int32_t objects) {
    return MapHeader{.seed = SEED,
                     .object_seed = OBJECT_SEED,
                     .cavern = 0,
                     .variant = 1,
                     .no_indestructible_border = 1,
                     .objects_percent = objects,
                     .bridges_percent = bridges,
                     .water_percent = 0,
                     .terrain_word = wh::assets::pack_terrain({.index = 0, .version = 0}),
                     .reserved = 0,
                     .spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA};
}

}  // namespace

TEST_CASE("the editor starts on a seeded map as the game rolls it", "[game]") {
    const auto source = wh::game::seeded_map(SEED);
    const wh::assets::SeededTerrain rolled = wh::assets::seeded_terrain(std::get<wh::assets::SeededMap>(source));
    const MapEdit edit(source);
    CHECK(edit.map().seed == rolled.request.seed);
    CHECK(edit.map().object_seed == rolled.request.object_seed);
    CHECK(edit.map().variant == rolled.request.variant);
    CHECK(edit.map().cavern == 0);
    CHECK(edit.map().objects_percent == rolled.request.objects_percent);
    CHECK(edit.map().bridges_percent == rolled.request.bridges_percent);
    CHECK(edit.map().terrain().index == rolled.terrain);
    CHECK_FALSE(edit.indestructible_border());

    // A generated map starts as it is.
    const MapEdit drawn(header(0, 0));
    CHECK(drawn.map() == header(0, 0));
}

TEST_CASE("a shape rolls a new map of its outline, island or cavern", "[game]") {
    MapEdit edit(header(0, 0));
    CHECK(edit.shape() == 1);
    edit.roll(6, 7, 8);
    CHECK(edit.shape() == 6);
    CHECK(edit.map().cavern == 1);
    CHECK(edit.map().variant == 2);
    CHECK(edit.map().seed == 7);
    CHECK(edit.map().object_seed == 8);
    CHECK(edit.map().spawn_quota == wh::assets::DEFAULT_SPAWN_QUOTA);
    edit.roll(-1, 7, 8);
    CHECK(edit.shape() == 0);
    edit.roll(wh::game::MAP_SHAPES, 7, 8);
    CHECK(edit.shape() == wh::game::MAP_SHAPES - 1);

    // An outline past 3 builds as 3.
    MapHeader past = header(0, 0);
    past.variant = 6;
    CHECK(MapEdit(past).shape() == 3);
}

TEST_CASE("reseed steps the object seed alone", "[game]") {
    MapEdit edit(header(0, 0));
    edit.reseed();
    CHECK(edit.map().object_seed == OBJECT_SEED * 1'664'525U + 1'013'904'223U);
    CHECK(edit.map().seed == SEED);
}

TEST_CASE("the bridges and the objects step a ninth at a time, from the frame the map's percent shows", "[game]") {
    // 40 percent shows as frame 4, of 44 percent.
    MapEdit edit(header(40, 100));
    CHECK(edit.map().bridges_percent == 40);
    edit.step_bridges(StepWay::UP);
    CHECK(edit.map().bridges_percent == 55);
    edit.step_bridges(StepWay::DOWN);
    edit.step_bridges(StepWay::DOWN);
    CHECK(edit.map().bridges_percent == 33);

    // Going round at the ends: 100 percent is the last frame.
    edit.step_objects(StepWay::UP);
    CHECK(edit.map().objects_percent == 0);
    edit.step_objects(StepWay::DOWN);
    CHECK(edit.map().objects_percent == 100);
}

TEST_CASE("the theme steps through the game's 29, going round, and the border goes on and off", "[game]") {
    MapEdit edit(header(0, 0));
    edit.step_theme(StepWay::DOWN);
    CHECK(edit.map().terrain().index == 28);
    edit.step_theme(StepWay::UP);
    CHECK(edit.map().terrain().index == 0);
    for (int step = 0; step < 26; ++step) {
        edit.step_theme(StepWay::UP);
    }

    // Tools, which the game inserted into its list.
    CHECK(edit.map().terrain().index == wh::assets::INSERTED_TERRAIN);
    CHECK(wh::assets::terrain_name(edit.map().terrain().index) == "Tools");
    edit.step_theme(StepWay::UP);
    CHECK(wh::assets::terrain_name(edit.map().terrain().index) == "Tribal");

    CHECK_FALSE(edit.indestructible_border());
    edit.step_border();
    CHECK(edit.indestructible_border());
    CHECK(edit.map().no_indestructible_border == 0);
    edit.step_border();
    CHECK_FALSE(edit.indestructible_border());
}

TEST_CASE(
    "a map the generator doesn't make opens the editor on seed 0's random map, and a picture's file as a colour map",
    "[game]") {
    const MapEdit first(wh::game::seeded_map(0));
    CHECK(MapEdit(wh::game::LibraryMap{.name = "Bridge", .seed = SEED}).map() == first.map());
    // A map file that doesn't read.
    CHECK(MapEdit(wh::game::MapFile{.thm = {2, 0, 0}}).map() == first.map());
    CHECK_FALSE(MapEdit(wh::game::MapFile{.thm = {3, 0, 0}}).colour());
    CHECK_FALSE(MapEdit(wh::game::MapFile{.thm = {3, 0, 0, 0, 1}}).colour());
    constexpr std::uint32_t WIDTH = 640;
    constexpr std::uint32_t HEIGHT = 128;
    const std::vector<std::uint8_t> pixels(std::size_t{WIDTH} * HEIGHT, 1);
    const std::array<wh::assets::Rgb, 2> palette{{{0, 0, 0}, {110, 70, 30}}};
    wh::assets::test::PngBuilder png;
    png.ihdr(WIDTH, HEIGHT)
        .plte(palette)
        .chunk("waLV", wh::assets::write_map_chunk(header(0, 0)))
        .idat(wh::assets::test::deflate_bytes(wh::assets::test::raw_rows(pixels, WIDTH)))
        .iend();
    std::vector<std::uint8_t> picture{3, 0, 0, 0};
    const std::vector<std::uint8_t> png_bytes = png.take();
    picture.insert(picture.end(), png_bytes.begin(), png_bytes.end());
    const MapEdit colour(wh::game::MapFile{.thm = picture});
    REQUIRE(colour.colour());
    CHECK(colour.picture().value().pixels == pixels);
    MapHeader expected = header(0, 0);
    expected.objects_percent = first.map().objects_percent;
    expected.bridges_percent = first.map().bridges_percent;
    CHECK(colour.map() == expected);

    // A generated map's file opens on its header.
    std::vector<std::uint8_t> generated{2, 0, 0, 0};
    const auto bytes = wh::assets::write_map_header(header(1, 2));
    generated.insert(generated.end(), bytes.begin(), bytes.end());
    CHECK(MapEdit(wh::game::MapFile{.thm = generated}).map() == header(1, 2));
}

namespace {

// A colour map's picture as the editor holds one: entry 0 transparent.
MapPicture colour_picture(std::uint16_t colours) {
    MapPicture picture;
    picture.header = header(30, 60);
    picture.header.spawn_quota = 40;
    picture.header.water_percent = 25;
    picture.header.terrain_word = wh::assets::pack_terrain({.index = 5, .version = -1});
    picture.width = 640;
    picture.height = 64;
    picture.palette_count = colours;
    for (std::uint16_t entry = 1; entry < colours; ++entry) {
        picture.palette.at(entry) = wh::assets::Rgb{.red = static_cast<std::uint8_t>(entry), .green = 9, .blue = 9};
    }
    picture.pixels.resize(std::size_t{picture.width} * picture.height);
    for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
        picture.pixels[i] = static_cast<std::uint8_t>(i % colours);
    }
    return picture;
}

}  // namespace

TEST_CASE("a loaded picture is a colour map: its header, but the editor's bridges and objects", "[game]") {
    MapEdit edit(header(11, 22));
    CHECK_FALSE(edit.colour());
    edit.load_png(colour_picture(5));
    REQUIRE(edit.colour());
    MapHeader expected = colour_picture(5).header;
    expected.bridges_percent = 11;
    expected.objects_percent = 22;
    CHECK(edit.map() == expected);
    CHECK(edit.picture().value().palette_count == 5);

    // Water outside 0 to 100 loads as 0.
    MapPicture flooded = colour_picture(5);
    flooded.header.water_percent = 101;
    edit.load_png(flooded);
    CHECK(edit.map().water_percent == 0);
    flooded.header.water_percent = -1;
    edit.load_png(flooded);
    CHECK(edit.map().water_percent == 0);

    // A generated map loaded over it leaves colour mode.
    edit = MapEdit(wh::game::MatchMapSource(header(1, 2)));
    CHECK_FALSE(edit.colour());
}

TEST_CASE("a .CUS is a colour map of 1920 x 696, theme 0 of the version the editor had, version 0", "[game]") {
    MapEdit edit(header(11, 22));
    edit.step_theme(StepWay::UP);
    wh::assets::CusMap cus;
    cus.header = colour_picture(5).header;
    cus.header.reserved = 3;
    cus.picture.width = wh::assets::CLASSIC_MAP_WIDTH;
    cus.picture.height = wh::assets::CLASSIC_MAP_HEIGHT;
    cus.picture.palette_count = 65;
    cus.picture.palette.at(64) = wh::assets::Rgb{.red = 1, .green = 2, .blue = 3};
    cus.picture.pixels.assign(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT, 64);
    edit.load_cus(cus);
    REQUIRE(edit.colour());
    CHECK(edit.map().seed == cus.header.seed);
    CHECK(edit.map().bridges_percent == 11);
    CHECK(edit.map().terrain() == wh::assets::TerrainRef{.index = 0, .version = 0});
    CHECK(edit.map().spawn_quota == 0);
    CHECK(edit.map().reserved == 0);
    CHECK(edit.picture().value().width == wh::assets::CLASSIC_MAP_WIDTH);
    CHECK(edit.picture().value().height == wh::assets::CLASSIC_MAP_HEIGHT);
    CHECK(edit.picture().value().palette_count == 65);
    CHECK(edit.picture().value().palette.at(64) == wh::assets::Rgb{.red = 1, .green = 2, .blue = 3});
}

TEST_CASE("an .IMG or a .DAT is a colour map of its own size with a header of zeros but the border", "[game]") {
    MapEdit edit(header(11, 22));
    edit.step_theme(StepWay::UP);
    const std::int32_t version = edit.map().terrain().version;
    wh::assets::PalettedPicture picture{.width = 640, .height = 32, .palette = {}, .palette_count = 3, .pixels = {}};
    picture.palette.at(2) = wh::assets::Rgb{.red = 9, .green = 8, .blue = 7};
    picture.pixels.assign(std::size_t{640} * 32, 2);
    edit.load_picture(picture);
    REQUIRE(edit.colour());
    CHECK(edit.map().seed == 0);
    CHECK(edit.map().object_seed == 0);
    CHECK(edit.map().cavern == 0);
    CHECK(edit.map().variant == 0);
    CHECK_FALSE(edit.indestructible_border());
    CHECK(edit.map().water_percent == 0);
    CHECK(edit.map().bridges_percent == 11);
    CHECK(edit.map().objects_percent == 22);
    CHECK(edit.map().terrain() == wh::assets::TerrainRef{.index = 0, .version = version});
    CHECK(edit.map().spawn_quota == 0);
    CHECK(edit.picture().value().width == 640);
    CHECK(edit.picture().value().height == 32);
    CHECK(edit.picture().value().palette_count == 3);
    CHECK(edit.picture().value().pixels == picture.pixels);
    CHECK_FALSE(edit.unplayable_size());

    // It plays and saves as that picture.
    const auto png = wh::assets::read_map_png(edit.saved_png().value());
    REQUIRE(png.has_value());
    CHECK(png.value().pixels == picture.pixels);
    CHECK(png.value().palette.at(2) == picture.palette.at(2));
    CHECK(edit.source() == wh::game::MatchMapSource(edit.map_file()));
}

TEST_CASE("an imported picture is a colour map that keeps the header", "[game]") {
    MapEdit edit(header(11, 22));
    edit.step_theme(StepWay::UP);
    const MapHeader kept = edit.map();
    wh::assets::PalettedPicture picture{.width = 1920, .height = 696, .palette = {}, .palette_count = 65, .pixels = {}};
    picture.palette.at(1) = wh::assets::Rgb{.red = 9, .green = 8, .blue = 7};
    picture.pixels.assign(std::size_t{1920} * 696, 1);
    picture.pixels.front() = 0;
    edit.import_picture(picture);
    REQUIRE(edit.colour());
    CHECK(edit.map() == kept);
    CHECK(edit.picture().value().palette_count == 65);
    CHECK(edit.picture().value().pixels == picture.pixels);

    // It plays and saves as that picture.
    const auto png = wh::assets::read_map_png(edit.saved_png().value());
    REQUIRE(png.has_value());
    CHECK(png.value().pixels == picture.pixels);
    CHECK(png.value().palette.at(1) == picture.palette.at(1));
    CHECK(edit.source() == wh::game::MatchMapSource(edit.map_file()));
}

TEST_CASE("an .IMG or a .DAT of a size no match plays is unplayable", "[game]") {
    const auto sized = [](std::uint32_t width, std::uint32_t height) {
        MapEdit edit(header(0, 0));
        wh::assets::PalettedPicture picture{
            .width = width, .height = height, .palette = {}, .palette_count = 2, .pixels = {}};
        picture.pixels.assign(std::size_t{width} * height, 1);
        edit.load_picture(picture);
        return edit.unplayable_size();
    };
    CHECK(sized(16, 8));
    CHECK(sized(644, 36));
    CHECK(sized(28416, 32));
    CHECK_FALSE(sized(28408, 32));
    CHECK_FALSE(MapEdit(header(0, 0)).unplayable_size());
}

TEST_CASE("a picture loaded over another plays and saves as its own rows", "[game]") {
    // The rows the map plays, sends and saves, as read back from each.
    const auto rows = [](const MapEdit& edit) {
        const auto png = wh::assets::read_map_png(edit.saved_png().value_or(std::vector<std::uint8_t>{}));
        const auto thm = wh::assets::read_thm(edit.map_file().thm);
        const bool same = edit.source() == wh::game::MatchMapSource(edit.map_file());
        return png.has_value() && thm.has_value() && same && png.value().pixels == thm.value().picture.value().pixels
                   ? png.value().pixels
                   : std::vector<std::uint8_t>{};
    };

    MapEdit edit(header(11, 22));
    const MapPicture first = colour_picture(5);
    edit.load_png(first);
    CHECK(rows(edit) == first.pixels);

    MapPicture second = colour_picture(7);
    second.height = 32;
    second.pixels.assign(std::size_t{second.width} * second.height, 6);
    edit.load_png(second);
    CHECK(rows(edit) == second.pixels);
    CHECK(edit.picture().value().palette_count == 7);

    wh::assets::CusMap cus;
    cus.header = first.header;
    cus.picture.width = wh::assets::CLASSIC_MAP_WIDTH;
    cus.picture.height = wh::assets::CLASSIC_MAP_HEIGHT;
    cus.picture.palette_count = 65;
    cus.picture.pixels.assign(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT, 64);
    edit.load_cus(cus);
    CHECK(rows(edit) == cus.picture.pixels);
    CHECK(edit.picture().value().palette_count == 65);
}

TEST_CASE("a colour map keeps its shape and sliders, reseeds its seed and keeps its theme's version", "[game]") {
    MapEdit edit(header(11, 22));
    edit.load_png(colour_picture(5));
    const MapEdit loaded = edit;
    edit.roll(3, 1, 2);
    edit.step_bridges(StepWay::UP);
    edit.step_objects(StepWay::DOWN);
    CHECK(edit == loaded);

    // The map played, sent and saved follows each change: its header, its
    // last word 0.
    const auto follows = [&edit] {
        MapHeader written = edit.map();
        written.reserved = 0;
        const wh::game::MapFile file = edit.map_file();
        const auto thm = wh::assets::read_thm(file.thm);
        const auto png = wh::assets::read_map_png(edit.saved_png().value_or(std::vector<std::uint8_t>{}));
        return thm.has_value() && png.has_value() && thm.value().header == written && png.value().header == written &&
               edit.source() == wh::game::MatchMapSource(file);
    };
    CHECK(follows());
    edit.reseed();
    CHECK(edit.map().seed == (SEED * 1'664'525U) + 1'013'904'223U);
    CHECK(edit.map().object_seed == OBJECT_SEED);
    CHECK(follows());
    edit.step_theme(StepWay::UP);
    CHECK(edit.map().terrain() == wh::assets::TerrainRef{.index = 6, .version = -1});
    CHECK(follows());
    edit.step_border();
    CHECK(edit.indestructible_border());
    CHECK(follows());
}

TEST_CASE("a colour map plays and saves as a PNG of its header, and has too many colours over 113", "[game]") {
    MapEdit edit(header(11, 22));
    MapPicture picture = colour_picture(static_cast<std::uint16_t>(wh::assets::MOST_MAP_COLOURS));
    picture.header.reserved = 7;
    edit.load_png(picture);
    CHECK_FALSE(edit.too_many_colours());
    const auto source = edit.source();
    CHECK(source == wh::game::MatchMapSource(edit.map_file()));
    const auto* file = std::get_if<wh::game::MapFile>(&source);
    REQUIRE(file != nullptr);
    const auto thm = wh::assets::read_thm(file->thm);
    REQUIRE(thm);
    CHECK(thm->type == wh::assets::ThmType::PNG);
    MapHeader written = edit.map();
    written.reserved = 0;
    CHECK(thm->header == written);
    CHECK(thm.value().picture.value().pixels == picture.pixels);

    const auto png = edit.saved_png();
    REQUIRE(png);
    CHECK(std::vector<std::uint8_t>(file->thm.begin() + 4, file->thm.end()) == png.value());

    // Opened again from its file, it is the same map, with the sliders of
    // the editor it opens in.
    const MapEdit again(source);
    written.bridges_percent = again.map().bridges_percent;
    written.objects_percent = again.map().objects_percent;
    CHECK(again.map() == written);
    CHECK(again.picture().value().pixels == picture.pixels);

    edit.load_png(colour_picture(static_cast<std::uint16_t>(wh::assets::MOST_MAP_COLOURS + 1)));
    CHECK(edit.too_many_colours());

    // A generated map plays as its header, its file is type 2, and it has
    // no PNG.
    const MapEdit generated(header(1, 2));
    CHECK_FALSE(generated.too_many_colours());
    CHECK(generated.source() == wh::game::MatchMapSource(header(1, 2)));
    CHECK(generated.map_file().thm == wh::assets::write_generated_thm(header(1, 2)));
    CHECK_FALSE(generated.saved_png());

    // Its header as it changes.
    MapEdit changed(header(1, 2));
    const auto plays_header = [&changed] { return changed.source() == wh::game::MatchMapSource(changed.map()); };
    changed.roll(5, 3, 4);
    CHECK(plays_header());
    changed.reseed();
    CHECK(plays_header());
    changed.step_theme(StepWay::DOWN);
    CHECK(plays_header());
    changed.step_bridges(StepWay::UP);
    CHECK(plays_header());
    changed.step_objects(StepWay::UP);
    CHECK(plays_header());
    changed.step_border();
    CHECK(plays_header());
}

TEST_CASE("a colour map of too many colours is cut to 113, its header and transparent pixels kept", "[game]") {
    MapEdit edit(header(11, 22));
    const MapPicture many = colour_picture(static_cast<std::uint16_t>(wh::assets::MOST_MAP_COLOURS + 1));
    edit.load_png(many);
    const MapHeader kept = edit.map();
    edit.cut_colours();
    CHECK_FALSE(edit.too_many_colours());
    CHECK(edit.map() == kept);
    const MapPicture& cut = edit.picture().value();
    CHECK(cut.width == many.width);
    CHECK(cut.palette_count == wh::assets::MOST_MAP_COLOURS);
    REQUIRE(cut.pixels.size() == many.pixels.size());
    for (std::size_t at = 0; at < cut.pixels.size(); ++at) {
        CHECK((cut.pixels[at] == 0) == (many.pixels[at] == 0));
    }

    // The match plays the cut picture.
    const auto source = edit.source();
    const auto* file = std::get_if<wh::game::MapFile>(&source);
    REQUIRE(file != nullptr);
    const auto thm = wh::assets::read_thm(file->thm);
    REQUIRE(thm);
    CHECK(thm.value().picture.value().pixels == cut.pixels);

    // A map of 113 colours or fewer, and a generated map, stay as they are.
    const MapEdit cut_once = edit;
    edit.cut_colours();
    CHECK(edit == cut_once);
    MapEdit generated(header(1, 2));
    generated.cut_colours();
    CHECK(generated == MapEdit(header(1, 2)));
}

namespace {

// A drawn map's land: earth from `earth_from`'s row down.
std::vector<std::uint8_t> drawn_land(std::size_t earth_from) {
    std::vector<std::uint8_t> pixels(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT, 0);
    std::ranges::fill(std::span(pixels).subspan(earth_from * wh::assets::CLASSIC_MAP_WIDTH), std::uint8_t{1});
    return wh::assets::ltri::encode(wh::assets::CLASSIC_MAP_WIDTH, pixels);
}

constexpr std::int32_t shape_of(ShopperStyle style) {
    return wh::game::FIRST_SHOPPER_SHAPE + std::to_underlying(style);
}

// The editor's map as the match reads it.
wh::assets::ThmFile used(const MapEdit& edit) {
    auto thm = wh::assets::read_thm(edit.map_file().thm);
    REQUIRE(thm.has_value());
    return thm.value();
}

}  // namespace

TEST_CASE("a Shopper shape asks for its land, and the map stays as it was until it is there", "[game]") {
    MapEdit edit(header(30, 60));
    const MapEdit before = edit;
    CHECK_FALSE(edit.making().has_value());
    edit.roll(shape_of(ShopperStyle::ROOMS), 7, 8);
    CHECK(edit.making() == wh::shopper_map_generator::ShopperMapRequest{.style = ShopperStyle::ROOMS, .seed = 7});
    CHECK(edit.shape() == shape_of(ShopperStyle::ROOMS));
    CHECK(edit.source() == before.source());
    CHECK_FALSE(edit.drawn());

    // The theme stepped meanwhile is the new map's.
    edit.step_theme(StepWay::UP);
    const auto theme = edit.map().terrain();
    const std::vector<std::uint8_t> land = drawn_land(400);
    edit.take_shopper_land(land);
    CHECK_FALSE(edit.making().has_value());
    REQUIRE(edit.drawn());
    CHECK_FALSE(edit.shapeless());
    CHECK(edit.shape() == shape_of(ShopperStyle::ROOMS));
    CHECK(edit.map().seed == 7);
    CHECK(edit.map().object_seed == 8);
    CHECK(edit.map().terrain() == theme);
    CHECK(edit.map().objects_percent == 0);
    CHECK(edit.map().bridges_percent == 0);
    CHECK(edit.map().no_indestructible_border == before.map().no_indestructible_border);

    const wh::assets::ThmFile file = used(edit);
    CHECK(file.type == wh::assets::ThmType::DRAWN);
    CHECK(file.header == edit.map());
    CHECK(file.ltri_picture == land);
    CHECK_FALSE(wh::assets::check_map_header(file.header).has_value());
    CHECK(edit.source() == wh::game::MatchMapSource(edit.map_file()));
}

TEST_CASE("a Shopper map's theme, objects, bridges and border change on the same land", "[game]") {
    MapEdit edit(header(30, 60));
    const std::vector<std::uint8_t> land = drawn_land(400);
    edit.roll(shape_of(ShopperStyle::CITY), 7, 8);
    edit.take_shopper_land(land);
    const wh::assets::MapHeader made = edit.map();
    edit.step_theme(StepWay::UP);
    edit.step_objects(StepWay::UP);
    edit.step_bridges(StepWay::UP);
    edit.step_border();
    edit.reseed();
    CHECK(edit.map().terrain() != made.terrain());
    CHECK(edit.map().objects_percent > 0);
    CHECK(edit.map().bridges_percent > 0);
    CHECK(edit.indestructible_border());
    CHECK(edit.map().object_seed != made.object_seed);
    CHECK(used(edit).header == edit.map());
    CHECK(used(edit).ltri_picture == land);

    // Another Shopper map keeps the sliders as they are now.
    const std::int32_t objects = edit.map().objects_percent;
    edit.roll(shape_of(ShopperStyle::FLY), 9, 10);
    edit.take_shopper_land(drawn_land(500));
    CHECK(edit.map().objects_percent == objects);
    CHECK(used(edit).ltri_picture == drawn_land(500));

    // An island has the ones the generated map before had.
    edit.roll(2, 11, 12);
    CHECK_FALSE(edit.drawn());
    CHECK(edit.shape() == 2);
    CHECK(edit.map().objects_percent == 60);
    CHECK(edit.map().bridges_percent == 30);
    CHECK(edit.source() == wh::game::MatchMapSource(edit.map()));
}

TEST_CASE("the objects, bridges and New objects changed while a Shopper map is made are that map's", "[game]") {
    const MapEdit before(header(30, 60));
    MapEdit edit = before;
    edit.roll(shape_of(ShopperStyle::FLY), 7, 8);
    CHECK(edit.objects_percent() == 0);
    CHECK(edit.bridges_percent() == 0);
    edit.step_objects(StepWay::UP);
    edit.step_bridges(StepWay::UP);
    edit.step_bridges(StepWay::UP);
    edit.reseed();
    CHECK(edit.objects_percent() == 11);
    CHECK(edit.bridges_percent() == 22);
    // The map there is stays as it was.
    CHECK(edit.map() == before.map());
    CHECK(edit.source() == before.source());

    // The seeds the same Shopper map has once Reseed is pressed on it.
    MapEdit reseeded = before;
    reseeded.roll(shape_of(ShopperStyle::FLY), 7, 8);
    reseeded.take_shopper_land(drawn_land(400));
    reseeded.reseed();
    edit.take_shopper_land(drawn_land(400));
    CHECK(edit.map().objects_percent == 11);
    CHECK(edit.map().bridges_percent == 22);
    CHECK(edit.objects_percent() == 11);
    CHECK(edit.bridges_percent() == 22);
    CHECK(edit.map().object_seed == reseeded.map().object_seed);
    CHECK(used(edit).header == edit.map());

    // Another one asked for before the first is made goes on from the same
    // sliders, with its own object seed.
    edit.roll(shape_of(ShopperStyle::ROOMS), 9, 10);
    edit.step_objects(StepWay::UP);
    edit.reseed();
    edit.roll(shape_of(ShopperStyle::CITY), 11, 12);
    CHECK(edit.objects_percent() == 22);
    edit.take_shopper_land(drawn_land(500));
    CHECK(edit.map().objects_percent == 22);
    CHECK(edit.map().bridges_percent == 22);
    CHECK(edit.map().object_seed == 12);

    // An island still has the ones the generated map before had, one shown
    // before the land is there too.
    MapEdit left = before;
    left.roll(shape_of(ShopperStyle::FLY), 7, 8);
    left.step_objects(StepWay::UP);
    left.roll(2, 11, 12);
    edit.roll(2, 11, 12);
    for (const MapEdit& island : {left, edit}) {
        CHECK(island.map().objects_percent == 60);
        CHECK(island.map().bridges_percent == 30);
        CHECK(island.objects_percent() == 60);
        CHECK(island.bridges_percent() == 30);
        CHECK(island.map().object_seed == 12);
    }
}

TEST_CASE("the changes to a Shopper map that isn't made go with it", "[game]") {
    MapEdit drawn(header(30, 60));
    drawn.roll(shape_of(ShopperStyle::FLY), 7, 8);
    drawn.take_shopper_land(drawn_land(400));
    drawn.step_objects(StepWay::UP);
    for (const MapEdit& before : {MapEdit(header(30, 60)), drawn}) {
        MapEdit edit = before;
        edit.roll(shape_of(ShopperStyle::ROOMS), 9, 10);
        edit.step_objects(StepWay::UP);
        edit.step_bridges(StepWay::DOWN);
        edit.reseed();
        edit.take_shopper_land(std::nullopt);
        CHECK(edit == before);
    }
}

TEST_CASE("a Shopper map that isn't made, or isn't waited for, leaves the map as it was", "[game]") {
    const MapEdit before(header(30, 60));
    MapEdit none = before;
    none.roll(shape_of(ShopperStyle::FLY), 7, 8);
    none.take_shopper_land(std::nullopt);
    CHECK(none == before);

    MapEdit unasked = before;
    unasked.take_shopper_land(drawn_land(400));
    CHECK(unasked == before);

    // Another shape rolled, or a picture loaded, takes its place.
    MapEdit island = before;
    island.roll(shape_of(ShopperStyle::FLY), 7, 8);
    island.roll(1, 9, 10);
    CHECK_FALSE(island.making().has_value());
    CHECK(island.shape() == 1);
    MapEdit picture = before;
    picture.roll(shape_of(ShopperStyle::FLY), 7, 8);
    picture.load_png(colour_picture(2));
    CHECK_FALSE(picture.making().has_value());
    // A picture's shapes are off.
    picture.roll(shape_of(ShopperStyle::FLY), 7, 8);
    CHECK_FALSE(picture.making().has_value());
}

TEST_CASE("a drawn map opens again as it was, a Shopper map in its style and another with no shape", "[game]") {
    MapEdit edit(header(30, 60));
    edit.roll(shape_of(ShopperStyle::PLATFORMS), 7, 8);
    edit.take_shopper_land(drawn_land(400));
    const MapEdit again(edit.source());
    CHECK(again.source() == edit.source());
    CHECK(again.map() == edit.map());
    CHECK(again.shape() == shape_of(ShopperStyle::PLATFORMS));

    // The file alone doesn't say the style.
    MapEdit drawn(wh::game::MapFile{.thm = edit.map_file().thm});
    CHECK(drawn.drawn());
    CHECK(drawn.shapeless());
    CHECK(drawn.map() == edit.map());
    CHECK(drawn.shape() == 0);
    // Nor has a cavern someone drew.
    wh::assets::MapHeader cavern = edit.map();
    cavern.cavern = 1;
    drawn.load_drawn(cavern, drawn_land(400));
    CHECK(drawn.shapeless());
    CHECK(drawn.shape() == 0);
    // A shape rolled leaves it.
    drawn.roll(shape_of(ShopperStyle::CITY), 9, 10);
    CHECK_FALSE(drawn.shapeless());
    CHECK(drawn.shape() == shape_of(ShopperStyle::CITY));
    drawn.roll(3, 9, 10);
    CHECK_FALSE(drawn.drawn());
    CHECK(drawn.map().objects_percent == MapEdit(wh::game::seeded_map(0)).map().objects_percent);
}

TEST_CASE("a Shopper map has no water, which its land isn't made for, and a map loaded keeps its own", "[game]") {
    wh::assets::MapHeader wet = header(30, 60);
    wet.water_percent = 10;
    MapEdit bit(header(30, 60));
    bit.load_drawn(wet, drawn_land(300));
    bit.step_theme(StepWay::UP);
    bit.step_objects(StepWay::UP);
    CHECK(used(bit).header.water_percent == 10);

    for (const MapEdit& before : {MapEdit(wh::game::MatchMapSource(wet)), bit}) {
        MapEdit none = before;
        none.roll(shape_of(ShopperStyle::CITY), 7, 8);
        none.take_shopper_land(std::nullopt);
        CHECK(none == before);

        MapEdit edit = before;
        edit.roll(shape_of(ShopperStyle::CITY), 7, 8);
        CHECK(edit.map().water_percent == 10);
        edit.take_shopper_land(drawn_land(400));
        CHECK(edit.map().water_percent == 0);
        CHECK(used(edit).header.water_percent == 0);
        CHECK(wh::assets::read_lev(edit.saved_bit().value()).value().water_percent == 0);
    }

    // An island has the water the generated map before had, as its sliders.
    MapEdit island{wh::game::MatchMapSource(wet)};
    island.roll(shape_of(ShopperStyle::CITY), 7, 8);
    island.take_shopper_land(drawn_land(400));
    island.roll(1, 9, 10);
    CHECK(island.map().water_percent == 10);
    bit.roll(1, 9, 10);
    CHECK(bit.map().water_percent == 0);
}

TEST_CASE("a picture imported over a drawn map keeps the drawn map's header", "[game]") {
    MapEdit shopper(header(30, 60));
    shopper.roll(shape_of(ShopperStyle::CITY), 7, 8);
    shopper.take_shopper_land(drawn_land(400));
    MapEdit loaded(header(30, 60));
    loaded.load_drawn(header(44, 77), drawn_land(400));
    for (const MapEdit& drawn : {shopper, loaded}) {
        MapEdit edit = drawn;
        wh::assets::PalettedPicture picture{
            .width = 1920, .height = 696, .palette = {}, .palette_count = 2, .pixels = {}};
        picture.pixels.assign(std::size_t{1920} * 696, 1);
        edit.import_picture(picture);
        REQUIRE(edit.colour());
        CHECK_FALSE(edit.drawn());
        CHECK(edit.map() == drawn.map());
        const auto png = wh::assets::read_map_png(edit.saved_png().value());
        REQUIRE(png.has_value());
        CHECK(png.value().header.objects_percent == drawn.map().objects_percent);
        CHECK(png.value().header.bridges_percent == drawn.map().bridges_percent);
    }
}

TEST_CASE("a drawn map saves as its file without the type, and any other map as no .BIT", "[game]") {
    MapEdit edit(header(30, 60));
    CHECK_FALSE(edit.saved_bit().has_value());
    edit.roll(shape_of(ShopperStyle::CITY), 7, 8);
    edit.take_shopper_land(drawn_land(400));
    std::vector<std::uint8_t> expected = wh::assets::write_drawn_thm(edit.map(), drawn_land(400));
    expected.erase(expected.begin(), expected.begin() + wh::assets::THM_TYPE_BYTES);
    CHECK(edit.saved_bit() == expected);
    CHECK_FALSE(edit.saved_png().has_value());

    // A picture loaded over it keeps its sliders.
    edit.step_objects(StepWay::UP);
    edit.load_png(colour_picture(2));
    CHECK_FALSE(edit.drawn());
    CHECK_FALSE(edit.saved_bit().has_value());
    CHECK(edit.map().objects_percent == 11);
    CHECK(edit.map().bridges_percent == 0);
}
