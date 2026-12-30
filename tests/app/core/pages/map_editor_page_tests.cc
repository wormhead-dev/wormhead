// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_editor_page.hh>

#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using wh::app::change_map;
using wh::app::map_editor_values;
using wh::app::map_step;
using wh::app::MapChange;
using wh::app::MapStep;
using wh::app::refused_map_change;
using wh::app::shape_rolled;
using wh::assets::MapHeader;
using wh::game::MapEdit;
using wh::match_setup::StepWay;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

constexpr std::uint32_t FOREST = 11;

MapEdit cavern_edit() {
    return MapEdit(MapHeader{.seed = 1,
                             .object_seed = 2,
                             .cavern = 1,
                             .variant = 2,
                             .no_indestructible_border = 0,
                             .objects_percent = 44,
                             .bridges_percent = 100,
                             .water_percent = 0,
                             .terrain_word = wh::assets::pack_terrain({.index = FOREST, .version = 0}),
                             .reserved = 0,
                             .spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA});
}

PageValue text(std::string_view value) { return std::string(value); }

// The cavern as a colour map of `colours` colours.
MapEdit colour_edit(std::uint16_t colours) {
    MapEdit edit = cavern_edit();
    wh::assets::MapPicture picture;
    picture.header = edit.map();
    picture.width = 640;
    picture.height = 32;
    picture.palette_count = colours;
    picture.pixels.assign(std::size_t{picture.width} * picture.height, 1);
    edit.load_png(picture);
    return edit;
}

}  // namespace

TEST_CASE("the Map editor shows the map's shape, theme, bridges, objects and border", "[app]") {
    CHECK(map_editor_values(cavern_edit()) == PageValues{{"shape", text("Cavern 3")},
                                                         {"theme", text("Forest")},
                                                         {"bridges", text("100 %")},
                                                         {"objects", text("44 %")},
                                                         {"border", text("On")},
                                                         {"colour", PageValue{false}},
                                                         {"drawn", PageValue{false}},
                                                         {"too_many_colours", PageValue{false}},
                                                         {"unplayable_size", PageValue{false}}});

    MapEdit island(wh::game::seeded_map(0));
    island.roll(0, 1, 2);
    const PageValues values = map_editor_values(island);
    CHECK(values.at("shape") == text("Island 1"));
    // A seeded map's border is the match's: the editor starts it with none.
    CHECK(values.at("border") == text("Off"));
}

TEST_CASE("the Map editor's actions name the change they ask for", "[app]") {
    CHECK(map_step("mapedit:use") == MapStep{});
    CHECK(map_step("mapedit:roll") == MapStep{.change = MapChange::ROLL, .way = StepWay::UP});
    CHECK(map_step("mapedit:reseed") == MapStep{.change = MapChange::RESEED, .way = StepWay::UP});
    CHECK(map_step("mapedit:shape:down") == MapStep{.change = MapChange::SHAPE, .way = StepWay::DOWN});
    CHECK(map_step("mapedit:theme:up") == MapStep{.change = MapChange::THEME, .way = StepWay::UP});
    CHECK(map_step("mapedit:bridges:down") == MapStep{.change = MapChange::BRIDGES, .way = StepWay::DOWN});
    CHECK(map_step("mapedit:objects:up") == MapStep{.change = MapChange::OBJECTS, .way = StepWay::UP});
    CHECK(map_step("mapedit:border:down") == MapStep{.change = MapChange::BORDER, .way = StepWay::DOWN});

    const std::string_view other =
        GENERATE(as<std::string_view>{}, "", "map:new", "mapedit:", "mapedit:shape:", "mapedit:shape:left",
                 "mapedit:water:up", "mapedit:usee", "editor:save");
    CAPTURE(other);
    CHECK(map_step(other) == std::nullopt);
}

TEST_CASE("the Map editor names a Shopper map's style, and a drawn map of no shape Drawn", "[app]") {
    MapEdit edit = cavern_edit();
    const auto shape = [&edit] { return map_editor_values(edit).at("shape"); };
    constexpr std::int32_t FIRST = wh::game::FIRST_SHOPPER_SHAPE;
    // Already as its land is made.
    for (const auto& [rolled, name] :
         std::to_array<std::pair<std::int32_t, std::string_view>>({{FIRST, "Shopper City"},
                                                                   {FIRST + 1, "Shopper Rooms"},
                                                                   {FIRST + 2, "Shopper Platforms"},
                                                                   {FIRST + 3, "Shopper Fly"}})) {
        edit.roll(rolled, 1, 2);
        CHECK(shape() == text(name));
        CHECK(map_editor_values(edit).at("drawn") == PageValue{false});
        // So do its sliders, not those of the map there still is.
        CHECK(map_editor_values(edit).at("objects") == text("0 %"));
        CHECK(map_editor_values(edit).at("bridges") == text("0 %"));
    }

    CHECK(change_map(edit, MapStep{.change = MapChange::OBJECTS, .way = StepWay::UP}));
    CHECK(map_editor_values(edit).at("objects") == text("11 %"));
    edit.load_drawn(edit.map(), {1});
    CHECK(shape() == text("Drawn"));
    CHECK(map_editor_values(edit).at("drawn") == PageValue{true});
    // It has no other map of its shape, and steps go in at either end.
    const MapStep another{.change = MapChange::ROLL, .way = StepWay::UP};
    const MapStep up{.change = MapChange::SHAPE, .way = StepWay::UP};
    const MapStep down{.change = MapChange::SHAPE, .way = StepWay::DOWN};
    CHECK(refused_map_change(edit, another));
    CHECK_FALSE(refused_map_change(edit, up));
    CHECK_FALSE(refused_map_change(edit, MapStep{.change = MapChange::OBJECTS, .way = StepWay::UP}));
    CHECK(shape_rolled(edit, up) == 0);
    CHECK(shape_rolled(edit, down) == wh::game::MAP_SHAPES - 1);
}

