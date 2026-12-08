// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/match_rounds.hh>
#include <pages/match_setup_page.hh>
#include <pages/round_banner.hh>
#include <pages/team_texts.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using wh::app::scheme_step;
using wh::app::SchemeStep;
using wh::app::setup_window_chosen;
using wh::app::setup_window_sections;
using wh::app::SetupWindow;
using wh::match_setup::QuickOption;
using wh::match_setup::StepWay;
using wh::rmlui::PageField;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

TEST_CASE("a stepper's action names the scheme or a quick option, and the way", "[app]") {
    const auto [action, step] = GENERATE(table<std::string_view, SchemeStep>({
        {"scheme:pick:up", {.option = std::nullopt, .way = StepWay::UP}},
        {"scheme:pick:down", {.option = std::nullopt, .way = StepWay::DOWN}},
        {"scheme:turn-time:up", {.option = QuickOption::TURN_TIME, .way = StepWay::UP}},
        {"scheme:round-time:down", {.option = QuickOption::ROUND_TIME, .way = StepWay::DOWN}},
        {"scheme:wins:up", {.option = QuickOption::WINS, .way = StepWay::UP}},
        {"scheme:worm-select:down", {.option = QuickOption::WORM_SELECT, .way = StepWay::DOWN}},
        {"scheme:worm-energy:up", {.option = QuickOption::WORM_ENERGY, .way = StepWay::UP}},
        {"scheme:placing-worms:down", {.option = QuickOption::PLACING_WORMS, .way = StepWay::DOWN}},
    }));
    CAPTURE(action);
    CHECK(scheme_step(action) == step);
}

TEST_CASE("any other action is no step", "[app]") {
    const std::string_view action = GENERATE(as<std::string_view>{}, "game:play", "scheme:", "scheme:pick",
                                             "scheme:pick:left", "scheme:teams:up", "scheme:wins:up:down");
    CAPTURE(action);
    CHECK_FALSE(scheme_step(action).has_value());
}

TEST_CASE("the title line's sections are Match setup's windows, with the lit one lit", "[app]") {
    constexpr std::array WINDOWS{SetupWindow::MAP, SetupWindow::SCHEME, SetupWindow::TEAMS};
    const std::size_t lit = GENERATE(std::size_t{0}, std::size_t{1}, std::size_t{2});
    CAPTURE(lit);
    const PageValues values = setup_window_sections(WINDOWS.at(lit));
    CHECK(values.at("has_sections") == PageValue{true});
    const auto& rows = std::get<PageRows>(values.at("sections"));
    REQUIRE(rows.size() == WINDOWS.size());
    std::vector<std::string> titles;
    for (std::size_t row = 0; row < rows.size(); ++row) {
        CAPTURE(row);
        titles.push_back(std::get<std::string>(rows[row].at("title")));
        CHECK(rows[row].at("shown") == PageField{row == lit});
        CHECK(setup_window_chosen(std::get<std::string>(rows[row].at("action"))) == WINDOWS.at(row));
    }

    CHECK(titles == std::vector<std::string>{"MAP", "SCHEME", "TEAMS"});
}

TEST_CASE("a window is chosen by its name", "[app]") {
    CHECK(setup_window_chosen("match:window:teams") == SetupWindow::TEAMS);
    CHECK_FALSE(setup_window_chosen("match:window:rules"));
    CHECK_FALSE(setup_window_chosen("match:window"));
    CHECK_FALSE(setup_window_chosen("rules:group:general"));
}

namespace {

wh::assets::Team saved_team(const std::string& name) {
    wh::assets::Team team;
    team.name = wh::assets::make_team_name(name);
    return team;
}

// A row's fields outside a match's rounds, with its wins' fields empty.
wh::rmlui::PageFields without_wins(wh::rmlui::PageFields&& fields) {
    fields.merge(wh::app::team_wins(nullptr, nullptr));
    return std::move(fields);
}

// Two teams in a match, 1-UP and 2-UP, each of its own colour.
wh::game::MatchTeams two_teams() {
    wh::game::MatchTeams teams;
    REQUIRE(teams.add(saved_team("1-UP"), 0));
    REQUIRE(teams.add(saved_team("2-UP"), 1));
    REQUIRE(teams.teams()[0].alliance != teams.teams()[1].alliance);
    return teams;
}

}  // namespace

