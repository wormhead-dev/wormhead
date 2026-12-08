// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/add_team_page.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using wh::app::first_free_team;
using wh::app::saved_team_chosen;
using wh::app::saved_teams_values;
using wh::assets::Team;
using wh::game::MatchTeams;
using wh::game::TeamSlots;
using wh::rmlui::PageField;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

Team saved_team(const std::string& name, std::uint8_t cpu_level, wh::assets::TeamWeapon weapon) {
    Team team;
    team.name = wh::assets::make_team_name(name);
    team.cpu_level = cpu_level;
    team.team_weapon = weapon;
    for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
        team.worm_names.at(worm) = wh::assets::make_team_name(std::format("{} {}", name, worm + 1));
    }

    return team;
}

const PageFields& row(const PageValues& values, std::size_t at) { return std::get<PageRows>(values.at("rows")).at(at); }

}  // namespace

TEST_CASE("Add a team lists the saved teams with their worms and their weapon, and no computer team", "[app]") {
    const std::vector<Team> saved{saved_team("CPU 1", 3, wh::assets::TeamWeapon::SUPER_SHEEP),
                                  saved_team("1-UP", 0, wh::assets::TeamWeapon::FLAME_THROWER),
                                  saved_team("CPU 2", wh::assets::MAX_CPU_LEVEL, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("2-UP", 0, wh::assets::TeamWeapon::SUPER_SHEEP)};
    const PageValues values = saved_teams_values(saved, MatchTeams(), {}, true, TeamSlots());
    REQUIRE(std::get<PageRows>(values.at("rows")).size() == 2);
    // A row keeps the team's place in the file.
    CHECK(row(values, 0) == PageFields{{"key", std::string("t1")},
                                       {"id", std::string("saved-1")},
                                       {"name", std::string("1-UP")},
                                       {"line", std::string("Flame Thrower")},
                                       {"action", std::string("saved:1")},
                                       {"taken", false},
                                       {"weapon", std::string("Flame Thrower")},
                                       {"points_text", std::string("0 pts")},
                                       {"info_points", std::string("0")},
                                       {"won", std::string("0")},
                                       {"drawn", std::string("0")},
                                       {"lost", std::string("0")},
                                       {"kills", std::string("0")},
                                       {"team_kills", std::string("0")},
                                       {"worm_1", std::string("1-UP 1")},
                                       {"worm_2", std::string("1-UP 2")},
                                       {"worm_3", std::string("1-UP 3")},
                                       {"worm_4", std::string("1-UP 4")},
                                       {"worm_5", std::string("1-UP 5")},
                                       {"worm_6", std::string("1-UP 6")},
                                       {"worm_7", std::string("1-UP 7")},
                                       {"worm_8", std::string("1-UP 8")}});
    CHECK(row(values, 1).at("key") == PageField{std::string("t3")});
    CHECK(row(values, 1).at("id") == PageField{std::string("saved-3")});
    CHECK(row(values, 1).at("action") == PageField{std::string("saved:3")});
    CHECK(row(values, 1).at("weapon") == PageField{std::string("Super Sheep")});
    CHECK(values.at("count_note") == PageValue{std::string("2 saved teams · 6 places left in the match")});
    CHECK(values.at("none") == PageValue{false});
    CHECK(values.at("problem") == PageValue{std::string()});

    // A file of computer teams alone lists none.
    const std::vector<Team> computers{saved_team("CPU 1", 1, wh::assets::TeamWeapon::MOLE_BOMB)};
    const PageValues only = saved_teams_values(computers, MatchTeams(), {}, true, TeamSlots());
    CHECK(std::get<PageRows>(only.at("rows")).empty());
    CHECK(only.at("none") == PageValue{true});
    CHECK(only.at("count_note") == PageValue{std::string("0 saved teams · 6 places left in the match")});
}

TEST_CASE("a saved team's row shows its points and the figures WA's team info shows", "[app]") {
    using wh::assets::TeamStatistic;
    Team team = saved_team("1-UP", 0, wh::assets::TeamWeapon::FLAME_THROWER);
    const auto set = [&team](TeamStatistic statistic, std::uint32_t multiplayer, std::uint32_t deathmatch) {
        team.statistics.at(std::to_underlying(statistic)) = {.multiplayer = multiplayer, .deathmatch = deathmatch};
    };
    set(TeamStatistic::GAMES_WON, 12, 1);
    set(TeamStatistic::GAMES_LOST, 7, 0);
    set(TeamStatistic::GAMES_DRAWN, 0, 2);
    set(TeamStatistic::KILLS, 58, 4);
    set(TeamStatistic::KILLED, 3, 0);
    const std::vector<Team> saved{team};
    const PageValues values = saved_teams_values(saved, MatchTeams(), {}, true, TeamSlots());
    // The points take the multiplayer column alone: 2 × (3 × 12 + 2 × (58 − 7) − 3).
    CHECK(row(values, 0).at("points_text") == PageField{std::string("270 pts")});
    CHECK(row(values, 0).at("info_points") == PageField{std::string("270")});
    // The figures add up both columns, as the team info does.
    CHECK(row(values, 0).at("won") == PageField{std::string("13")});
    CHECK(row(values, 0).at("drawn") == PageField{std::string("2")});
    CHECK(row(values, 0).at("lost") == PageField{std::string("7")});
    CHECK(row(values, 0).at("kills") == PageField{std::string("62")});
    CHECK(row(values, 0).at("team_kills") == PageField{std::string("3")});

    // Points below zero show in the list, and as 0 on the card, as WA's team
    // info shows them: 2 × (0 + 2 × (0 − 7) − 3) is -34.
    set(TeamStatistic::GAMES_WON, 0, 1);
    set(TeamStatistic::KILLS, 0, 4);
    const std::vector<Team> losing{team};
    const PageValues lost = saved_teams_values(losing, MatchTeams(), {}, true, TeamSlots());
    CHECK(row(lost, 0).at("points_text") == PageField{std::string("-34 pts")});
    CHECK(row(lost, 0).at("info_points") == PageField{std::string("0")});
}

TEST_CASE("a team in the match already, or any once the match is full, asks for nothing", "[app]") {
    std::vector<Team> saved;
    saved.reserve(7);
    for (int place = 0; place < 7; ++place) {
        saved.push_back(saved_team(std::format("{}-UP", place + 1), 0, wh::assets::TeamWeapon::MOLE_BOMB));
    }

    MatchTeams teams;
    CHECK(teams.add(saved[2], 2));
    const PageValues one_in = saved_teams_values(saved, teams, {}, true, TeamSlots());
    CHECK(row(one_in, 2).at("line") == PageField{std::string("Already in the match")});
    // Your teams adds no team: its rows show the weapon still.
    CHECK(row(one_in, 2).at("weapon") == PageField{std::string("Mole Bomb")});
    CHECK(row(one_in, 2).at("taken") == PageField{true});
    CHECK(row(one_in, 2).at("action") == PageField{std::string()});
    CHECK(row(one_in, 3).at("action") == PageField{std::string("saved:3")});

    for (std::int8_t place = 3; place < 8; ++place) {
        CHECK(teams.add(saved.at(static_cast<std::size_t>(place - 1)), place));
    }

    REQUIRE(teams.full());
    const PageValues full = saved_teams_values(saved, teams, {}, true, TeamSlots());
    CHECK(row(full, 0).at("action") == PageField{std::string()});
    CHECK(row(full, 0).at("taken") == PageField{false});
    CHECK(full.at("count_note") == PageValue{std::string("7 saved teams · 0 places left in the match")});
}

TEST_CASE("a team is in the match by its store slot, and the file is full at 32 teams", "[app]") {
    std::vector<Team> saved;
    saved.reserve(wh::assets::MAX_STORED_TEAMS);
    for (int place = 0; place < 3; ++place) {
        saved.push_back(saved_team(std::format("{}-UP", place + 1), 0, wh::assets::TeamWeapon::MOLE_BOMB));
    }

    // After a delete, the file's second team is in slot 2.
    TeamSlots slots;
    slots.read(4);
    slots.deleted(1);
    MatchTeams teams;
    CHECK(teams.add(saved[1], 2));
    const PageValues values = saved_teams_values(saved, teams, {}, true, slots);
    CHECK(row(values, 1).at("taken") == PageField{true});
    CHECK(row(values, 2).at("taken") == PageField{false});
    CHECK(values.at("store_full") == PageValue{false});

    saved.resize(wh::assets::MAX_STORED_TEAMS - 1, saved.front());
    CHECK(saved_teams_values(saved, MatchTeams(), {}, true, TeamSlots()).at("store_full") == PageValue{false});
    saved.push_back(saved.front());
    CHECK(saved_teams_values(saved, MatchTeams(), {}, true, TeamSlots()).at("store_full") == PageValue{true});
}

TEST_CASE("one saved team, one place, no weapon and no teams read as such", "[app]") {
    MatchTeams teams;
    for (std::int8_t place = 0; place < 5; ++place) {
        CHECK(teams.add(Team{}, place));
    }

    // A weapon byte past the eight is none.
    const std::vector<Team> saved{saved_team("Odd", 0, static_cast<wh::assets::TeamWeapon>(9))};
    const PageValues one = saved_teams_values(saved, teams, {}, true, TeamSlots());
    CHECK(one.at("count_note") == PageValue{std::string("1 saved team · 1 place left in the match")});
    CHECK(row(one, 0).at("weapon") == PageField{std::string("None")});

    CHECK(one.at("can_edit") == PageValue{true});
    CHECK(saved_teams_values(saved, teams, {}, false, TeamSlots()).at("can_edit") == PageValue{false});
    const PageValues none = saved_teams_values({}, MatchTeams(), "it isn't a team file", true, TeamSlots());
    CHECK(none.at("none") == PageValue{true});
    CHECK(none.at("problem") == PageValue{std::string("it isn't a team file")});
    CHECK(none.at("count_note") == PageValue{std::string()});
    CHECK(std::get<PageRows>(none.at("rows")).empty());
}

TEST_CASE(
    "over the lobby, a team of a name in the lobby asks for nothing, nor any once it is full, and no computer "
    "team is listed",
    "[app]") {
    const std::vector<Team> saved{saved_team("1-UP", 0, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("Caf\xE9", 0, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("CPU 1", 2, wh::assets::TeamWeapon::MOLE_BOMB)};
    // A player's team of the same name as one of the host's takes it too.
    std::vector<wh::wormnet::LobbyTeamRow> lobby{
        {.name = "Caf\u00e9", .owner = "Ewa", .colour = 1, .worms = 3, .handicap = 0, .slot = 2}};
    const PageValues values = saved_teams_values(saved, lobby, {});
    CHECK(row(values, 0).at("action") == PageField{std::string("saved:0")});
    CHECK(row(values, 0).at("line") == PageField{std::string("Mole Bomb")});
    CHECK(row(values, 1).at("line") == PageField{std::string("Already in the lobby")});
    CHECK(row(values, 1).at("action") == PageField{std::string()});
    CHECK(row(values, 1).at("taken") == PageField{true});
    CHECK(std::get<PageRows>(values.at("rows")).size() == 2);
    CHECK(values.at("count_note") == PageValue{std::string("2 saved teams · 5 places left in the lobby")});
    CHECK(values.at("in_lobby") == PageValue{true});
    // No Team editor opens over the lobby.
    CHECK(values.at("can_edit") == PageValue{false});
    CHECK(saved_teams_values(saved, MatchTeams(), {}, true, TeamSlots()).at("in_lobby") == PageValue{false});

    lobby.resize(6);
    const PageValues full = saved_teams_values(saved, lobby, {});
    CHECK(row(full, 0).at("action") == PageField{std::string()});
    CHECK(row(full, 0).at("taken") == PageField{false});
    CHECK(full.at("count_note") == PageValue{std::string("2 saved teams · 0 places left in the lobby")});

    // A file of computer teams alone lists none over the lobby either.
    const std::vector<Team> computers{saved_team("CPU 1", 1, wh::assets::TeamWeapon::MOLE_BOMB)};
    const PageValues only = saved_teams_values(computers, {}, {});
    CHECK(std::get<PageRows>(only.at("rows")).empty());
    CHECK(only.at("none") == PageValue{true});
    CHECK(only.at("count_note") == PageValue{std::string("0 saved teams · 6 places left in the lobby")});

    const PageValues unread = saved_teams_values({}, lobby, "it isn't a team file");
    CHECK(unread.at("count_note") == PageValue{std::string()});
    CHECK(unread.at("problem") == PageValue{std::string("it isn't a team file")});
    CHECK(unread.at("none") == PageValue{true});
}

TEST_CASE("the first team listed that isn't in the match or the lobby is the one lit, past the computer teams",
          "[app]") {
    const std::vector<Team> saved{saved_team("CPU 1", 3, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("1-UP", 0, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("2-UP", 0, wh::assets::TeamWeapon::MOLE_BOMB),
                                  saved_team("3-UP", 0, wh::assets::TeamWeapon::MOLE_BOMB)};
    // After a delete, the file's places 1 to 3 are in slots 2 to 4.
    TeamSlots slots;
    slots.read(5);
    slots.deleted(1);
    MatchTeams teams;
    CHECK(first_free_team(saved, teams, slots) == std::size_t{1});
    CHECK(teams.add(saved[1], 2));
    CHECK(first_free_team(saved, teams, slots) == std::size_t{2});
    CHECK(teams.add(saved[3], 4));
    CHECK(first_free_team(saved, teams, slots) == std::size_t{2});
    CHECK(teams.add(saved[2], 3));
    CHECK(first_free_team(saved, teams, slots) == std::nullopt);
    CHECK(first_free_team({}, MatchTeams(), TeamSlots()) == std::nullopt);

    std::vector<wh::wormnet::LobbyTeamRow> lobby;
    CHECK(first_free_team(saved, lobby) == std::size_t{1});
    lobby.push_back({.name = "1-UP", .owner = "Ewa", .colour = 0, .worms = 3, .handicap = 0, .slot = 0});
    lobby.push_back({.name = "3-UP", .owner = "Ola", .colour = 1, .worms = 3, .handicap = 0, .slot = 1});
    CHECK(first_free_team(saved, lobby) == std::size_t{2});
    lobby.push_back({.name = "2-UP", .owner = "Ola", .colour = 1, .worms = 3, .handicap = 0, .slot = 2});
    CHECK(first_free_team(saved, lobby) == std::nullopt);
}

TEST_CASE("a saved team's row asks for it by its place", "[app]") {
    CHECK(saved_team_chosen("saved:0") == std::size_t{0});
    CHECK(saved_team_chosen("saved:31") == std::size_t{31});
    const std::string_view other =
        GENERATE(as<std::string_view>{}, "saved:", "saved:x", "saved:1x", "saved:-1", "save:1", "team:0:open");
    CAPTURE(other);
    CHECK_FALSE(saved_team_chosen(other).has_value());
}
