// SPDX-License-Identifier: GPL-3.0-or-later
// The alliances' order and seed roll (setup/alliance_order.hh), their weapon
// rows (setup/alliance_weapon_rows.hh), the team flags after the land
// (setup/settings_finish.hh) and the whole pre-match in its order
// (setup/prepare_settings.hh). Each was checked against WA.exe's
// inside WA.exe on every replay and on fuzzed headers.
#include <wh/math/rand_generator.hh>
#include <wh/sim/setup/alliance_order.hh>
#include <wh/sim/setup/alliance_weapon_rows.hh>
#include <wh/sim/setup/prepare_settings.hh>
#include <wh/sim/setup/settings_finish.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

std::uint32_t roll(std::uint32_t seed) {
    wh::math::RandGenerator random(seed);
    const auto high = static_cast<std::uint32_t>(random.next()) << 16;
    return high + static_cast<std::uint32_t>(random.next());
}

// Two alliances: teams 0 and 2 in alliance 0, team 1 in alliance 1.
std::unique_ptr<PreMatch> two_alliances() {
    auto match = std::make_unique<PreMatch>();
    match->settings.alliance_count = 2;
    match->settings.team_count = 3;
    match->settings.roster[1].alliance = 1;
    match->rolling_seed = 12345;
    return match;
}

TeamChoice named(std::vector<std::uint8_t> name, std::int8_t team_weapon) {
    TeamChoice team;
    team.name = std::move(name);
    team.team_weapon = team_weapon;
    return team;
}

}  // namespace

TEST_CASE("the alliance draw picks the lead and each alliance's first team from the seed", "[setup][alliances]") {
    auto const match = two_alliances();
    draw_alliances(*match);
    std::uint32_t seed = roll(12345);
    CHECK(match->settings.first_alliance == 12345 % 2);
    CHECK(match->settings.alliances[0].opening_team == static_cast<std::int8_t>(seed % 2));
    seed = roll(seed);
    CHECK(match->settings.alliances[1].opening_team == 0);
    CHECK(match->rolling_seed == roll(seed));
    roll_match_seed(*match);
    CHECK(match->settings.match_seed == roll(seed));
    CHECK(match->rolling_seed == roll(roll(seed)));

    // An alliance with no team draws nothing.
    auto const gap = two_alliances();
    gap->settings.roster[1].alliance = 0;
    draw_alliances(*gap);
    CHECK(gap->rolling_seed == roll(roll(12345)));
}

TEST_CASE("the recorded order is drawn, read, or drawn and read over", "[setup][alliances]") {
    MatchRequest request;
    request.header_format = 12;
    request.logic_version = 0;
    request.alliances.mode = 0;
    auto const drawn = two_alliances();
    apply_alliance_order(request, *drawn);
    CHECK(drawn->rolling_seed != 12345);
    CHECK(drawn->earlier_games == 0);

    request.alliances = {.mode = 3,
                         .lead = 1,
                         .entries = {{.first_team = 1, .stocked_weapons = {}},
                                     {.first_team = 0, .stocked_weapons = std::array<std::uint8_t, 0x8E>{7}}},
                         .worm_select = WormSelect::CHOSEN};
    auto const read = two_alliances();
    read->scheme[0x09] = 1;
    apply_alliance_order(request, *read);
    CHECK(read->rolling_seed == 12345);
    CHECK(read->settings.first_alliance == 1);
    CHECK(read->settings.alliances[0].opening_team == 1);
    CHECK(read->stocked_weapons[1][0] == 7);
    CHECK(read->settings.worm_select == WormSelect::CHOSEN);
    CHECK(read->earlier_games == 3);

    request.alliances.mode = 0xFFFF;
    auto const both = two_alliances();
    apply_alliance_order(request, *both);
    CHECK(both->rolling_seed != 12345);
    CHECK(both->settings.alliances[0].opening_team == 1);
    CHECK(both->settings.worm_select == WormSelect::IN_ORDER);  // scheme byte 9 is 0

    // The worm select needs header format 12 and logic -1 to 1.
    for (const auto& [format, logic] : {std::pair{11, 0}, std::pair{12, -2}, std::pair{12, 2}}) {
        MatchRequest other = request;
        other.header_format = static_cast<std::uint16_t>(format);
        other.logic_version = logic;
        auto const match = two_alliances();
        match->scheme[0x09] = 1;
        apply_alliance_order(other, *match);
        CHECK(match->settings.worm_select == WormSelect::IN_ORDER);
    }

    MatchRequest no_select = request;
    no_select.alliances.worm_select.reset();
    auto const none = two_alliances();
    none->scheme[0x09] = 1;
    apply_alliance_order(no_select, *none);
    CHECK(none->settings.worm_select == WormSelect::IN_ORDER);
}

