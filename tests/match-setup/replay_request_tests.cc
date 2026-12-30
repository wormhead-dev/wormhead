// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::request_from_header on the tracked replays and on headers
// built here. What the setup builds from the request was checked against
// WA.exe's own on every replay of both replay folders.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/protocol/wagame.hh>

#include <support/builtin_schemes_program.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name tests/protocol/dataset"
#endif
namespace wagame = wh::protocol::wagame;
using wh::sim::setup::HostSwitches;
using wh::sim::setup::SetupBlocker;

namespace {

std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

wagame::Header header_of(const std::string& name) {
    const auto bytes = file_bytes(std::filesystem::path(WH_PROTOCOL_DATASET_DIR) / name);
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    auto header = wagame::parse_header(file.value());
    REQUIRE(header.has_value());
    return std::move(header).value();
}

// A kind 1 header with one player and two teams in two alliances.
wagame::Header small_header() {
    wagame::Header header;
    header.prefix.format_version = 20;
    header.prefix.logic_version = 500;
    header.prefix.kind = wagame::BodyKind::MATCH;
    header.prefix.times = {{.time = 10, .kind = wagame::TimestampKind::REDUB},
                           {.time = 20, .kind = wagame::TimestampKind::CREATION}};
    wagame::MatchSetup match;
    match.scheme.builtin = std::int8_t{-1};
    match.scheme.version = wagame::SchemeVersion::V1;
    match.scheme.data.assign(0xD8, 3);
    match.seed = 1234;
    match.local_slot = std::uint8_t{0};
    match.players[0] = wagame::PlayerSlot{};
    match.players[0].value().name.bytes = {'P', 'i', 'o'};
    match.alliances.earlier_games = 2;
    match.alliances.order = wagame::AllianceOrder{
        .lead = 1,
        .alliances = {{.first_team = 0, .stock = {}},
                      {.first_team = 0,
                       .stock = wagame::StockedWeapons{.marker = 1, .weapons = std::array<std::uint8_t, 0x8E>{}}}},
        .worm_select = std::to_underlying(wh::sim::WormSelect::CHOSEN)};
    header.setup = match;

    for (std::size_t slot = 0; slot < 2; ++slot) {
        wagame::TeamSlot team;
        team.alliance = static_cast<std::int8_t>(slot);
        team.name = wagame::CountedString<16>{.bytes = {'T'}};
        team.worm_names.fill(wagame::RawName{'W'});
        header.teams[slot * 2] = team;
    }

    header.build_stamp = wagame::BuildStamp{.key = 0xEF5B5835, .exe_stamp = 0};
    return header;
}

}  // namespace

TEST_CASE("a replay's header becomes the match request field by field", "[replay request]") {
    for (const char* name : {"offline-500-long.WAgame", "offline-500-short.WAgame", "offline-logic0.WAgame",
                             "offline-2017-header-only.WAgame"}) {
        INFO(name);
        const wagame::Header header = header_of(name);
        const auto request =
            wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes());
        REQUIRE(request.has_value());
        const auto& match = std::get<wagame::MatchSetup>(header.setup);
        CHECK(request->logic_version == header.prefix.logic_version);
        CHECK(request->header_format == header.prefix.format_version);
        CHECK(request->rolling_seed == match.seed);
        CHECK(request->history.size() == header.prefix.times.size());
        const auto body = wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), match.scheme.builtin,
                                                         static_cast<wh::assets::SchemeVersion>(match.scheme.version),
                                                         match.scheme.data);
        CHECK(std::ranges::equal(request->scheme, body.bytes));

        for (std::size_t slot = 0; slot < header.teams.size(); ++slot) {
            CHECK(request->teams[slot].has_value() == header.teams[slot].has_value());
        }

        for (std::size_t slot = 0; slot < match.players.size(); ++slot) {
            CHECK(request->players[slot].has_value() == match.players[slot].has_value());
        }
    }
}