TEST_CASE("the Teams window shows each team's colour, name and line, and the open team's values", "[app]") {
    wh::game::MatchTeams teams;
    CHECK(teams.add(saved_team("1-UP"), 0));
    CHECK(teams.add(saved_team("2-UP"), 4));
    teams.step_worms(1, StepWay::DOWN);
    teams.step_worms(1, StepWay::DOWN);
    teams.step_handicap(1, StepWay::UP);
    teams.step_colour(1, StepWay::UP);

    const PageValues closed = wh::app::match_teams_values(teams, std::nullopt);
    CHECK(closed.at("teams") == PageValue{wh::rmlui::PageRows{
                                    without_wins({{"name", std::string("1-UP")},
                                                  {"line", std::string("3 worms · no handicap")},
                                                  {"colour", std::string("team-0")},
                                                  {"action", std::string("team:0:open")},
                                                  {"open", false},
                                                  {"down", std::string("auto")}}),
                                    without_wins({{"name", std::string("2-UP")},
                                                  {"line", std::string("1 worm · +25% energy")},
                                                  {"colour", std::string("team-2")},
                                                  {"action", std::string("team:1:open")},
                                                  {"open", false},
                                                  {"down", std::string("auto")}}),
                                }});
    CHECK(closed.at("team_note") == PageValue{std::string("2 of 6")});
    CHECK(closed.at("no_teams") == PageValue{false});
    CHECK(closed.at("can_add") == PageValue{true});
    CHECK(closed.at("team_open") == PageValue{false});
    CHECK(closed.at("open_row") == PageValue{std::string("auto")});
    CHECK(closed.at("add_down") == PageValue{std::string("auto")});
    CHECK(closed.at("open_name") == PageValue{std::string()});

    const PageValues open = wh::app::match_teams_values(teams, std::size_t{1});
    CHECK(std::get<wh::rmlui::PageRows>(open.at("teams"))[1].at("open") == wh::rmlui::PageField{true});
    CHECK(open.at("team_open") == PageValue{true});
    // Up from the controls goes to the open team's row.
    CHECK(open.at("open_row") == PageValue{std::string("#team-1")});
    // Down from the list's last control, Add a team, goes to them.
    CHECK(open.at("add_down") == PageValue{std::string("#team-colour")});
    CHECK(std::get<wh::rmlui::PageRows>(open.at("teams")).back().at("down") ==
          wh::rmlui::PageField{std::string("auto")});
    CHECK(open.at("open_name") == PageValue{std::string("2-UP")});
    CHECK(open.at("open_colour") == PageValue{std::string("Green")});
    CHECK(open.at("open_worms") == PageValue{std::string("1")});
    CHECK(open.at("fewest_worms") == PageValue{true});
    CHECK(open.at("most_worms") == PageValue{false});
    CHECK(open.at("open_handicap") == PageValue{std::string("+25% energy")});

    // A team past the last shows no controls.
    CHECK(wh::app::match_teams_values(teams, std::size_t{2}).at("team_open") == PageValue{false});
}

TEST_CASE("each colour, handicap and worm count reads as such", "[app]") {
    wh::game::MatchTeams teams;
    CHECK(teams.add(saved_team("1-UP"), 0));
    std::vector<std::string> colours;
    for (int step = 0; step < 6; ++step) {
        colours.push_back(std::get<std::string>(wh::app::match_teams_values(teams, std::size_t{0}).at("open_colour")));
        teams.step_colour(0, StepWay::UP);
    }

    CHECK(colours == std::vector<std::string>{"Red", "Blue", "Green", "Yellow", "Magenta", "Cyan"});
    teams.step_handicap(0, StepWay::DOWN);
    CHECK(wh::app::match_teams_values(teams, std::size_t{0}).at("open_handicap") ==
          PageValue{std::string("-25% energy")});
    teams.step_handicap(0, StepWay::UP);
    CHECK(wh::app::match_teams_values(teams, std::size_t{0}).at("open_handicap") == PageValue{std::string("None")});
    for (int step = 0; step < 8; ++step) {
        teams.step_worms(0, StepWay::UP);
    }

    CHECK(wh::app::match_teams_values(teams, std::size_t{0}).at("most_worms") == PageValue{true});
}