TEST_CASE("the weapon rows take delays from the scheme and ammunition from the first team", "[setup][rows]") {
    MatchRequest const request;
    auto const match = two_alliances();
    match->settings.logic_version = 500;
    match->settings.teams_stock_alliance = 0;
    match->scheme[0x24] = 3;          // the bazooka's ammunition (kind 1, slot 0)
    match->scheme[0x26] = 2;          // and its delay
    match->scheme[0x24 + 4 * 1] = 10;  // homing missile: unlimited
    match->scheme[0xDA] = 0xFF;       // a super weapon's delay of -1: -2 from logic 406
    match->stocked_weapons[0][2] = 5;
    rebuild_alliance_weapon_rows(request, *match);
    const SettingsBlock& s = match->settings;
    CHECK(s.alliances[5].delays[1] == 2);
    CHECK(s.alliances[0].ammo[1] == 8);   // 5 stocked + 3, once for the alliance
    CHECK(s.alliances[0].ammo[2] == -1);
    CHECK(s.alliances[1].ammo[1] == 3);
    CHECK(s.alliances[2].ammo[1] == 0);   // not in use
    CHECK(match->earlier_games == 1);
    CHECK(s.alliances[0].delays[41] == 0);

    // Before logic 406 a negative delay stays; below 53 kind 41 is cleared.
    auto const old = two_alliances();
    old->settings.logic_version = 52;
    old->scheme[0xDA] = 0xFF;
    rebuild_alliance_weapon_rows(request, *old);
    CHECK(old->settings.alliances[0].delays[41] == 0);
}

TEST_CASE("teams_stock_alliance decides who adds the scheme's ammunition", "[setup][rows]") {
    MatchRequest request;
    const auto ammo = [&](std::int8_t carry, std::uint8_t stocking, std::uint32_t earlier) {
        auto const match = two_alliances();
        match->settings.logic_version = 13;
        match->settings.teams_stock_alliance = carry;
        match->scheme[0x08] = stocking;
        match->scheme[0x24] = 3;
        match->earlier_games = earlier;
        match->stocked_weapons[0][2] = 5;
        rebuild_alliance_weapon_rows(request, *match);
        return match->settings.alliances[0].ammo[1];
    };
    CHECK(ammo(-1, 0, 0) == 3);   // cleared, then the last team's
    CHECK(ammo(-1, 1, 0) == 11);  // stockpiling keeps the stock; each team adds
    CHECK(ammo(1, 0, 0) == 11);
    CHECK(ammo(0, 2, 1) == 5);    // anti-stockpiling after the first game
    CHECK(ammo(0, 2, 0) == 8);
    // Stocked as unlimited (-1): the scheme adds nothing.
    const auto unlimited = two_alliances();
    unlimited->settings.logic_version = 500;
    unlimited->scheme[0x24] = 3;
    unlimited->stocked_weapons[0][2] = 0xFF;
    unlimited->stocked_weapons[0][3] = 0xFF;
    rebuild_alliance_weapon_rows(request, *unlimited);
    CHECK(unlimited->settings.alliances[0].ammo[1] == -1);

    auto const passive = two_alliances();
    passive->settings.roster[0].passive = 1;
    passive->scheme[0x24] = 3;
    rebuild_alliance_weapon_rows(request, *passive);
    CHECK(passive->settings.alliances[0].ammo[1] == 3);  // team 2 adds it
}

