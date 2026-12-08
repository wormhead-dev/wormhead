// SPDX-License-Identifier: GPL-3.0-or-later
// The team region as the match starts (the roster's build,
// teams/team_roster_build.hh).
#include <teams/team_roster_build.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace wh::sim;

namespace {

template <std::size_t N>
void name(std::array<std::uint8_t, N>& field, std::string_view text) {
    field.fill(0);

    for (std::size_t index = 0; index < text.size(); ++index) {
        field[index] = static_cast<std::uint8_t>(text[index]);
    }
}

template <std::size_t N>
std::string text_of(const std::array<std::uint8_t, N>& field, std::size_t length) {
    std::string text;

    for (std::size_t index = 0; index < length; ++index) {
        text.push_back(static_cast<char>(field[index]));
    }

    return text;
}

}  // namespace

TEST_CASE("each team gets its name, owner, worms and total health from its roster record", "[teams][roster]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->logic_version = 500;
    settings->local_participant = 2;
    settings->team_count = 2;
    RosterRecord& first = settings->roster[0];
    name(first.name, "Red");
    first.player = -1;
    first.passive = 1;
    first.alliance = 3;
    first.worm_count = 2;
    first.worms[0].health = 100;
    name(first.worms[0].name, "Boggy");
    first.worms[1].health = 0xFFFF;
    settings->roster[1].alliance = -2;
    const auto match = std::make_unique<MatchState>();
    match->data.teams.teams[0].worms[0].turn_seconds = 7;
    match->data.teams.teams[0].worms[0].kills = 9;
    match->data.teams.turn_kills = 5;
    match->transient.active_teams.count = 4;
    build_team_roster(*settings, *match);

    const TeamRegion& region = match->data.teams;
    CHECK(region.turn_kills == 0);
    CHECK(region.team_count == 2);
    const TeamRecord& red = region.teams[0];
    CHECK(text_of(red.name, 4) == std::string_view("Red\0", 4));
    CHECK(red.player == -1);
    CHECK(red.roster_byte_2 == 1);
    CHECK(red.worm_count == 2);
    CHECK(red.total_health == 100 + 0xFFFF);
    CHECK(red.previous_alliance_group == 0);
    CHECK(region.teams[1].previous_alliance_group == 3);
    CHECK(region.teams[2].previous_alliance_group == -2);
    const WormRecord& boggy = red.worms[0];
    CHECK(boggy.control_state == WormState::AWAITING_SPAWN);
    CHECK(boggy.health == 100);
    CHECK(boggy.starting_health == 100);
    // `turn_seconds` is the one field the builder leaves; the rest is cleared.
    CHECK(boggy.turn_seconds == 7);
    CHECK(boggy.kills == 0);
    CHECK(text_of(boggy.name, 6) == std::string_view("Boggy\0", 6));
    CHECK(match->setup.weapon_rules_version == 500);
    CHECK(match->setup.local_player == 2);
    CHECK(match->transient.active_teams.count == 0);
    CHECK(match->unported.parts.empty());
}

TEST_CASE("names are copied as strncpy copies 16 bytes", "[teams][roster]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->logic_version = 500;
    settings->team_count = 1;
    RosterRecord& team = settings->roster[0];
    name(team.name, "ABCDEFGHIJKLMNOPQ");
    team.worm_count = 1;
    team.worms[0].name = {'W', 0, 'x', 'y'};
    const auto match = std::make_unique<MatchState>();
    match->data.teams.teams[0].worms[0].name[18] = 0x55;
    build_team_roster(*settings, *match);
    const TeamRecord& record = match->data.teams.teams[0];
    CHECK(text_of(record.name, 16) == "ABCDEFGHIJKLMNOP");
    const WormRecord& worm = record.worms[0];
    CHECK(worm.name[0] == 'W');
    // After the terminator, zeros; past the 16 copied, what was there.
    CHECK(worm.name[2] == 0);
    CHECK(worm.name[18] == 0x55);
}

TEST_CASE("the sixth team's alliance goes into the dword after the records", "[teams][roster]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->team_count = 6;
    settings->roster[5].alliance = 4;
    const auto match = std::make_unique<MatchState>();
    build_team_roster(*settings, *match);
    CHECK(match->data.teams.last_team_alliance_group == 4);
}

TEST_CASE("the alliances' inventories take the rows, a weapon without ammunition losing its delay below 406",
          "[teams][roster]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->alliance_count = 2;
    settings->alliances[1].ammo[3] = -1;
    settings->alliances[1].delays[3] = 2;
    settings->alliances[1].delays[4] = 3;
    const auto match = std::make_unique<MatchState>();
    match->data.alliance_turns[1] = 5;
    settings->logic_version = 405;
    build_team_roster(*settings, *match);
    const TeamRegion& region = match->data.teams;
    CHECK(region.alliance_group_count == 2);
    CHECK(region.inventories[1].counts[3] == -1);
    CHECK(region.inventories[1].flags[3] == 2);
    CHECK(region.inventories[1].flags[4] == 0);
    CHECK(match->data.alliance_turns[1] == 0);
    settings->logic_version = 406;
    build_team_roster(*settings, *match);
    CHECK(region.inventories[1].flags[4] == 3);
}

TEST_CASE("below logic 10 names are copied as strcpy copies, leaving what follows the terminator", "[teams][roster]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->logic_version = 9;
    settings->team_count = 2;
    name(settings->roster[0].name, "ABC");
    name(settings->roster[1].name, "ABCDEFGHIJKLMNOP");
    settings->roster[0].worm_count = 1;
    settings->roster[0].worms[0].name = {'W', 0, 'x', 'y'};
    const auto match = std::make_unique<MatchState>();
    TeamRecord& first = match->data.teams.teams[0];
    TeamRecord& second = match->data.teams.teams[1];
    first.name.fill(0x55);
    first.unknown_1 = 0xAABBCCDD;
    second.unknown_1 = 0xAABBCCDD;
    first.worms[0].name.fill(0x66);
    build_team_roster(*settings, *match);
    CHECK(text_of(first.name, 4) == std::string("ABC\0", 4));
    CHECK(first.name[4] == 0x55);
    CHECK(first.name[15] == 0x55);
    CHECK(first.unknown_1 == 0xAABBCCDD);
    // A name of 16 ends on the next dword.
    CHECK(text_of(second.name, 16) == "ABCDEFGHIJKLMNOP");
    CHECK(second.unknown_1 == 0xAABBCC00);
    const WormRecord& worm = first.worms[0];
    CHECK(worm.name[0] == 'W');
    CHECK(worm.name[1] == 0);
    CHECK(worm.name[2] == 0x66);
    CHECK(worm.name[19] == 0x66);
    CHECK(match->unported.parts.empty());
}

TEST_CASE("below logic 10 a name without its terminator is a stop", "[teams][roster]") {
    for (const bool worm : {false, true}) {
        CAPTURE(worm);
        const auto settings = std::make_unique<SettingsBlock>();
        settings->logic_version = 9;
        settings->team_count = 1;
        settings->roster[0].worm_count = 1;

        if (worm) {
            settings->roster[0].worms[0].name.fill('w');
        } else {
            settings->roster[0].name.fill('t');
        }

        const auto match = std::make_unique<MatchState>();
        build_team_roster(*settings, *match);
        CHECK(match->unported.parts ==
              std::vector<std::string_view>{"a name without its terminator below logic 10, which strcpy copies past"});
    }
}