TEST_CASE("a built header's fields land where the setup reads them", "[replay request]") {
    const wagame::Header header = small_header();
    HostSwitches host;
    host.from_wormnet = true;
    const auto request = wh::match_setup::request_from_header(header, host, wh::assets::test::made_builtin_schemes());
    REQUIRE(request.has_value());
    CHECK(request->build == 0x47C);
    CHECK(request->host == host);
    // The records are pushed at the front, so the creation record is first.
    REQUIRE(request->history.size() == 2);
    CHECK(request->history[0].time == 20);
    CHECK(request->history[1].kind == std::to_underlying(wagame::TimestampKind::REDUB));
    CHECK(request->builtin_scheme == -1);
    CHECK(request->builtin_resource.empty());
    CHECK(request->local_slot == 0);
    CHECK(request->players[0].value().name == std::vector<std::uint8_t>{'P', 'i', 'o'});
    CHECK(request->teams[2].value().alliance == 1);
    CHECK(std::get<std::vector<std::uint8_t>>(request->teams[2].value().name) == std::vector<std::uint8_t>{'T'});
    CHECK(std::get<std::array<std::uint8_t, 17>>(request->teams[0].value().worm_names[7])[0] == 'W');
    CHECK(request->alliances.mode == 2);
    CHECK(request->alliances.lead == 1);
    REQUIRE(request->alliances.entries.size() == 2);
    CHECK_FALSE(request->alliances.entries[0].stocked_weapons.has_value());
    CHECK(request->alliances.entries[1].stocked_weapons.has_value());
    CHECK(request->alliances.worm_select == wh::sim::WormSelect::CHOSEN);
}

TEST_CASE("a built-in scheme brings its resource, and no stamp is build -1", "[replay request]") {
    wagame::Header header = small_header();
    header.build_stamp.reset();
    auto& match = std::get<wagame::MatchSetup>(header.setup);
    match.scheme.builtin = std::int8_t{5};
    match.local_slot.reset();
    match.alliances = {};
    const auto request =
        wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes());
    REQUIRE(request.has_value());
    CHECK(request->build == -1);
    CHECK(request->builtin_scheme == 5);
    CHECK(std::ranges::equal(request->builtin_resource, wh::assets::test::made_builtin_schemes().file(5)));
    // Below header format 9 the slot is -1 with players.
    CHECK(request->local_slot == 0xFF);
    CHECK(request->alliances.entries.empty());

    match.players[0].reset();
    CHECK(wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes())
              ->local_slot == 0);
}

TEST_CASE("a mission and a header below format 3 stop the request", "[replay request]") {
    wagame::Header mission = small_header();
    mission.setup = wagame::MissionSetup{};
    CHECK(wh::match_setup::request_from_header(mission, HostSwitches{}, wh::assets::test::made_builtin_schemes())
              .error()
              .blocker == SetupBlocker::MISSION);

    wagame::Header old = small_header();
    old.prefix.format_version = 2;
    CHECK(wh::match_setup::request_from_header(old, HostSwitches{}, wh::assets::test::made_builtin_schemes())
              .error()
              .blocker == SetupBlocker::BUILTIN_BEFORE_FORMAT_3);
}

TEST_CASE("a recording of WORMHEAD's own brings the match's rules with it", "[replay request]") {
    const auto& builtins = wh::assets::test::made_builtin_schemes();
    const auto block_of = [](const wh::assets::WormheadRules& rules) {
        return wh::assets::write_wormhead_rules(rules).value();
    };
    const std::vector<std::uint8_t> rules = block_of({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                      .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE});
    wagame::Header header = small_header();
    for (const bool online : {true, false}) {
        CAPTURE(online);
        const wagame::WormheadPart part{
            .logic_version = wh::sim::WORMHEAD_LOGIC_VERSION, .online = online, .rules = rules};
        header.wormhead = part;
        const auto request = wh::match_setup::request_from_header(header, HostSwitches{}, builtins);
        REQUIRE(request.has_value());
        CHECK(request->wormhead_rules == wh::match_setup::wormhead_rules_for_match(rules).value());
        CHECK(request->container_format == wagame::NEWEST_FORMAT);
        CHECK(request->host.recorded_over_network == online);
        CHECK_FALSE(request->host.network);

        // Its header is written again with the same part.
        CHECK(wh::match_setup::header_from_request(request.value(), 20).wormhead == part);
    }

    // The other files say neither.
    header.wormhead.reset();
    auto plain = wh::match_setup::request_from_header(header, HostSwitches{}, builtins);
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->wormhead_rules.has_value());
    CHECK_FALSE(plain->host.recorded_over_network.has_value());
    CHECK_FALSE(wh::match_setup::header_from_request(plain.value(), 20).wormhead.has_value());

    // A match being played writes whether it is over a network.
    plain->wormhead_rules = wh::match_setup::wormhead_rules_for_match(rules).value();
    CHECK_FALSE(wh::match_setup::header_from_request(plain.value(), 20).wormhead.value().online);
    plain->host.network = true;
    CHECK(wh::match_setup::header_from_request(plain.value(), 20).wormhead.value().online);
}

