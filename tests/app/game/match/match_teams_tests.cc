// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <vector>

using wh::assets::Team;
using wh::game::MatchTeams;
using wh::game::read_saved_teams;
using wh::match_setup::StepWay;
using wh::testing::TempFolder;

namespace {

Team named(const std::string& name) {
    Team team;
    team.name = wh::assets::make_team_name(name);
    return team;
}

// The teams' colours, in the match's order.
std::vector<int> colours(const MatchTeams& teams) {
    std::vector<int> each;
    for (const auto& team : teams.teams()) {
        each.push_back(team.alliance);
    }

    return each;
}

void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

TEST_CASE("a team added goes in last, in the first free colour, with three worms and no handicap", "[match-teams]") {
    MatchTeams teams;
    CHECK(teams.add(named("1-UP"), 0));
    CHECK(teams.add(named("2-UP"), 3));
    CHECK(teams.add(named("3-UP"), 1));
    CHECK(colours(teams) == std::vector{0, 1, 2});
    CHECK(wh::assets::team_text(teams.teams()[1].team.name) == "2-UP");
    CHECK(teams.teams()[1].store_index == 3);
    CHECK(teams.teams()[1].worm_count == 3);
    CHECK(teams.teams()[1].handicap == 0);

    // The colour a team leaves is the next one taken.
    teams.remove(1);
    CHECK(teams.add(named("4-UP"), 2));
    CHECK(colours(teams) == std::vector{0, 2, 1});
}

TEST_CASE("a computer team is one WA's lobby takes as a computer player, and the match takes none", "[match-teams]") {
    Team computer = named("CPU 1");
    CHECK_FALSE(wh::game::computer_team(computer));
    const std::uint8_t level = GENERATE(std::uint8_t{1}, std::uint8_t{3}, wh::assets::MAX_CPU_LEVEL);
    CAPTURE(level);
    computer.cpu_level = level;
    CHECK(wh::game::computer_team(computer));

    MatchTeams teams;
    CHECK_FALSE(teams.add(computer, 0));
    CHECK(teams.teams().empty());
    CHECK(teams.add(named("1-UP"), 1));
    CHECK(teams.teams().size() == 1);
}

TEST_CASE("a saved team goes in once, and six teams fill the match", "[match-teams]") {
    MatchTeams teams;
    CHECK(teams.add(named("1-UP"), 0));
    CHECK(teams.has(0));
    CHECK_FALSE(teams.has(1));
    CHECK_FALSE(teams.add(named("1-UP"), 0));

    for (std::int8_t place = 1; place < 6; ++place) {
        CHECK_FALSE(teams.full());
        CHECK(teams.add(named(std::format("{}-UP", place + 1)), place));
    }

    CHECK(teams.full());
    CHECK_FALSE(teams.add(named("7-UP"), 6));
    CHECK(colours(teams) == std::vector{0, 1, 2, 3, 4, 5});
    CHECK(teams.teams().size() == wh::match_setup::LIVE_TEAM_SLOTS);

    // A team past the last is no team to take out.
    teams.remove(6);
    CHECK(teams.teams().size() == 6);
}

TEST_CASE("a saved team saved again is the match's as it is now, in its colour, worms and handicap", "[match-teams]") {
    MatchTeams teams;
    REQUIRE(teams.add(named("1-UP"), 0));
    REQUIRE(teams.add(named("2-UP"), 4));
    teams.step_colour(1, StepWay::UP);
    teams.saved_again(4, named("Robots"));
    teams.saved_again(7, named("Nobody"));
    REQUIRE(teams.teams().size() == 2);
    CHECK(teams.teams()[1].team == named("Robots"));
    CHECK(teams.teams()[1].alliance == 2);
    CHECK(teams.teams()[0].team == named("1-UP"));
}

TEST_CASE("a team's colour and handicap go round, and its worms stop at 1 and 8", "[match-teams]") {
    MatchTeams teams;
    CHECK(teams.add(named("1-UP"), 0));
    const auto team = [&teams] { return teams.teams().front(); };

    teams.step_colour(0, StepWay::DOWN);
    CHECK(team().alliance == 5);
    teams.step_colour(0, StepWay::UP);
    teams.step_colour(0, StepWay::UP);
    CHECK(team().alliance == 1);

    teams.step_handicap(0, StepWay::UP);
    CHECK(team().handicap == 1);
    teams.step_handicap(0, StepWay::UP);
    CHECK(team().handicap == -1);
    teams.step_handicap(0, StepWay::DOWN);
    CHECK(team().handicap == 1);

    for (int step = 0; step < 10; ++step) {
        teams.step_worms(0, StepWay::UP);
    }

    CHECK(team().worm_count == 8);
    for (int step = 0; step < 10; ++step) {
        teams.step_worms(0, StepWay::DOWN);
    }

    CHECK(team().worm_count == 1);
    CHECK_THROWS(teams.step_worms(1, StepWay::UP));
}

TEST_CASE("the saved teams are User\\Teams\\WG.WGT's, in its order, and none without it", "[match-teams]") {
    const TempFolder folder("wh-match-teams");
    const auto none = read_saved_teams(folder.root());
    REQUIRE(none.has_value());
    CHECK(none->teams.empty());
    CHECK(none->can_save);
    CHECK_FALSE(none->found);

    wh::assets::TeamFile file;
    file.teams = {named("1-UP"), named("CPU 1")};
    const auto bytes = wh::assets::write_team_file(file);
    REQUIRE(bytes.has_value());
    // In any case, as the game's folder has it.
    write_file(folder.root() / "user" / "teams" / "wg.wgt", *bytes);
    const auto saved = read_saved_teams(folder.root());
    REQUIRE(saved.has_value());
    CHECK(saved->teams == file.teams);
    CHECK(saved->can_save);
}

TEST_CASE("a team file the game can't read says why", "[match-teams]") {
    const TempFolder folder("wh-match-teams");
    const std::filesystem::path file = folder.root() / "User" / "Teams" / "WG.WGT";
    const std::vector<std::uint8_t> short_header{'W', 'G', 'T'};
    write_file(file, short_header);
    CHECK(read_saved_teams(folder.root()).error() == "User\\Teams\\WG.WGT can't be read: its header is cut short");

    std::vector<std::uint8_t> other(wh::assets::TEAM_FILE_HEADER_SIZE, 0);
    other[0] = 'W';
    other[1] = 'G';
    other[2] = 'X';
    write_file(file, other);
    CHECK(read_saved_teams(folder.root()).error() == "User\\Teams\\WG.WGT can't be read: it isn't a team file");

    other[1] = 'Z';
    write_file(file, other);
    CHECK(read_saved_teams(folder.root()).error() ==
          "User\\Teams\\WG.WGT can't be read: an older version of the game wrote it");

    wh::assets::TeamFile one;
    one.teams = {named("1-UP")};
    auto bytes = wh::assets::write_team_file(one).value();
    bytes.resize(bytes.size() - 1);
    write_file(file, bytes);
    CHECK(read_saved_teams(folder.root()).error() == "User\\Teams\\WG.WGT can't be read: a team in it is cut short");
}