TEST_CASE("the weapon rows read the scheme's slots by how each kind is read", "[setup][rows]") {
    MatchRequest request;
    const auto rows = [&](std::int32_t logic) {
        auto match = std::make_unique<PreMatch>();
        match->settings.logic_version = logic;
        match->settings.alliance_count = 1;
        match->settings.team_count = 1;

        for (std::size_t slot = 0; slot < 0x124 - 0x24; ++slot) {
            match->scheme[0x24 + slot] = 1;
        }

        rebuild_alliance_weapon_rows(request, *match);
        return match;
    };
    const auto current = rows(500);
    const AllianceRow& row = current->settings.alliances[0];
    // The kinds by how they are read (the table).
    CHECK(row.delays[63] == 1);  // a utility, from logic 92
    CHECK(row.delays[67] == 1);  // from logic 420
    CHECK(row.delays[66] == 1);  // from logic 92
    CHECK(row.delays[57] == 0);  // none
    CHECK(row.delays[68] == 0);  // the slot records
    CHECK(row.delays[69] == 0);  // not stocked
    CHECK(row.ammo[57] == -1);   // none: -1
    CHECK(row.ammo[25] == 0);    // its delay only
    CHECK(row.ammo[60] == 1);    // a super weapon
    const auto old = rows(91);
    CHECK(old->settings.alliances[0].delays[63] == 0);
    CHECK(old->settings.alliances[0].delays[66] == 0);
    CHECK(rows(419)->settings.alliances[0].delays[67] == 0);
}

TEST_CASE("a built-in scheme's resource overrides delays and adds ammunition", "[setup][rows]") {
    std::vector<std::uint8_t> resource(5 + 0x124, 0);
    resource[5 + 0x26 + 4 * 40] = 4;   // the utility in slot 40 (kind 63): delay 4
    resource[5 + 0x24 + 4 * 40] = 10;  // its ammunition: -2
    resource[5 + 0xDA + 4 * 5] = 3;    // the super weapon in slot 5 (kind 41): delay 3
    resource[5 + 0xD8 + 4 * 5] = 2;    // its ammunition: +2
    resource[5 + 0x24 + 4 * 37] = 6;   // kind 25 (its delay only): ammunition for index 17 only
    const auto rows = [&](std::int8_t index) {
        MatchRequest request;
        request.builtin_scheme = index;
        request.builtin_resource = resource;
        auto match = std::make_unique<PreMatch>();
        match->settings.logic_version = 500;
        match->settings.alliance_count = 1;
        match->settings.team_count = 1;
        rebuild_alliance_weapon_rows(request, *match);
        return match;
    };
    const auto one = rows(1);
    CHECK(one->settings.alliances[0].delays[63] == 4);
    CHECK(one->settings.alliances[0].delays[41] == 3);
    CHECK(one->settings.alliances[0].ammo[63] == -2);
    CHECK(one->settings.alliances[0].ammo[41] == 2);
    CHECK(one->settings.alliances[0].ammo[25] == 0);
    CHECK(rows(17)->settings.alliances[0].ammo[25] == 6);
    CHECK(rows(4)->settings.alliances[0].delays[63] == 0);  // no resource read
    MatchRequest truncated;
    truncated.builtin_scheme = 2;
    truncated.builtin_resource = {1, 2, 3};
    auto const match = std::make_unique<PreMatch>();
    rebuild_alliance_weapon_rows(truncated, *match);
    CHECK(match->settings.alliances[0].delays[63] == 0);
}

TEST_CASE("a team weapon adds its bonus to the alliance's first team", "[setup][rows]") {
    MatchRequest request;
    request.teams[0] = named({'a'}, 0);
    request.teams[1] = named({'b'}, 9);   // not a team weapon
    request.teams[2] = named({'c'}, 1);
    const auto bonus = [&](std::int32_t logic, std::int8_t carry) {
        auto match = two_alliances();
        // With teams_stock_alliance below 0 each team clears the row: one team.
        match->settings.team_count = carry < 0 ? 1 : 3;
        match->settings.logic_version = logic;
        match->settings.teams_stock_alliance = carry;
        match->scheme[0x22] = 1;
        match->settings.roster[0].name[0] = 'a';
        match->settings.roster[1].name[0] = 'b';
        match->settings.roster[2].name[0] = 'z';  // no team of that name
        rebuild_alliance_weapon_rows(request, *match);
        return match;
    };
    // Team weapon 0: one more of kind 44 (the table).
    CHECK(bonus(500, 0)->settings.alliances[0].ammo[44] == 1);
    CHECK(bonus(-3, 0)->settings.alliances[0].ammo[44] == 1);
    CHECK(bonus(20, 1)->settings.alliances[0].ammo[44] == 1);
    CHECK(bonus(500, -1)->settings.alliances[0].ammo[44] == 1);
    // A team that is not its alliance's opening team adds nothing from logic 21.
    auto const later = two_alliances();
    later->settings.logic_version = 500;
    later->scheme[0x22] = 1;
    later->settings.alliances[0].opening_team = 1;
    later->settings.roster[0].name[0] = 'a';
    rebuild_alliance_weapon_rows(request, *later);
    CHECK(later->settings.alliances[0].ammo[44] == 0);
    // Scheme byte 0x22 must be exactly 1.
    auto const two = two_alliances();
    two->scheme[0x22] = 2;
    two->settings.roster[0].name[0] = 'a';
    rebuild_alliance_weapon_rows(request, *two);
    CHECK(two->settings.alliances[0].ammo[44] == 0);
}