TEST_CASE("the Map editor's shape steps go round its twelve shapes; a new map keeps the shape", "[app]") {
    const MapEdit edit = cavern_edit();
    CHECK(shape_rolled(edit, MapStep{.change = MapChange::ROLL, .way = StepWay::UP}) == 6);
    CHECK(shape_rolled(edit, MapStep{.change = MapChange::SHAPE, .way = StepWay::UP}) == 7);
    CHECK(shape_rolled(edit, MapStep{.change = MapChange::SHAPE, .way = StepWay::DOWN}) == 5);

    MapEdit cavern = edit;
    cavern.roll(7, 1, 2);
    CHECK(shape_rolled(cavern, MapStep{.change = MapChange::SHAPE, .way = StepWay::UP}) == 8);
    MapEdit last = edit;
    last.roll(11, 1, 2);
    CHECK(shape_rolled(last, MapStep{.change = MapChange::ROLL, .way = StepWay::UP}) == 11);
    CHECK(shape_rolled(last, MapStep{.change = MapChange::SHAPE, .way = StepWay::UP}) == 0);
    MapEdit first = edit;
    first.roll(0, 1, 2);
    CHECK(shape_rolled(first, MapStep{.change = MapChange::SHAPE, .way = StepWay::DOWN}) == 11);
}

TEST_CASE("the Map editor's steppers change the map, but a new map waits for the app's seeds", "[app]") {
    const MapEdit before = cavern_edit();

    MapEdit theme = before;
    CHECK(change_map(theme, MapStep{.change = MapChange::THEME, .way = StepWay::UP}));
    CHECK(map_editor_values(theme).at("theme") != map_editor_values(before).at("theme"));

    MapEdit bridges = before;
    CHECK(change_map(bridges, MapStep{.change = MapChange::BRIDGES, .way = StepWay::UP}));
    CHECK(map_editor_values(bridges).at("bridges") == text("0 %"));

    MapEdit objects = before;
    CHECK(change_map(objects, MapStep{.change = MapChange::OBJECTS, .way = StepWay::DOWN}));
    CHECK(map_editor_values(objects).at("objects") == text("33 %"));

    // A percent between frames shows as it is, until it's stepped.
    MapHeader between = before.map();
    between.objects_percent = 30;
    MapEdit stepped{wh::game::MatchMapSource(between)};
    CHECK(map_editor_values(stepped).at("objects") == text("30 %"));
    CHECK(change_map(stepped, MapStep{.change = MapChange::OBJECTS, .way = StepWay::UP}));
    CHECK(map_editor_values(stepped).at("objects") == text("44 %"));

    MapEdit border = before;
    CHECK(change_map(border, MapStep{.change = MapChange::BORDER, .way = StepWay::DOWN}));
    CHECK(map_editor_values(border).at("border") == text("Off"));

    MapEdit reseeded = before;
    CHECK(change_map(reseeded, MapStep{.change = MapChange::RESEED, .way = StepWay::UP}));
    CHECK(reseeded.map().object_seed != before.map().object_seed);
    CHECK(reseeded.map().seed == before.map().seed);

    const MapChange waits = GENERATE(MapChange::SHAPE, MapChange::ROLL, MapChange::USE);
    CAPTURE(waits);
    MapEdit same = before;
    CHECK_FALSE(change_map(same, MapStep{.change = waits, .way = StepWay::UP}));
    CHECK(same == before);
}

TEST_CASE("a colour map is a picture, its shape and sliders are off, and at a size no match plays it isn't used",
          "[app]") {
    const MapEdit colour = colour_edit(2);
    const PageValues values = map_editor_values(colour);
    CHECK(values.at("shape") == text("Picture"));
    CHECK(values.at("colour") == PageValue{true});
    CHECK(values.at("too_many_colours") == PageValue{false});
    CHECK(values.at("unplayable_size") == PageValue{false});

    const auto refused = [](const MapEdit& edit, MapChange change) {
        return refused_map_change(edit, MapStep{.change = change, .way = StepWay::UP});
    };
    for (const MapChange off : {MapChange::SHAPE, MapChange::ROLL, MapChange::BRIDGES, MapChange::OBJECTS}) {
        CHECK(refused(colour, off));
        CHECK_FALSE(refused(cavern_edit(), off));
    }
    for (const MapChange on : {MapChange::RESEED, MapChange::THEME, MapChange::BORDER, MapChange::USE}) {
        CHECK_FALSE(refused(colour, on));
    }

    const MapEdit many = colour_edit(static_cast<std::uint16_t>(wh::assets::MOST_MAP_COLOURS + 1));
    CHECK(map_editor_values(many).at("too_many_colours") == PageValue{true});
    CHECK_FALSE(refused(many, MapChange::USE));

    MapEdit small = cavern_edit();
    wh::assets::PalettedPicture picture{.width = 16, .height = 8, .palette = {}, .palette_count = 2, .pixels = {}};
    picture.pixels.assign(std::size_t{16} * 8, 1);
    small.load_picture(picture);
    CHECK(map_editor_values(small).at("too_many_colours") == PageValue{false});
    CHECK(map_editor_values(small).at("unplayable_size") == PageValue{true});
    CHECK(refused(small, MapChange::USE));
    CHECK_FALSE(refused(cavern_edit(), MapChange::USE));
}
