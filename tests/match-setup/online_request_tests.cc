// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::online_request: the lobby's player table and team selectors
// as WA.exe writes them, the host's map, and, for every online match of the
// replay dataset, the lobby that started it rebuilt from its header: the
// request is the header's but for what only a played recording has, and on the
// installed game (WA_GAME_DIR, not on CI) a match 3.8 recorded starts with the
// checksum WA.exe sent as command 9.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

#include <support/builtin_schemes_program.hh>
#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace wagame = wh::protocol::wagame;
namespace assets = wh::assets;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlinePlayer;
using wh::match_setup::OnlineTeam;
using wh::sim::setup::SetupBlocker;
using wh::sim::setup::TeamChoice;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes bytes_of(std::string_view text) {
    Bytes bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

void put_bytes(std::span<std::uint8_t> record, std::size_t at, std::span<const std::uint8_t> bytes) {
    std::ranges::copy(bytes, record.begin() + static_cast<std::ptrdiff_t>(at));
}

void put_text(std::span<std::uint8_t> record, std::size_t at, std::string_view text) {
    put_bytes(record, at, bytes_of(text));
}

template <typename T>
void put_value(std::span<std::uint8_t> record, std::size_t at, T value) {
    const auto bits = static_cast<std::make_unsigned_t<T>>(value);

    for (std::size_t byte = 0; byte < sizeof(T); ++byte) {
        record[at + byte] = static_cast<std::uint8_t>(bits >> (8 * byte));
    }
}

void put_name(std::span<std::uint8_t> record, std::size_t at, const wagame::Name& name) {
    if (const auto* raw = std::get_if<wagame::RawName>(&name)) {
        put_bytes(record, at, *raw);
    } else {
        put_bytes(record, at, std::get<wagame::CountedString<16>>(name).bytes);
    }
}

// The row WA.exe wrote a player slot from.
OnlinePlayer row_of(const wagame::PlayerSlot& slot) {
    OnlinePlayer row{};
    put_bytes(row, 0x00, slot.name.bytes);
    put_bytes(row, 0x11, slot.client_info.bytes);
    put_bytes(row, 0x42, slot.league.bytes);
    put_value(row, 0x6C, slot.machine);
    row[0x6E] = slot.team_count;
    put_value(row, 0x70, slot.speech_country);
    row[0x74] = slot.marker;
    row[0x77] = static_cast<std::uint8_t>(slot.flames);
    return row;
}

// The selector WA.exe wrote a team slot from.
OnlineTeam selector_of(const wagame::TeamSlot& slot) {
    OnlineTeam selector{};
    selector[0x00] = static_cast<std::uint8_t>(slot.player);
    selector[0x01] = static_cast<std::uint8_t>(slot.alliance);
    selector[0x02] = slot.wins;
    put_name(selector, 0x03, slot.name);
    put_bytes(selector, 0x14, slot.speech_bank.bytes);
    put_bytes(selector, 0x55, slot.fanfare.bytes);
    selector[0x96] = slot.speech_from_data_root;
    selector[0x97] = slot.fanfare_built_in.value_or(0);
    selector[0x98] = static_cast<std::uint8_t>(slot.worm_count);
    selector[0x99] = static_cast<std::uint8_t>(slot.handicap);
    selector[0x9A] = slot.passive;

    for (std::size_t worm = 0; worm < slot.worm_names.size(); ++worm) {
        put_name(selector, 0x9B + (17 * worm), slot.worm_names[worm]);
    }

    selector[0x123] = static_cast<std::uint8_t>(slot.store_index);
    selector[0x124] = slot.marker;
    selector[0x125] = static_cast<std::uint8_t>(slot.team_weapon);
    selector[0x126] = static_cast<std::uint8_t>(slot.gravestone);
    put_bytes(selector, 0x127, slot.flag_palette);
    put_bytes(selector, 0x527, slot.flag_pixels);
    put_bytes(selector, 0x67B, slot.grave_palette);
    put_bytes(selector, 0xA7B, slot.grave_pixels);
    return selector;
}

// data\current.thm of a generated map.
Bytes generated_thm() {
    Bytes thm{2, 0, 0, 0};
    assets::MapHeader header;
    header.seed = 1234;
    header.object_seed = 5678;
    header.terrain_word = 3;
    const auto bytes = assets::write_map_header(header);
    thm.insert(thm.end(), bytes.begin(), bytes.end());
    return thm;
}

OnlineTeam human_team(std::int8_t player, std::string_view name) {
    OnlineTeam selector{};
    selector[0x00] = static_cast<std::uint8_t>(player);
    put_text(selector, 0x03, name);
    selector[0x98] = 4;
    selector[0x124] = 1;
    return selector;
}

OnlineChoices two_players() {
    OnlineChoices choices;
    const assets::SchemeBody intermediate = wh::assets::test::made_builtin_schemes().load(2);
    std::ranges::copy(intermediate.bytes, choices.scheme.begin());
    choices.builtin_scheme = 2;

    for (std::size_t row = 0; row < 2; ++row) {
        put_text(choices.players[row], 0x00, row == 0 ? "Host" : "Me");
        choices.players[row][0x74] = 1;
    }

    choices.local_slot = 1;
    choices.local_name = "Me";
    choices.teams[0] = human_team(0, "Host team");
    choices.teams[3] = human_team(1, "My team");
    choices.map_thm = generated_thm();
    choices.seed = 0xC0FFEE;
    choices.logic_version = 500;
    return choices;
}

// The same lobby with nobody but its host.
OnlineChoices host_alone() {
    OnlineChoices choices = two_players();
    choices.players[1] = {};
    choices.teams[3] = {};
    choices.local_slot = 0;
    choices.local_name = "Host";
    return choices;
}

}  // namespace