TEST_CASE("a recording of WORMHEAD's own that this build can't play as it was is refused", "[replay request]") {
    const auto block_of = [](const wh::assets::WormheadRules& rules) {
        return wh::assets::write_wormhead_rules(rules).value();
    };
    const auto blocker = [](std::int32_t logic_version, const std::vector<std::uint8_t>& rules) {
        wagame::Header header = small_header();
        header.wormhead = wagame::WormheadPart{.logic_version = logic_version, .online = true, .rules = rules};
        const auto refused =
            wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes());
        REQUIRE_FALSE(refused.has_value());
        return refused.error().blocker;
    };
    constexpr std::int32_t OWN = wh::sim::WORMHEAD_LOGIC_VERSION;
    const std::vector<std::uint8_t> simultaneous = block_of({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});

    // From a later version of WORMHEAD: its logic version, its rules block, or a
    // rule in the block.
    CHECK(blocker(OWN + 1, simultaneous) == SetupBlocker::NEWER_RULES);
    CHECK(blocker(OWN, {static_cast<std::uint8_t>(wh::assets::WORMHEAD_RULES_VERSION + 1)}) ==
          SetupBlocker::NEWER_RULES);
    CHECK(blocker(OWN, {wh::assets::WORMHEAD_RULES_VERSION, 200, 0}) == SetupBlocker::NEWER_RULES);
    CHECK(blocker(OWN, block_of({.ghost_worms = true})) == SetupBlocker::UNPLAYABLE_RULES);

    // Damaged, or not what WORMHEAD writes: rules that change nothing are WA's.
    CHECK(blocker(OWN - 1, simultaneous) == SetupBlocker::UNREADABLE_RULES);
    CHECK(blocker(OWN, {wh::assets::WORMHEAD_RULES_VERSION, 1}) == SetupBlocker::UNREADABLE_RULES);
    CHECK(blocker(OWN, block_of({})) == SetupBlocker::UNREADABLE_RULES);
    CHECK(blocker(OWN, {}) == SetupBlocker::UNREADABLE_RULES);
}

TEST_CASE("a computer team stops the request", "[replay request]") {
    wagame::Header header = small_header();
    wagame::TeamSlot computer{};
    computer.player = -1;
    header.teams[0] = computer;
    CHECK(wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes())
              .error()
              .blocker == SetupBlocker::COMPUTER_TEAM);
}

namespace {

struct Rewritten {
    std::size_t files = 0;  // headers WA.exe wrote as it writes them now
    std::size_t alike = 0;  // of those, written again byte for byte
    std::vector<std::string> different;
};

// Every header WA.exe 3.8.1 wrote in `folder` (container and header format 20,
// one time record, kind 1, build 0x47C) and no file's mission or computer team
// stops: the request it gives, written again.
Rewritten rewrite_headers(const std::filesystem::path& folder) {
    Rewritten rewritten;

    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".WAgame") {
            continue;
        }

        const auto bytes = file_bytes(entry.path());
        const auto file = wagame::parse(bytes);
        if (!file || file->container_format != wagame::NEWEST_FORMAT) {
            continue;
        }

        const auto header = wagame::parse_header(*file);
        if (!header || header->prefix.format_version != wagame::NEWEST_FORMAT || header->prefix.times.size() != 1 ||
            !header->build_stamp || header->build_stamp->key != wh::match_setup::BUILD_STAMP_3_8_1.key) {
            continue;
        }

        const auto request = wh::match_setup::request_from_header(header.value(), HostSwitches{},
                                                                  wh::testing::installed_builtin_schemes());
        if (!request) {
            continue;
        }

        ++rewritten.files;
        const auto written = wagame::write_header(wh::match_setup::header_from_request(
            request.value(), header->prefix.times.front().time, header->build_stamp.value()));
        if (written && written.value() == file->header) {
            ++rewritten.alike;
        } else {
            rewritten.different.push_back(entry.path().filename().string());
        }
    }

    return rewritten;
}

}  // namespace

TEST_CASE("a request's header is the one WA.exe wrote for it", "[replay request]") {
    const Rewritten tracked = rewrite_headers(WH_PROTOCOL_DATASET_DIR);
    INFO(std::format("{}", tracked.different));
    CHECK(tracked.files == 4);
    CHECK(tracked.alike == tracked.files);
    const Rewritten dataset = rewrite_headers(wh::testing::replays());
    INFO(std::format("{} of {}: {}", dataset.alike, dataset.files, dataset.different));
    CHECK(dataset.files == 52);
    CHECK(dataset.alike == dataset.files);
}