TEST_CASE("a full match has no room to add a team, and an empty one says so", "[app]") {
    wh::game::MatchTeams teams;
    CHECK(wh::app::match_teams_values(teams, std::nullopt).at("no_teams") == PageValue{true});
    for (std::int8_t place = 0; place < 6; ++place) {
        CHECK(teams.add(saved_team("Team"), place));
    }

    CHECK(wh::app::match_teams_values(teams, std::nullopt).at("can_add") == PageValue{false});
    // Full, the last row is the list's last control: Down from it goes to the
    // open team's steppers, and from the others by RmlUi's own search.
    const PageValues open = wh::app::match_teams_values(teams, std::size_t{2});
    const auto& rows = std::get<wh::rmlui::PageRows>(open.at("teams"));
    CHECK(rows.back().at("down") == wh::rmlui::PageField{std::string("#team-colour")});
    CHECK(rows.front().at("down") == wh::rmlui::PageField{std::string("auto")});
    CHECK(
        std::get<wh::rmlui::PageRows>(wh::app::match_teams_values(teams, std::nullopt).at("teams")).back().at("down") ==
        wh::rmlui::PageField{std::string("auto")});
}

TEST_CASE("a team's name reads from the game's own characters", "[app]") {
    CHECK(wh::app::team_name(saved_team("B\xF3"
                                        "br")) ==
          "B\xC3\xB3"
          "br");
    // A name with no terminator ends where the game stops reading it.
    wh::assets::TeamName full{};
    full.fill('a');
    CHECK(wh::app::name_text(full) == std::string(wh::assets::TEAM_NAME_SIZE - 1, 'a'));
}

TEST_CASE("between an offline match's rounds the teams don't open, and each shows its wins and pips", "[app]") {
    const wh::game::MatchTeams teams = two_teams();
    const std::int32_t red = teams.teams()[0].alliance;
    const wh::app::MatchRounds rounds{.played = {.count = 1, .match_over = false, .winner = red, .needed = 2},
                                      .wins = {1, 0}};

    // A team open before stays shut.
    const PageValues values = wh::app::match_teams_values(teams, std::size_t{0}, &rounds);
    CHECK(values.at("team_open") == PageValue{false});
    CHECK(values.at("team_note") == PageValue{std::string("First to 2 wins")});
    const auto& rows = std::get<PageRows>(values.at("teams"));
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].at("action") == PageField{std::string()});
    CHECK(rows[0].at("open") == PageField{false});
    CHECK(rows[0].at("winner") == PageField{true});
    CHECK(rows[0].at("wins") == PageField{std::string("1 win")});
    CHECK(rows[0].at("pips") == PageField{true});
    CHECK(rows[0].at("pip_0") == PageField{std::string("won")});
    CHECK(rows[0].at("pip_1") == PageField{std::string("left")});
    CHECK(rows[0].at("pip_2") == PageField{std::string()});
    CHECK(rows[1].at("action") == PageField{std::string()});
    CHECK(rows[1].at("winner") == PageField{false});
    CHECK(rows[1].at("wins") == PageField{std::string("no wins")});
    CHECK(rows[1].at("pip_0") == PageField{std::string("left")});

    // Wins the rounds didn't count, for a team past them, are none.
    const wh::app::MatchRounds short_count{.played = {.count = 1, .match_over = false, .winner = -1, .needed = 2},
                                           .wins = {1}};
    const auto counted = wh::app::match_teams_values(teams, std::nullopt, &short_count);
    CHECK(std::get<PageRows>(counted.at("teams"))[1].at("wins") == PageField{std::string("no wins")});
}