TEST_CASE("an online round's request is the lobby's rows and selectors, unrecorded, with no peers",
          "[online request]") {
    const OnlineChoices choices = two_players();
    const auto online = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(online.has_value());
    const wh::sim::setup::MatchRequest& request = online.value().live.request;
    CHECK(request.logic_version == 500);
    CHECK_FALSE(request.plays_recording);
    CHECK_FALSE(request.recorded_online);
    CHECK(request.peers == 0);
    CHECK(request.build == 0);
    CHECK(request.rolling_seed == 0xC0FFEE);
    CHECK(request.local_slot == 1);
    CHECK(request.local_name == bytes_of("Me"));
    CHECK(request.builtin_scheme == 2);
    CHECK_FALSE(request.builtin_resource.empty());
    CHECK(request.players[0].value().name == bytes_of("Host"));
    CHECK(request.players[1].value().name == bytes_of("Me"));
    CHECK_FALSE(request.players[2].has_value());
    CHECK(request.teams[0].value().player == 0);
    CHECK(std::get<Bytes>(request.teams[0].value().name) == bytes_of("Host team"));
    CHECK(request.teams[3].value().player == 1);
    CHECK_FALSE(request.teams[1].has_value());
    CHECK(request.map == wh::sim::setup::MatchRequest::MapRequest{});
    CHECK(std::holds_alternative<assets::ThmFile>(online.value().live.land));
    CHECK_FALSE(request.host.from_wormnet);
    CHECK(request.host.network);
    CHECK(online.value().menu ==
          wh::match_setup::OnlineMenu{.without_draw = true, .without_sudden_death = true, .without_wins = false});
}

