// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_library_page.hh>

#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

using wh::app::library_map_chosen;
using wh::app::library_map_lit;
using wh::app::map_library_values;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;

TEST_CASE("the Map library lists its maps, a row each, the one chosen marked", "[app]") {
    constexpr std::array<std::string_view, 3> MAPS{"Bridge", "Horny", "Tech"};
    const auto values = map_library_values(MAPS, "Horny", false);
    CHECK(values.at("count_note") == PageValue(std::string("3 maps")));
    CHECK(values.at("chosen_line") == PageValue(std::string("The match's map")));
    CHECK(values.at("back_hint") == PageValue(std::string("Back to Match setup")));
    const auto& rows = std::get<PageRows>(values.at("rows"));
    REQUIRE(rows.size() == MAPS.size());
    CHECK(rows[0] == PageFields{{"key", std::string("m0")},
                                {"name", std::string("Bridge")},
                                {"action", std::string("library:0")},
                                {"cavern", false},
                                {"chosen", false}});
    // Horny and Tech are caverns, as WA's list marks them.
    CHECK(rows[1].at("cavern") == wh::rmlui::PageField(true));
    CHECK(rows[1].at("chosen") == wh::rmlui::PageField(true));
    CHECK(rows[2].at("cavern") == wh::rmlui::PageField(true));
    CHECK(rows[2].at("chosen") == wh::rmlui::PageField(false));

    // None chosen, and one map.
    const auto none = map_library_values(std::span(MAPS).first(1), std::nullopt, false);
    CHECK(none.at("count_note") == PageValue(std::string("1 map")));
    CHECK(std::get<PageRows>(none.at("rows"))[0].at("chosen") == wh::rmlui::PageField(false));

    // Over the lobby, the map chosen is the game's, and back goes there.
    const auto over_lobby = map_library_values(MAPS, "Tech", true);
    CHECK(std::get<PageRows>(over_lobby.at("rows"))[2].at("chosen") == wh::rmlui::PageField(true));
    CHECK(over_lobby.at("chosen_line") == PageValue(std::string("The game's map")));
    CHECK(over_lobby.at("back_hint") == PageValue(std::string("Back to the lobby")));
}

TEST_CASE("a Map library row's action and key name its place", "[app]") {
    CHECK(library_map_chosen("library:0") == 0U);
    CHECK(library_map_chosen("library:51") == 51U);
    CHECK_FALSE(library_map_chosen("library:"));
    CHECK_FALSE(library_map_chosen("library:x"));
    CHECK_FALSE(library_map_chosen("library:1x"));
    CHECK_FALSE(library_map_chosen("saved:1"));

    CHECK(library_map_lit("m7") == 7U);
    CHECK_FALSE(library_map_lit(""));
    CHECK_FALSE(library_map_lit("m"));
    CHECK_FALSE(library_map_lit("t7"));

    CHECK(wh::app::library_row_id(3) == "library-3");
}