TEST_CASE("Match setup's title, banner and big button say how an offline match stands between its rounds", "[app]") {
    const wh::game::MatchTeams teams = two_teams();
    const std::int32_t red = teams.teams()[0].alliance;
    const std::string red_name(wh::app::colour_name(red));

    // Outside a match's rounds, Match setup is its own.
    const PageValues own = wh::app::setup_rounds_values(nullptr, teams);
    CHECK(own.at("between") == PageValue{false});
    CHECK(own.at("match_over") == PageValue{false});
    CHECK(own.at("title") == PageValue{std::string("Match setup")});
    CHECK(own.at("start_text") == PageValue{std::string("START THE GAME")});
    CHECK(own.at("start_hint") == PageValue{std::string("Start the game")});
    CHECK(own.at("start_action") == PageValue{std::string(wh::app::START_MATCH_ACTION)});
    CHECK(own.at("start_long") == PageValue{false});
    CHECK(own.at("banner_title") == PageValue{std::string()});
    CHECK(own.at("lock_line") == PageValue{std::string()});

    // Round 1 won by 1-UP, of a match of two wins: its name alone, as
    // offline teams have no owner.
    const wh::app::MatchRounds won{.played = {.count = 1, .match_over = false, .winner = red, .needed = 2},
                                   .wins = {1, 0}};
    const PageValues after = wh::app::setup_rounds_values(&won, teams);
    CHECK(after.at("between") == PageValue{true});
    CHECK(after.at("title") == PageValue{std::string("Round 1 over")});
    CHECK(after.at("banner_title") == PageValue{std::format("{} won round 1", red_name)});
    CHECK(after.at("banner_line") == PageValue{std::string("1-UP")});
    CHECK(after.at("banner_score") == PageValue{std::string("1 of 2")});
    CHECK(after.at("banner_won") == PageValue{true});
    CHECK(after.at("banner_colour") == PageValue{std::format("team-{}", red)});
    CHECK(after.at("match_note") == PageValue{std::string("Round 2 next")});
    CHECK(after.at("start_text") == PageValue{std::string("START ROUND 2")});
    CHECK(after.at("start_hint") == PageValue{std::string("Start round 2")});
    CHECK(after.at("start_action") == PageValue{std::string(wh::app::START_MATCH_ACTION)});
    CHECK(after.at("lock_line") ==
          PageValue{std::string("Teams, scheme and map stay as they are until the match is over.")});

    // A draw gives no win.
    const wh::app::MatchRounds draw{.played = {.count = 2, .match_over = false, .winner = -1, .needed = 2},
                                    .wins = {1, 0}};
    const PageValues drawn = wh::app::setup_rounds_values(&draw, teams);
    CHECK(drawn.at("banner_title") == PageValue{std::string("Round 2 was a draw")});
    CHECK(drawn.at("banner_won") == PageValue{false});
    CHECK(drawn.at("banner_score") == PageValue{std::format("{} leads, 1 win", red_name)});
    CHECK(drawn.at("start_text") == PageValue{std::string("START ROUND 3")});

    // Once the match is over, the big button goes back to Match setup.
    const wh::app::MatchRounds over{.played = {.count = 3, .match_over = true, .winner = red, .needed = 2},
                                    .wins = {2, 1}};
    const PageValues ended = wh::app::setup_rounds_values(&over, teams);
    CHECK(ended.at("match_over") == PageValue{true});
    CHECK(ended.at("title") == PageValue{std::string("Match over")});
    CHECK(ended.at("banner_title") == PageValue{std::format("{} won the match", red_name)});
    CHECK(ended.at("banner_line") == PageValue{std::string("1-UP, took round 3")});
    CHECK(ended.at("match_note") == PageValue{std::string("3 rounds played")});
    CHECK(ended.at("start_text") == PageValue{std::string("BACK TO MATCH SETUP")});
    CHECK(ended.at("start_action") == PageValue{std::string(wh::app::END_MATCH_ACTION)});
    CHECK(ended.at("start_long") == PageValue{true});
    CHECK(ended.at("start_hint") == PageValue{std::string()});
    CHECK(ended.at("lock_line") == PageValue{std::string("Teams, scheme and map open again for the next match.")});
}