TEST_CASE("each field of a row and a selector goes where WA.exe writes it", "[online request]") {
    OnlineChoices choices = two_players();
    OnlinePlayer& row = choices.players[1];
    std::ranges::fill_n(row.begin(), 17, std::uint8_t{'n'});           // no terminator: 16 kept
    std::ranges::fill_n(row.begin() + 0x11, 0x31, std::uint8_t{'i'});  // 48 kept
    put_text(row, 0x42, "league");
    put_value<std::int16_t>(row, 0x6C, -1);
    row[0x6E] = 2;
    put_value<std::uint32_t>(row, 0x70, 49);
    row[0x77] = 0xFE;

    OnlineTeam& selector = choices.teams[3];
    selector[0x01] = 4;
    selector[0x02] = 3;
    put_text(selector, 0x14, "Thrombosis1");
    std::ranges::fill_n(selector.begin() + 0x55, 0x41, std::uint8_t{'f'});  // 64 kept
    selector[0x96] = 1;
    selector[0x97] = 1;
    selector[0x99] = 0xFF;
    selector[0x9A] = 7;
    put_text(selector, 0x9B + 17, "Worm 1");
    selector[0x123] = 9;
    selector[0x125] = 5;
    selector[0x126] = 0xFF;
    selector[0x127] = 10;
    selector[0x527 + 0x153] = 11;
    selector[0x67B + 0x3FF] = 12;
    selector[0xA7B + 0x2FF] = 13;

    const auto online = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(online.has_value());
    const wh::sim::setup::PlayerChoice& player = online.value().live.request.players[1].value();
    CHECK(player.name == Bytes(16, 'n'));
    CHECK(player.info == Bytes(48, 'i'));
    CHECK(player.league == bytes_of("league"));
    CHECK(player.machine == -1);
    CHECK(player.team_count == 2);
    CHECK(player.speech_country == 49);
    CHECK(player.flames == -2);

    const TeamChoice& team = online.value().live.request.teams[3].value();
    CHECK(team.alliance == 4);
    CHECK(team.wins == 3);
    CHECK(team.speech_bank == bytes_of("Thrombosis1"));
    CHECK(team.fanfare == Bytes(64, 'f'));
    CHECK(team.speech_from_data_root);
    CHECK(team.fanfare_built_in == 1);
    CHECK(team.worm_count == 4);
    CHECK(team.handicap == -1);
    CHECK(team.passive == 7);
    CHECK(std::get<Bytes>(team.worm_names[0]).empty());
    CHECK(std::get<Bytes>(team.worm_names[1]) == bytes_of("Worm 1"));
    CHECK(team.store_index == 9);
    CHECK(team.team_weapon == 5);
    CHECK(team.gravestone == -1);
    CHECK(team.flag_palette[0] == 10);
    CHECK(team.flag_pixels[0x153] == 11);
    CHECK(team.grave_palette[0x3FF] == 12);
    CHECK(team.grave_pixels[0x2FF] == 13);
}

TEST_CASE("below logic version 10 a team's names are their 17 bytes", "[online request]") {
    OnlineChoices choices = two_players();
    choices.logic_version = 9;
    const auto online = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(online.has_value());
    const TeamChoice& team = online.value().live.request.teams[0].value();
    std::array<std::uint8_t, 17> name{};
    put_text(name, 0, "Host team");
    CHECK(std::get<std::array<std::uint8_t, 17>>(team.name) == name);
    CHECK(std::get<std::array<std::uint8_t, 17>>(team.worm_names[7]) == std::array<std::uint8_t, 17>{});
}

TEST_CASE("this machine's name is kept to 40 letters, up to a terminator", "[online request]") {
    OnlineChoices choices = two_players();
    choices.local_name = std::string(50, 'x');
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes())
              .value()
              .live.request.local_name == Bytes(40, 'x'));
    choices.local_name = std::string("ab\0cd", 5);
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes())
              .value()
              .live.request.local_name == bytes_of("ab"));
}

