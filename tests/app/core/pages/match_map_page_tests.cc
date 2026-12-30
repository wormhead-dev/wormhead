// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/match_map_page.hh>

#include <wh/assets/maps/map.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <string>
#include <variant>

using wh::app::match_map_values;
using wh::game::MatchMap;
using wh::rmlui::PageValues;

namespace {

using Built = std::expected<MatchMap, std::string>;

}  // namespace

TEST_CASE("the Map window shows the map built, its theme and its worm places", "[app]") {
    const Built built = MatchMap{.picture = {}, .theme = "Forest", .worm_places = 18};
    CHECK(match_map_values(&built) == PageValues{{"map_shown", true},
                                                 {"map_failed", false},
                                                 {"map_theme", std::string("Forest")},
                                                 {"map_places", std::string("18 worm places")}});

    const Built one = MatchMap{.picture = {}, .theme = "Snow", .worm_places = 1};
    CHECK(match_map_values(&one).at("map_places") == wh::rmlui::PageValue(std::string("1 worm place")));
}

TEST_CASE("the Map window is blank while its map is built, and says when it can't be", "[app]") {
    CHECK(match_map_values(nullptr) == PageValues{{"map_shown", false},
                                                  {"map_failed", false},
                                                  {"map_theme", std::string()},
                                                  {"map_places", std::string()}});

    const Built failed = std::unexpected(std::string("the map can't be built: no theme"));
    const PageValues values = match_map_values(&failed);
    CHECK(values.at("map_shown") == wh::rmlui::PageValue(false));
    CHECK(values.at("map_failed") == wh::rmlui::PageValue(true));
}

TEST_CASE("the Map window says what kind of map the match has, and names a library map", "[app]") {
    using wh::app::map_kind_values;
    const auto kind = [](const PageValues& values) { return std::get<std::string>(values.at("map_kind")); };
    const auto name = [](const PageValues& values) { return std::get<std::string>(values.at("map_name")); };
    CHECK(kind(map_kind_values(wh::game::seeded_map(1))) == "Random map");
    CHECK(kind(map_kind_values(wh::assets::MapHeader{})) == "Generated map");
    const auto library = map_kind_values(wh::game::LibraryMap{.name = "Bridge", .seed = 1});
    CHECK(kind(library) == "Library map");
    CHECK(name(library) == "Bridge");
    CHECK(kind(map_kind_values(wh::game::MapFile{})) == "Map file");
    CHECK(kind(map_kind_values(wh::game::MapFile{
              .thm = {}, .shopper = wh::shopper_map_generator::ShopperStyle::CITY})) == "Shopper map");
    CHECK(name(map_kind_values(wh::game::seeded_map(1))).empty());
}