TEST_CASE("the team flags follow the participants' builds", "[setup][flags]") {
    const auto flags = [](std::int32_t logic, std::vector<std::array<std::int32_t, 2>> participants, std::int8_t local,
                          std::int32_t build = -1) {
        auto const match = std::make_unique<PreMatch>();
        SettingsBlock& s = match->settings;
        s.logic_version = logic;
        s.plays_recording = 1;
        s.win_condition = WinCondition::LAST_ALLIANCE;
        s.build = build;
        s.local_participant = local;
        s.participant_count = static_cast<std::uint8_t>(participants.size());

        for (std::size_t index = 0; index < participants.size(); ++index) {
            s.participants[index].build = participants[index][0];
            s.participants[index].engine_version = participants[index][1];
        }

        for (AllianceRow& row : s.alliances) {
            row.delays[55] = 5;
        }

        finish_settings({.indestructible_border = true}, *match);
        return std::array<std::int32_t, 4>{s.launch_flags[0], s.launch_flags[1], s.weapon_drop_flags_hidden,
                                           s.alliances[0].delays[55]};
    };
    // From logic 78 the first flag is set; a border keeps the nuclear bomb sealed.
    CHECK(flags(500, {{450, 304}}, 0) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(304, {{450, 304}}, 0) == std::array<std::int32_t, 4>{1, 1, 1, 99});
    CHECK(flags(304, {{450, 400}}, 0) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(304, {{1030, 304}, {450, 304}, {450, 304}, {1, 0}}, -1) == std::array<std::int32_t, 4>{1, 1, 1, 99});
    CHECK(flags(304, {{1030, 304}, {450, 304}, {1, 0}}, -1) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(304, {{1030, 304}, {1, 0}}, 1) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(304, {}, 0, 450) == std::array<std::int32_t, 4>{1, 1, 1, 99});
    CHECK(flags(304, {}, 0, 451) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    // Below logic 78 the first flag is build 47's.
    CHECK(flags(77, {{47, 0}}, 0) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(77, {{46, 0}}, 0) == std::array<std::int32_t, 4>{0, 0, 0, 99});
    CHECK(flags(77, {{1003, 0}, {47, 0}, {46, 0}}, -1) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(77, {{1003, 0}, {46, 0}}, 0) == std::array<std::int32_t, 4>{0, 0, 0, 99});
    CHECK(flags(77, {{1003, 0}, {47, 0}}, 1) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(77, {}, 0, 47) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(77, {}, 0, 46) == std::array<std::int32_t, 4>{0, 0, 0, 99});
    // The local participant decides only below the newest build.
    CHECK(flags(304, {{450, 304}, {1030, 0}}, 1) == std::array<std::int32_t, 4>{1, 1, 1, 99});
    CHECK(flags(77, {{47, 0}, {1003, 0}}, 1) == std::array<std::int32_t, 4>{1, 1, 0, 99});
    CHECK(flags(-3, {{-1, -2}, {1003, 0}}, 1)[3] == 99);
    // A live match has no local participant to look at.
    const auto live_flags = [&] {
        const auto match = std::make_unique<PreMatch>();
        match->settings.logic_version = 77;
        match->settings.participant_count = 1;
        match->settings.participants[0].build = 47;
        match->settings.local_participant = 0;
        fix_team_flags(*match);
        return match->settings.launch_flags[0];
    };
    CHECK(live_flags() == 1);
    // Below logic -2 the bomb stays sealed only for an old enough recording.
    CHECK(flags(-3, {{-1, -3}}, 0)[3] == 5);  // untouched
    CHECK(flags(-3, {{-1, -2}}, 0)[3] == 99);
    CHECK(flags(-3, {{1003, 0}, {-1, -3}}, -1)[3] == 5);
    CHECK(flags(-3, {{1003, 0}, {5, 0}, {6, 0}, {-1, -3}}, -1)[3] == 99);
    CHECK(flags(-3, {{1003, 0}, {5, 0}}, 1)[3] == 99);
    CHECK(flags(-3, {}, 0, 1002)[3] == 99);
    CHECK(flags(-3, {}, 0, 1003)[3] == 5);

    // Without a border a sealed delay is reset.
    auto const open = std::make_unique<PreMatch>();
    open->settings.logic_version = 500;
    open->settings.win_condition = WinCondition::LAST_ALLIANCE;
    open->settings.participant_count = 1;
    open->settings.participants[0].build = 47;
    open->settings.alliances[2].delays[55] = 99;
    open->settings.alliances[3].delays[55] = 5;
    finish_settings({}, *open);
    CHECK(open->settings.alliances[2].delays[55] == 0);
    CHECK(open->settings.alliances[3].delays[55] == 5);
    CHECK(open->settings.indestructible_border == 0);
    // A mission's settings (another win condition): only a recording from
    // build 1003 to 1074 seals it.
    auto const mission = std::make_unique<PreMatch>();
    mission->settings.logic_version = 500;
    mission->settings.win_condition = WinCondition::PLAYERS_SURVIVE;
    mission->settings.plays_recording = 1;
    mission->settings.build = 1010;
    mission->settings.indestructible_border = 1;
    fix_team_flags(*mission);
    CHECK(mission->settings.alliances[0].delays[55] == 99);
    mission->settings.build = 1080;
    fix_team_flags(*mission);
    CHECK(mission->settings.alliances[0].delays[55] == 0);
    mission->settings.plays_recording = 0;
    mission->settings.alliances[0].delays[55] = 99;
    fix_team_flags(*mission);
    CHECK(mission->settings.alliances[0].delays[55] == 0);
    // A front-end match without participants and without a border keeps a
    // sealed delay.
    const auto quiet = std::make_unique<PreMatch>();
    quiet->settings.logic_version = 500;
    quiet->settings.win_condition = WinCondition::LAST_ALLIANCE;
    quiet->settings.alliances[0].delays[55] = 99;
    fix_team_flags(*quiet);
    CHECK(quiet->settings.alliances[0].delays[55] == 99);
    // The second flag is cleared by SettingsBlock::rounds_to_win.
    auto const counted = std::make_unique<PreMatch>();
    counted->settings.logic_version = 500;
    counted->settings.rounds_to_win = 1;
    fix_team_flags(*counted);
    CHECK(counted->settings.launch_flags[0] == 1);
    CHECK(counted->settings.launch_flags[1] == 0);
    // Below logic -2 with no participants, a live match keeps the seal untouched.
    auto const live = std::make_unique<PreMatch>();
    live->settings.logic_version = -3;
    live->settings.win_condition = WinCondition::LAST_ALLIANCE;
    live->settings.alliances[0].delays[55] = 99;
    fix_team_flags(*live);
    CHECK(live->settings.alliances[0].delays[55] == 99);
}

TEST_CASE("prepare_settings runs the pre-match in the worker's order and stops with it", "[setup][pre-match]") {
    MatchRequest request;
    request.logic_version = 500;
    request.rolling_seed = 1;
    request.teams[0] = named({'a'}, -1);
    const auto prepared = prepare_settings(request);
    REQUIRE(prepared.has_value());
    CHECK(prepared->settings.team_count == 1);
    CHECK(prepared->settings.match_seed != 0);
    CHECK(prepared->earlier_games == 1);

    MatchRequest hangs = request;
    PlayerChoice player;
    player.info = {0x5E, 0xE1, 0x7E, 0x69, 2, 1, 0xFE, 1};
    hangs.players[0] = player;
    CHECK_FALSE(prepare_settings(hangs).has_value());

    MatchRequest outside = request;
    outside.logic_version = 29;
    outside.scheme[0x25] = 0x40;
    CHECK_FALSE(prepare_settings(outside).has_value());
}

TEST_CASE("prepare_settings stops before drawing among no alliances", "[setup][pre-match]") {
    MatchRequest request;
    request.logic_version = 500;
    for (const std::uint16_t mode : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
        request.alliances.mode = mode;
        const auto prepared = prepare_settings(request);
        REQUIRE_FALSE(prepared.has_value());
        CHECK(prepared.error().blocker == SetupBlocker::REFUSED_BY_WA);
    }

    // An order read from earlier games draws nothing.
    request.alliances.mode = 1;
    CHECK(prepare_settings(request).has_value());
}