TEST_CASE("a named map is the library's map by name, its seed the start's", "[online request]") {
    OnlineChoices choices = two_players();
    choices.map_thm.clear();
    choices.map_name = std::string(40, 'm');
    const auto online = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(online.has_value());
    const auto& map = online.value().live.request.map;
    CHECK(map.descriptor_kind == wh::sim::MapKind::NAMED);
    CHECK(map.seed == 0xC0FFEE);
    // The round starts one roll on, as loading the map leaves the seed.
    CHECK(online.value().live.request.rolling_seed == assets::roll_seed(0xC0FFEE));
    CHECK(map.name == Bytes(32, 'm'));
    CHECK(std::get<assets::NamedMap>(online.value().live.land).name == std::string(32, 'm'));

    choices.map_name = "Horny";
    choices.map_flag = true;
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).has_value());
    choices.map_flag = false;
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::UNPORTED);
}

TEST_CASE("a game joined from WormNET sets the front end's WormNET flag", "[online request]") {
    OnlineChoices choices = two_players();
    choices.from_wormnet = true;
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes())
              .value()
              .live.request.host.from_wormnet);
}

TEST_CASE("a scheme of the host's own has no built-in resource", "[online request]") {
    OnlineChoices choices = two_players();
    choices.builtin_scheme = -1;
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes())
              .value()
              .live.request.builtin_resource.empty());
}

TEST_CASE("an online round stops on no team, a computer team or a refused map", "[online request]") {
    OnlineChoices choices = two_players();
    SECTION("no team") {
        choices.teams = {};
        CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error().blocker ==
              SetupBlocker::REFUSED_BY_WA);
    }

    SECTION("a computer team") {
        choices.teams[0][0x00] = static_cast<std::uint8_t>(-3);
        CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error().blocker ==
              SetupBlocker::COMPUTER_TEAM);
    }

    SECTION("a map file the theme loader refuses") {
        choices.map_thm = {9, 9};
        CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error().blocker ==
              SetupBlocker::REFUSED_BY_WA);
    }
}

TEST_CASE("an online round checks its WORMHEAD rules and a later round keeps the rules it started with",
          "[online request]") {
    OnlineChoices choices = two_players();
    const auto plain = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->live.request.wormhead_rules.has_value());

    // The default block with no active rule is the WA path, request and all.
    const auto default_block = assets::write_wormhead_rules(assets::WormheadRules{});
    REQUIRE(default_block.has_value());
    choices.wormhead_rules = default_block.value();
    const auto defaulted = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(defaulted.has_value());
    CHECK_FALSE(defaulted->live.request.wormhead_rules.has_value());
    CHECK(defaulted->live.request == plain->live.request);

    // Unreadable bytes are unreadable; active or semantically unplayable
    // rules are unplayable.
    choices.wormhead_rules = {assets::WORMHEAD_RULES_VERSION, 1};
    const auto unreadable = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error().blocker == SetupBlocker::UNREADABLE_RULES);
    choices.wormhead_rules = assets::write_wormhead_rules({.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                                           .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE})
                                 .value();
    const auto immediate = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(immediate.has_value());
    REQUIRE(immediate->live.request.wormhead_rules.has_value());
    CHECK(immediate->live.request.wormhead_rules.value().turn_end == wh::sim::WormheadTurnEndPolicy::IMMEDIATE);
    choices.wormhead_rules = assets::write_wormhead_rules({.ghost_worms = true}).value();
    const auto unsupported = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unsupported.has_value());
    CHECK(unsupported.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    choices.wormhead_rules = assets::write_wormhead_rules({.fog_of_war = assets::WormheadFogOfWarRule{}}).value();
    CHECK(wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::UNPLAYABLE_RULES);
    choices.wormhead_rules = assets::write_wormhead_rules({.game_mode = assets::WormheadGameMode::RACE}).value();
    const auto unplayable = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unplayable.has_value());
    CHECK(unplayable.error().blocker == SetupBlocker::UNPLAYABLE_RULES);

    // An inherited rule state with valid-but-unsupported rules stops the next
    // round at this build's gate; a default state with no active rule is
    // preserved.
    wh::sim::setup::MatchRequest counted = plain->live.request;
    counted.wormhead_rules =
        wh::sim::WormheadRules{.turn_mode = wh::sim::WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true};
    OnlineChoices next_choices = two_players();
    next_choices.seed = 0x5EED;
    const auto next =
        wh::match_setup::next_online_request(next_choices, wh::assets::test::made_builtin_schemes(), counted,
                                             wh::sim::setup::PreMatch{}, wh::sim::RoundResults{});
    REQUIRE_FALSE(next.has_value());
    CHECK(next.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(next.error().detail == "WORMHEAD rules this version doesn't play yet");

    counted.wormhead_rules = wh::sim::WormheadRules{};
    const auto default_inherited =
        wh::match_setup::next_online_request(next_choices, wh::assets::test::made_builtin_schemes(), counted,
                                             wh::sim::setup::PreMatch{}, wh::sim::RoundResults{});
    REQUIRE(default_inherited.has_value());
    CHECK(default_inherited->live.request.wormhead_rules == counted.wormhead_rules);
    CHECK(default_inherited->live.request.logic_version == next_choices.logic_version);
}

