// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_texts.hh>

#include <catch2/catch_test_macros.hpp>

using wh::app::handicap_line;
using wh::app::handicap_mark;
using wh::app::handicap_text;
using wh::app::worms_text;

TEST_CASE("a team's colour is named, and one past the six is none", "[app]") {
    CHECK(wh::app::colour_name(0) == "Red");
    CHECK(wh::app::colour_name(1) == "Blue");
    CHECK(wh::app::colour_name(5) == "Cyan");
    CHECK(wh::app::colour_name(6).empty());
    CHECK(wh::app::colour_name(-1).empty());
}

TEST_CASE("a team's worms are counted in words, one worm alone", "[app]") {
    CHECK(worms_text(1) == "1 worm");
    CHECK(worms_text(4) == "4 worms");
    CHECK(worms_text(8) == "8 worms");
}

TEST_CASE("a team's handicap says how its worms' energy changes, and its line says when there is none", "[app]") {
    CHECK(handicap_text(-1) == "-25% energy");
    CHECK(handicap_text(0) == "None");
    CHECK(handicap_text(1) == "+25% energy");
    CHECK(handicap_line(0) == "no handicap");
    CHECK(handicap_line(-1) == "-25% energy");
    CHECK(handicap_line(1) == "+25% energy");
}

TEST_CASE("a team's handicap marks its name with its energy's change, and nothing without one", "[app]") {
    CHECK(handicap_mark(-1) == "-25%");
    CHECK(handicap_mark(0).empty());
    CHECK(handicap_mark(1) == "+25%");
}
