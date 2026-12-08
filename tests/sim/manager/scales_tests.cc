// SPDX-License-Identifier: GPL-3.0-or-later
// The Scales of Justice's sharing.
#include <manager/scales.hh>

#include <wh/sim/messages/health_lost.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <tuple>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

// Team 1 (alliance 0) with worms of 100 and 20, team 2 (alliance 1) with one
// of 30: 150 in all.
TestMatch two_alliances(std::int32_t version) {
    TestMatch match({2, 1});
    match.state.settings.logic_version = version;
    match.state.settings.team_count = 2;
    match.state.settings.alliance_count = 2;
    match.state.settings.roster[0].alliance = 0;
    match.state.settings.roster[1].alliance = 1;
    match.record(1, 1).health = 100;
    match.record(1, 2).health = 20;
    match.record(2, 1).health = 30;
    return match;
}

void balance(TestMatch& match) {
    match.call(match.root, [](auto&, MatchDelivery& delivery) { balance_health(delivery); });
}

}  // namespace

TEST_CASE("the scales split the health evenly between the alliances, then their teams' worms", "[scales]") {
    TestMatch match = two_alliances(500);
    balance(match);
    // 75 an alliance; team 1's 75 over two worms is 37 and 38, the remainder
    // to the second (the carry reaches the count there).
    CHECK(match.record(1, 1).health == 37);
    CHECK(match.record(1, 2).health == 38);
    CHECK(match.record(2, 1).health == 75);
    // Only the worm left with less is told as a loss.
    CHECK(match.events.told<HealthLost>() ==
          std::vector<HealthLost>{HealthLost{.team = 1, .worm = 1, .amount = 63, .counts = 1}});
}

TEST_CASE("an alliance's remainder goes one each to its first living teams, its dead team left out", "[scales]") {
    TestMatch match({1, 1, 1, 1});
    Settings& settings = match.state.settings;
    settings.logic_version = 500;
    settings.team_count = 4;
    settings.alliance_count = 2;

    for (const auto& [team, alliance, health] :
         {std::tuple{1u, 0, 50}, std::tuple{2u, 0, 50}, std::tuple{3u, 1, 51}, std::tuple{4u, 0, 0}}) {
        settings.roster[team - 1].alliance = static_cast<std::int8_t>(alliance);
        match.record(team, 1).health = health;
    }

    balance(match);
    // 151 over two alliances is 75 each; alliance 0's two living teams share
    // 75 as 37 and 38, the remainder reaching the second.
    CHECK(match.record(1, 1).health == 37);
    CHECK(match.record(2, 1).health == 38);
    CHECK(match.record(3, 1).health == 75);
    CHECK(match.record(4, 1).health == 0);
}

TEST_CASE("dead worms and teams out of the match take no share", "[scales]") {
    TestMatch match = two_alliances(500);
    match.record(1, 2).health = 0;
    match.state.data.teams.teams[1].eliminated = 1;
    balance(match);
    // Team 2 is out: team 1's 100 is all there is, and its one living worm
    // keeps it.
    CHECK(match.record(1, 1).health == 100);
    CHECK(match.record(1, 2).health == 0);
    CHECK(match.record(2, 1).health == 30);
    CHECK(match.events.told<HealthLost>().empty());
}

TEST_CASE("before logic version 44 the share is per alliance of the scheme", "[scales]") {
    for (const auto& [version, first, second] : {std::tuple{43, 25, 25}, std::tuple{44, 37, 38}}) {
        TestMatch match = two_alliances(version);
        match.state.settings.alliance_count = 3;
        balance(match);
        CAPTURE(version);
        // 150 over the scheme's 3 alliances is 50, team 1's split 25 and 25;
        // from 44 over the 2 living ones.
        CHECK(match.record(1, 1).health == first);
        CHECK(match.record(1, 2).health == second);
    }
}

TEST_CASE("with no living alliance WA.exe divides by zero, which is noted", "[scales]") {
    TestMatch match = two_alliances(500);
    match.record(1, 1).health = 0;
    match.record(1, 2).health = 0;
    match.record(2, 1).health = 0;
    balance(match);
    CHECK(match.state.unported.parts.size() == 1);
}