TEST_CASE("a host who plays alone has no network by WA's rules, and has one by WORMHEAD rules", "[online request]") {
    OnlineChoices choices = host_alone();
    const auto network = [&choices] {
        return wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes())
            .value()
            .live.request.host.network;
    };
    CHECK_FALSE(network());

    // The default block has no rule of WORMHEAD's.
    choices.wormhead_rules = assets::write_wormhead_rules(assets::WormheadRules{}).value();
    CHECK_FALSE(network());

    choices.wormhead_rules = assets::write_wormhead_rules({.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                                           .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE})
                                 .value();
    CHECK(network());

    // A player without a team is on the network all the same.
    choices = two_players();
    choices.teams[3] = {};
    CHECK(network());
}

TEST_CASE("a later round has a network while anybody is left to play it with, and always by WORMHEAD rules",
          "[online request]") {
    wh::sim::setup::MatchRequest counted =
        wh::match_setup::online_request(two_players(), wh::assets::test::made_builtin_schemes()).value().live.request;
    REQUIRE(counted.host.network);
    const auto network = [&counted](const OnlineChoices& choices) {
        return wh::match_setup::next_online_request(choices, wh::assets::test::made_builtin_schemes(), counted,
                                                    wh::sim::setup::PreMatch{}, wh::sim::RoundResults{})
            .value()
            .live.request.host.network;
    };
    CHECK(network(two_players()));
    // The guest left after the round before.
    CHECK_FALSE(network(host_alone()));

    // The match keeps the rules it started with.
    counted.wormhead_rules = wh::sim::WormheadRules{.turn_mode = wh::sim::WormheadTurnMode::SIMULTANEOUS,
                                                    .turn_end = wh::sim::WormheadTurnEndPolicy::IMMEDIATE};
    CHECK(network(host_alone()));
}