TEST_CASE("the header of a live request is format 20 with its creation time and 3.8.1's stamp", "[replay request]") {
    wh::sim::setup::MatchRequest request;
    request.logic_version = 500;
    request.scheme = wh::assets::test::made_builtin_schemes().load(2).bytes;
    request.builtin_scheme = 2;
    wh::sim::setup::TeamChoice team;
    team.name = std::vector<std::uint8_t>{'A'};
    team.worm_names.fill(std::vector<std::uint8_t>{'W'});
    request.teams[0] = team;
    const wagame::Header header = wh::match_setup::header_from_request(request, 1234);
    CHECK(header.container_format == 20);
    CHECK(header.prefix.format_version == 20);
    CHECK(header.prefix.times == std::vector<wagame::TimeRecord>{{.time = 1234}});
    CHECK_FALSE(header.prefix.recorded_online);
    CHECK(header.build_stamp == wh::match_setup::BUILD_STAMP_3_8_1);
    const auto& match = std::get<wagame::MatchSetup>(header.setup);
    CHECK(match.scheme.version == wagame::SchemeVersion::V1);
    CHECK(match.scheme.data.size() == 0xD8);
    CHECK_FALSE(match.alliances.order.has_value());
    const auto written = wagame::write_header(header);
    REQUIRE(written.has_value());
    const auto again = wagame::parse_header(written.value(), 20);
    REQUIRE(again.has_value());
    CHECK(again.value() == header);
}

TEST_CASE("a live request's header keeps its scheme's super weapons, and its teams' banks from the data folder",
          "[replay request]") {
    wh::sim::setup::MatchRequest request;
    request.logic_version = 500;
    request.scheme = wh::assets::test::made_builtin_schemes().load(2).bytes;
    request.builtin_scheme = 2;
    // A super weapon with ammunition makes the scheme V2.
    request.scheme.at(wh::assets::SCHEME_SUPER_WEAPONS_OFFSET) = 1;
    wh::sim::setup::TeamChoice team;
    team.name = std::vector<std::uint8_t>{'A'};
    team.worm_names.fill(std::vector<std::uint8_t>{'W'});
    team.speech_from_data_root = true;
    request.teams[0] = team;
    const wagame::Header header = wh::match_setup::header_from_request(request, 1234);
    const auto& match = std::get<wagame::MatchSetup>(header.setup);
    CHECK(match.scheme.version == wagame::SchemeVersion::V2);
    CHECK(match.scheme.data.size() == wh::assets::SCHEME_EXTENDED_OFFSET);
    REQUIRE(header.teams[0].has_value());
    CHECK(header.teams[0].value().speech_from_data_root == 1);
}

TEST_CASE("a stockpiling request's alliances carry their stocked rows into its header", "[replay request]") {
    wagame::Header header = small_header();
    // An alliance whose row is marked but holds no weapons has none.
    std::get<wagame::MatchSetup>(header.setup).alliances.order.value().alliances[0].stock =
        wagame::StockedWeapons{.marker = 0, .weapons = {}};
    const auto request =
        wh::match_setup::request_from_header(header, HostSwitches{}, wh::assets::test::made_builtin_schemes());
    REQUIRE(request.has_value());
    const auto& entries = request.value().alliances.entries;
    REQUIRE(entries.size() == 2);
    CHECK_FALSE(entries[0].stocked_weapons.has_value());
    REQUIRE(entries[1].stocked_weapons.has_value());
    // Scheme byte 8 is set: the match is stockpiling.
    REQUIRE(request.value().scheme[8] != 0);
    const wagame::Header built = wh::match_setup::header_from_request(request.value(), 20);
    const auto& order = std::get<wagame::MatchSetup>(built.setup).alliances.order;
    REQUIRE(order.has_value());
    REQUIRE(order.value().alliances.size() == 2);
    CHECK(order.value().alliances[0].stock == wagame::StockedWeapons{.marker = 0, .weapons = {}});
    CHECK(order.value().alliances[1].stock ==
          wagame::StockedWeapons{.marker = 1, .weapons = entries[1].stocked_weapons});
    // Without stockpiling the rows stay out.
    wh::sim::setup::MatchRequest plain = request.value();
    plain.scheme[8] = 0;
    const wagame::Header unstocked = wh::match_setup::header_from_request(plain, 20);
    CHECK_FALSE(std::get<wagame::MatchSetup>(unstocked.setup).alliances.order.value().alliances[1].stock.has_value());
}
