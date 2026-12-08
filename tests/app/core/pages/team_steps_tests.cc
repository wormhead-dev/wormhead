// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_steps.hh>

#include <wh/match_setup/quick_options.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>

using wh::app::step_way;
using wh::app::team_open_action;
using wh::app::team_step;
using wh::app::TeamChange;
using wh::app::TeamStep;
using wh::match_setup::StepWay;

TEST_CASE("a Teams control's action names its change", "[app]") {
    const auto [action, step] = GENERATE(table<std::string_view, TeamStep>({
        {"team:0:open", {.change = TeamChange::OPEN, .team = 0, .way = StepWay::UP}},
        {"team:5:open", {.change = TeamChange::OPEN, .team = 5, .way = StepWay::UP}},
        {"team:colour:up", {.change = TeamChange::COLOUR, .team = 0, .way = StepWay::UP}},
        {"team:worms:down", {.change = TeamChange::WORMS, .team = 0, .way = StepWay::DOWN}},
        {"team:handicap:up", {.change = TeamChange::HANDICAP, .team = 0, .way = StepWay::UP}},
        {"team:remove", {.change = TeamChange::REMOVE, .team = 0, .way = StepWay::UP}},
    }));
    CAPTURE(action);
    CHECK(team_step(action) == step);
}

TEST_CASE("any other action is no Teams change", "[app]") {
    const std::string_view action =
        GENERATE(as<std::string_view>{}, "scheme:wins:up", "team:", "team:open", "team::open", "team:x:open",
                 "team:1x:open", "team:0:close", "team:colour", "team:colour:left", "team:size:up", "team:remove:0");
    CAPTURE(action);
    CHECK_FALSE(team_step(action).has_value());
}

TEST_CASE("a team's row asks to open its team, which reads back", "[app]") {
    CHECK(team_open_action(0) == "team:0:open");
    CHECK(team_open_action(5) == "team:5:open");
    CHECK(team_step(team_open_action(3)) == TeamStep{.change = TeamChange::OPEN, .team = 3, .way = StepWay::UP});
}

TEST_CASE("a stepper's way is up or down, and no other word", "[app]") {
    CHECK(step_way("up") == StepWay::UP);
    CHECK(step_way("down") == StepWay::DOWN);
    for (const std::string_view other : {"", "left", "Up", "up "}) {
        CAPTURE(other);
        CHECK_FALSE(step_way(other).has_value());
    }
}