TEST_CASE("the dataset's online matches set up again from their lobby give their recorded start", "[online request]") {
    const wh::filesystem::GameFolder folder(WA_GAME_DIR);
    const bool installed = folder.read("DATA\\Gfx\\Gfx.dir").has_value();
    std::size_t requests = 0;
    std::size_t starts = 0;

    for (const auto& entry : std::filesystem::directory_iterator(wh::testing::replays())) {
        const auto bytes = wh::sim::testing::file_bytes(entry.path());
        const auto file = wagame::parse(bytes);
        if (!file) {
            continue;
        }

        const auto header = wagame::parse_header(file.value());
        if (!header || !std::holds_alternative<wagame::MatchSetup>(header.value().setup)) {
            continue;
        }

        const auto& match = std::get<wagame::MatchSetup>(header.value().setup);

        // An online match: players in the table, this machine one of them.
        if (std::ranges::none_of(match.players, [](const auto& slot) { return slot.has_value(); }) ||
            !match.local_slot) {
            continue;
        }

        auto expected =
            wh::match_setup::request_from_header(header.value(), {}, wh::testing::installed_builtin_schemes());
        if (!expected) {
            continue;
        }

        // The match's first round (a later one carries the earlier rounds'
        // alliances and wins).
        if (expected.value().alliances.mode != 0) {
            continue;
        }

        INFO(entry.path().filename().string());
        OnlineChoices choices;

        for (std::size_t row = 0; row < match.players.size(); ++row) {
            if (match.players[row]) {
                choices.players[row] = row_of(*match.players[row]);
            }
        }

        for (std::size_t slot = 0; slot < header.value().teams.size(); ++slot) {
            if (header.value().teams[slot]) {
                choices.teams[slot] = selector_of(*header.value().teams[slot]);
            }
        }

        choices.local_slot = *match.local_slot;
        std::ranges::transform(match.local_name.bytes, std::back_inserter(choices.local_name),
                               [](std::uint8_t byte) { return static_cast<char>(byte); });
        choices.scheme = expected.value().scheme;
        choices.builtin_scheme = expected.value().builtin_scheme;
        choices.seed = match.seed;
        choices.logic_version = header.value().prefix.logic_version;
        choices.blood_default = match.blood_level_default;
        choices.rope_knock_default = match.rope_pushes_worm_default;
        const auto map = wh::match_setup::map_request(file.value().map_descriptor);
        if (map && map.value().descriptor_kind == wh::sim::MapKind::NAMED) {
            const Bytes& name = map.value().name;
            std::ranges::transform(name.begin(), std::ranges::find(name, std::uint8_t{0}),
                                   std::back_inserter(choices.map_name),
                                   [](std::uint8_t byte) { return static_cast<char>(byte); });
            choices.map_flag = assets::named_map_cavern(choices.map_name);
            // The start's seed is the map's; the recording has it rolled.
            choices.seed = map.value().seed;
            CHECK(assets::roll_seed(map.value().seed) == match.seed);
        } else if (map && std::to_underlying(map.value().descriptor_kind) < 0) {
            continue;  // a mission's map
        } else {
            choices.map_thm.assign(file.value().map_descriptor.begin(), file.value().map_descriptor.end());
        }

        const auto online = wh::match_setup::online_request(choices, wh::testing::installed_builtin_schemes());
        if (!online && online.error().blocker == SetupBlocker::COMPUTER_TEAM) {
            continue;
        }

        REQUIRE(online.has_value());
        const wh::sim::setup::MatchRequest& request = online.value().live.request;
        // The header's request but for what a played recording has.
        wh::sim::setup::MatchRequest& recorded = expected.value();
        recorded.plays_recording = false;
        recorded.container_format = 0;
        recorded.header_format = 0;
        recorded.build = 0;
        recorded.history.clear();
        // Older builds recorded the online byte and the peers; 3.8.1 clears
        // the peers before it records.
        recorded.recorded_online = false;
        recorded.peers = 0;

        // Below header format 14 a recording leaves the team's byte 97 out.
        for (auto& team : recorded.teams) {
            if (team && !team->fanfare_built_in) {
                team->fanfare_built_in = std::uint8_t{0};
            }
        }

        recorded.map = request.map.descriptor_kind == wh::sim::MapKind::NAMED
                           ? map.value()
                           : wh::sim::setup::MatchRequest::MapRequest{};
        // A live round runs over the network when the host isn't alone in it;
        // /play never does.
        recorded.host.network =
            std::ranges::count_if(match.players, [](const auto& slot) { return slot.has_value(); }) > 1;
        CHECK(request.players == recorded.players);
        CHECK(request.teams == recorded.teams);
        CHECK(request.scheme == recorded.scheme);
        CHECK(request.alliances == recorded.alliances);
        CHECK(request.map == recorded.map);
        CHECK(request.local_name == recorded.local_name);
        CHECK(request.rolling_seed == recorded.rolling_seed);
        CHECK(request.logic_version == recorded.logic_version);
        CHECK(request.builtin_scheme == recorded.builtin_scheme);
        CHECK(request.builtin_resource == recorded.builtin_resource);
        CHECK(request.blood_default == recorded.blood_default);
        CHECK(request.rope_knock_default == recorded.rope_knock_default);
        CHECK(request.local_slot == recorded.local_slot);
        CHECK(request.host == recorded.host);
        CHECK(request.recorded_online == recorded.recorded_online);
        CHECK(request.peers == recorded.peers);
        CHECK(request == recorded);
        ++requests;

        // The start from the recordings 3.8 made (header format 20), whose
        // logic WA.exe 3.8.1 plays.
        if (!installed || header.value().prefix.format_version != 20) {
            continue;
        }

        const auto set_up =
            wh::match_setup::set_up_match(request, online.value().live.land, folder, wh::match_setup::GfxArchive::GFX);
        if (!set_up) {
            continue;  // a setup the library stops on, as it does for the recording
        }

        const auto body =
            wagame::decode_body(file.value().body, wagame::replay_stream(file.value(), header.value().prefix));
        REQUIRE(body.has_value());
        const auto start = std::ranges::find_if(body.value(), [](const wagame::RecordedCommand& command) {
            return command.command.id == wh::protocol::commands::Id::START_CHECKSUM;
        });

        if (start == body.value().end()) {
            continue;
        }

        CHECK(set_up.value().start_checksum == static_cast<std::uint32_t>(start->command.payload.word(0)));
        ++starts;
    }

    CHECK(requests > 0);

    if (installed) {
        CHECK(starts > 0);
    }
}

