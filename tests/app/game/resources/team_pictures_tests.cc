// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/team_pictures.hh>

#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/sim/state/roster_record.hh>
#include <wh/sim/state/settings_block.hh>

#include <catch2/catch_test_macros.hpp>

#include <memory>

namespace {

using wh::game::team_pictures;
using wh::sim::RosterRecord;
using wh::sim::SettingsBlock;

}  // namespace

TEST_CASE("each team's flag and gravestone are read from its record in the settings", "[game]") {
    // The settings are large: on the heap.
    const auto settings = std::make_unique<SettingsBlock>();
    settings->team_count = 2;
    RosterRecord& first = settings->roster.at(0);
    first.grave_palette.front() = 11;
    first.grave_pixels.front() = 12;
    first.grave_pixels.back() = 13;
    first.flag_palette.front() = 14;
    first.flag_pixels.front() = 15;
    first.flag_pixels.back() = 16;
    settings->roster.at(1).grave = 3;

    const auto teams = team_pictures(*settings);
    REQUIRE(teams.size() == 2);
    CHECK_FALSE(teams[0].standard_grave);
    CHECK(teams[0].grave_palette.front() == 11);
    CHECK(teams[0].grave.front() == 12);
    CHECK(teams[0].grave.back() == 13);
    CHECK(teams[0].flag_palette.front() == 14);
    CHECK(teams[0].flag.front() == 15);
    CHECK(teams[0].flag.back() == 16);
    CHECK(teams[1].standard_grave);
}

TEST_CASE("no more teams have pictures than a match can have", "[game]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->team_count = 9;
    CHECK(team_pictures(*settings).size() == wh::renderer::MAX_TEAMS);

    settings->team_count = 0;
    CHECK(team_pictures(*settings).empty());
}