TEST_CASE("a later round on a library map starts one roll on from the lobby's seed, as WA.exe recorded it",
          "[online request]") {
    // WA.exe's recording of a second online round on a library map: the lobby
    // started it with map seed 0x65ADE256, and the round's rolling seed is
    // 0x263D67DF.
    constexpr std::uint32_t LOBBY_SEED = 0x65ADE256;
    constexpr std::uint32_t ROLLED_SEED = 0x263D67DF;

    OnlineChoices choices = two_players();
    choices.map_thm.clear();
    choices.map_name = "Horny";
    choices.map_flag = true;
    const auto first = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(first.has_value());
    choices.seed = LOBBY_SEED;
    choices.logic_version = choices.logic_version - 1;
    const auto next = wh::match_setup::next_online_request(choices, wh::assets::test::made_builtin_schemes(),
                                                           first.value().live.request, wh::sim::setup::PreMatch{},
                                                           wh::sim::RoundResults{});
    REQUIRE(next.has_value());
    const wh::sim::setup::MatchRequest& request = next.value().live.request;
    CHECK(request.map.seed == LOBBY_SEED);
    CHECK(request.rolling_seed == ROLLED_SEED);
    CHECK(request.logic_version == choices.logic_version);
    CHECK(request.map ==
          wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).value().live.request.map);
}

TEST_CASE("a later round on a map file starts from the lobby's seed as it came, and stops as a first round does",
          "[online request]") {
    constexpr std::uint32_t NEXT_SEED = 0x5EED;

    OnlineChoices choices = two_players();
    const auto first = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(first.has_value());
    choices.seed = NEXT_SEED;
    const auto next = wh::match_setup::next_online_request(choices, wh::assets::test::made_builtin_schemes(),
                                                           first.value().live.request, wh::sim::setup::PreMatch{},
                                                           wh::sim::RoundResults{});
    REQUIRE(next.has_value());
    CHECK(next.value().live.request.rolling_seed == NEXT_SEED);

    choices.teams = {};
    const auto stopped = wh::match_setup::next_online_request(choices, wh::assets::test::made_builtin_schemes(),
                                                              first.value().live.request, wh::sim::setup::PreMatch{},
                                                              wh::sim::RoundResults{});
    REQUIRE_FALSE(stopped.has_value());
    CHECK(stopped.error() ==
          wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes()).error());
}
