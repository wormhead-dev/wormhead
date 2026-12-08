// SPDX-License-Identifier: GPL-3.0-or-later
// The worker's own stores (setup/worker_stores.hh) and the match's teams and scheme setup
// with its version records (setup/team_selection.hh). Both were
// checked against WA.exe's on every replay and on fuzzed headers.
#include <wh/sim/setup/team_selection.hh>
#include <wh/sim/setup/worker_stores.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

std::vector<std::uint8_t> bytes(std::initializer_list<int> values) {
    std::vector<std::uint8_t> out;

    for (const int value : values) {
        out.push_back(static_cast<std::uint8_t>(value));
    }

    return out;
}

// An entry record (0x697EE15E) as the client writes one: the tag, then the
// entries with each zero byte replaced by the distance to the next, the
// first distance at 4 and the last pointing at the end.
std::vector<std::uint8_t> encode(std::initializer_list<int> entries) {
    std::vector<std::uint8_t> out{0x5E, 0xE1, 0x7E, 0x69, 0};

    for (const int value : entries) {
        out.push_back(static_cast<std::uint8_t>(value));
    }

    std::size_t at = 4;

    for (std::size_t position = 5; position <= out.size(); ++position) {
        if (position == out.size() || out[position] == 0) {
            out[at] = static_cast<std::uint8_t>(position - at);
            at = position;
        }
    }

    return out;
}

// A record as given: the tag and the bytes after it.
std::vector<std::uint8_t> raw_record(std::initializer_list<int> after_tag) {
    std::vector<std::uint8_t> out{0x5E, 0xE1, 0x7E, 0x69};

    for (const int value : after_tag) {
        out.push_back(static_cast<std::uint8_t>(value));
    }

    return out;
}

TeamChoice team(std::int8_t player, std::int8_t alliance, TeamChoice::Name name) {
    TeamChoice choice;
    choice.player = player;
    choice.alliance = alliance;
    choice.name = std::move(name);
    choice.worm_names.fill(std::vector<std::uint8_t>{'w'});
    return choice;
}

PlayerChoice player(std::vector<std::uint8_t> name, std::vector<std::uint8_t> info = {}) {
    PlayerChoice choice;
    choice.name = std::move(name);
    choice.info = std::move(info);
    return choice;
}

}  // namespace

TEST_CASE("the worker stores its prefix fields and the map descriptor by kind", "[setup][pre-match]") {
    MatchRequest request;
    request.logic_version = 500;
    request.container_format = 20;
    request.header_format = 20;
    request.build = 0x47C;
    request.recorded_online = true;
    request.peers = 2;
    request.scheme[3] = 9;
    request.rolling_seed = 77;
    request.map = {.descriptor_kind = static_cast<wh::sim::MapKind>(12), .seed = 5, .number = 3, .name = {'a'}};
    auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
    CHECK(match->settings.map_descriptor_kind == static_cast<wh::sim::MapKind>(12));
    CHECK(match->settings.map_seed == 0);  // a theme file keeps only its kind
    CHECK(match->settings.plays_recording == 1);
    CHECK(match->settings.recorded_online == 1);
    CHECK(match->settings.recorded_online_copy == 1);
    CHECK(match->settings.peers == 2);
    CHECK(match->settings.build == 0x47C);
    CHECK(match->settings.logic_version == 500);
    CHECK(match->settings.win_condition == WinCondition::LAST_ALLIANCE);
    CHECK(match->scheme[3] == 9);
    CHECK(match->rolling_seed == 77);

    request.map = {.descriptor_kind = wh::sim::MapKind::SEEDED, .seed = 5, .number = 0x01020304, .name = {'a', 'b'}};
    *match = begin_pre_match(request);
    CHECK(match->settings.map_seed == 5);
    CHECK(match->settings.map_name[0] == 0);
    request.map.descriptor_kind = wh::sim::MapKind::NUMBER_3;
    *match = begin_pre_match(request);
    CHECK(match->settings.map_name[0] == 4);
    CHECK(match->settings.map_name[3] == 1);
    request.map.descriptor_kind = wh::sim::MapKind::NUMBER_4;
    *match = begin_pre_match(request);
    CHECK(match->settings.map_name[1] == 3);
    request.map.descriptor_kind = wh::sim::MapKind::NAMED;
    request.map.name.assign(40, 'x');  // at most 32 and the terminator
    *match = begin_pre_match(request);
    CHECK(match->settings.map_name[31] == 'x');
    CHECK(match->settings.map_name[32] == 0);
    request.plays_recording = false;
    request.recorded_online = false;
    *match = begin_pre_match(request);
    CHECK(match->settings.plays_recording == 0);
    CHECK(match->settings.recorded_online == 0);
}

TEST_CASE("a version record's short form is a build byte; other tags are no record", "[setup][pre-match]") {
    const auto short_form = parse_version_record(bytes({0x6B, 0xF8, 0x96, 0x40, 57}));
    REQUIRE(short_form.has_value());
    CHECK(short_form.value().build == 57);
    CHECK(short_form.value().version == std::numeric_limits<std::int32_t>::min());
    CHECK(parse_version_record(bytes({1, 2, 3, 4, 5})) == VersionRecord{});
}

TEST_CASE("a version record's entries fill their fields by tag and size", "[setup][pre-match]") {
    const auto first = parse_version_record(encode({
        4, 3, 0x90, 0x01, 0,    0,                                  // version 400
        4, 4, 0xA6, 0x99, 0x58, 0xD2,                            // flags 1
        2, 0, 0xFE, 0xFF,                                        // build -2
        1, 2, 3,                                                 // message set 3
        2, 1, 7,    1,    8,    5,    0x31, 0x18, 0x02, 0x14, 0xE9, 0x51, 0xE6, 0x59,  // scheme id 1, 2
        2, 2, 9,    0,                                              // a set of 9: none
        1, 7, 9,                                                 // an unknown tag
    }));
    REQUIRE(first.has_value());
    CHECK(first.value().version == 400);
    CHECK(first.value().flags == 1);
    CHECK(first.value().build == -2);
    CHECK(first.value().message_set == 3);
    CHECK(first.value().tag_1 == 0x0107);
    CHECK(first.value().scheme_id == std::array<std::uint32_t, 2>{1, 2});
    CHECK(first.value().standard_layout);

    const auto second = parse_version_record(encode({
        2, 3, 0xFB, 0xFF,              // version -5
        4, 0, 0x22, 0x22, 0x22, 0x22,  // build 0x22222222
        2, 2, 4,    0,                    // message set 4
        1, 2, 9,                       // a set of 9: none
        1, 0, 9,    1,    1,    9,    1, 3, 9,     // sizes tags 0, 1 and 3 do not read
        1, 4, 9,                       // nor tag 4
        4, 5, 0x6A, 0x98, 0xE3, 0x15,  // scheme id 1 of four bytes
        3, 5, 9,    9,    9,                 // nor tag 5 of three
        4, 2, 1,    1,    1,    1,              // nor tag 2 of four
    }));
    REQUIRE(second.has_value());
    CHECK(second.value().version == -5);
    CHECK(second.value().build == 0x22222222);
    CHECK(second.value().message_set == 4);
    CHECK(second.value().scheme_id == std::array<std::uint32_t, 2>{1, 0});
    CHECK_FALSE(second.value().standard_layout);
}

TEST_CASE("a version record whose chain or entries miss its end reads as none", "[setup][pre-match]") {
    CHECK(parse_version_record(raw_record({9, 1, 1, 1})) == VersionRecord{});  // the chain jumps past the end
    CHECK(parse_version_record(raw_record({3, 5, 1})) == VersionRecord{});     // the entries do
    CHECK(parse_version_record(raw_record({})) == VersionRecord{});            // too short for an entry
}

TEST_CASE("a version record WA.exe walks forever stops the setup", "[setup][pre-match]") {
    // The chain comes back to the delimiter it zeroed (4 -> 6 -> 4).
    CHECK_FALSE(parse_version_record(raw_record({2, 1, 0xFE, 1})).has_value());
    // The chain ends; an entry of length -2 walks in place.
    CHECK_FALSE(parse_version_record(raw_record({3, 0xFE, 1})).has_value());

    MatchRequest request;
    request.players[0] = player({'p'}, raw_record({2, 1, 0xFE, 1}));
    request.teams[0] = team(0, 0, std::vector<std::uint8_t>{'t'});
    auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
    const auto built = build_teams_and_scheme(request, *match);
    REQUIRE_FALSE(built.has_value());
    CHECK(built.error().blocker == SetupBlocker::UNPORTED);
}

TEST_CASE("a team's alliance, player or worms past WA.exe's tables stop the setup", "[setup][pre-match]") {
    struct Numbers {
        std::int8_t player = 0;
        std::int8_t alliance = 0;
        std::int8_t worms = 1;
    };

    for (const Numbers numbers : {Numbers{.alliance = -1}, Numbers{.alliance = 6}, Numbers{.player = 13},
                                  Numbers{.worms = -1}, Numbers{.worms = 9}}) {
        MatchRequest request;
        request.teams[0] = team(numbers.player, numbers.alliance, std::vector<std::uint8_t>{'t'});
        request.teams[0].value().worm_count = numbers.worms;
        auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
        const auto built = build_teams_and_scheme(request, *match);
        REQUIRE_FALSE(built.has_value());
        CHECK(built.error().blocker == SetupBlocker::UNPORTED);
    }
}

TEST_CASE("the match's teams and scheme setup fills the participants and the roster", "[setup][pre-match]") {
    MatchRequest request;
    request.logic_version = 500;
    request.local_slot = 2;
    request.scheme[0x15] = 100;  // energy
    request.scheme[0x06] = 1;    // artillery
    request.players[1] = player({'a', 0, 'b'});
    request.players[2] = player({'l', 'o', 'c'}, bytes({0x6B, 0xF8, 0x96, 0x40, 29}));
    request.players[2].value().flames = -3;
    request.teams[0] = team(2, 4, std::vector<std::uint8_t>{'r', 'e', 'd'});
    request.teams[0].value().handicap = -2;
    request.teams[0].value().gravestone = 3;
    request.teams[0].value().worm_count = 4;
    request.teams[0].value().passive = 1;
    request.teams[0].value().flag_palette[4] = 0x11;
    request.teams[0].value().grave_pixels[0] = 0x22;
    request.teams[2] = team(-1, 1, std::vector<std::uint8_t>{'c'});
    request.teams[3] = team(1, 4, std::vector<std::uint8_t>{'b'});
    request.host.from_wormnet = true;
    auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
    REQUIRE(build_teams_and_scheme(request, *match).has_value());
    const SettingsBlock& settings = match->settings;
    CHECK(settings.participant_count == 2);
    CHECK(settings.team_count == 3);
    CHECK(settings.alliance_count == 2);
    CHECK(settings.local_player == 1);
    CHECK(settings.local_participant == 1);
    CHECK(settings.participant_slots[0] == 1);
    CHECK(settings.participant_slots[1] == 2);
    // strncpy stops at the first NUL.
    CHECK(settings.participants[0].name[0] == 'a');
    CHECK(settings.participants[0].name[2] == 0);
    CHECK(settings.participants[0].engine_version == 500);  // no version and a negative build: the logic version
    CHECK(settings.participants[1].build == 29);
    CHECK(settings.participants[1].engine_version == 44);
    CHECK(settings.standard_participants == 1);  // the first record is the empty one

    const RosterRecord& red = settings.roster[0];
    CHECK(red.player == 1);
    CHECK(red.alliance == 0);
    CHECK(red.speech_bank == 4);
    CHECK(red.passive == 1);
    CHECK(red.worm_count == 4);
    CHECK(red.grave == 4);               // the gravestone + 1
    CHECK(red.flag_palette[3] == 0x11);  // the flag palette as RGB
    CHECK(red.grave_pixels[0] == 0x22);
    CHECK(red.flames == -3);  // the owner's flames, sign-extended
    CHECK(red.worms[0].health == 50);  // 100 + 25 * 100 * -2 / 100
    CHECK(red.worms[7].artillery == 1);
    CHECK(settings.roster[1].player == -1);
    CHECK(settings.roster[1].alliance == 1);
    CHECK(settings.roster[1].flames == 0);  // no owner
    CHECK(settings.roster[2].alliance == 0);
    CHECK(settings.roster[2].flames == 0);  // the owner's flames is 0
    CHECK(settings.roster_selectors[1] == 2);  // the selector of roster 1
}

TEST_CASE("names are 17 raw bytes below logic 10; no player is participant 0", "[setup][pre-match]") {
    MatchRequest request;
    request.logic_version = 9;
    std::array<std::uint8_t, 17> raw{};
    raw.fill('x');
    request.teams[0] = team(3, 0, raw);
    request.teams[1] = team(3, 0, raw);
    request.teams[1].value().player = 4;  // a player who is not in the match
    request.players[3] = player({'p', 'q'});
    request.host.from_wormnet = true;
    auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
    REQUIRE(build_teams_and_scheme(request, *match).has_value());
    CHECK(match->settings.roster[0].name[16] == 'x');
    CHECK(match->settings.roster[0].player == 0);
    CHECK(match->settings.roster[1].player == 0);  // an absent slot maps to participant 0
    CHECK(match->settings.participants[0].name[1] == 'q');
    CHECK(match->settings.local_player == -1);

    MatchRequest empty;
    empty.teams[0] = team(-100, 0, raw);
    *match = begin_pre_match(empty);
    REQUIRE(build_teams_and_scheme(empty, *match).has_value());
    CHECK(match->settings.local_player == 0);
    CHECK(match->settings.local_participant == 0);
}

TEST_CASE("the first participant's record decides the standard flag; later ones can clear it", "[setup][pre-match]") {
    const auto flag_for = [](const std::vector<std::vector<std::uint8_t>>& infos) {
        MatchRequest request;
        request.logic_version = 500;

        for (std::size_t slot = 0; slot < infos.size(); ++slot) {
            request.players[slot] = player({'p'}, infos[slot]);
        }

        auto const match = std::make_unique<PreMatch>(begin_pre_match(request));
        REQUIRE(build_teams_and_scheme(request, *match).has_value());
        return match->settings.standard_participants;
    };
    CHECK(flag_for({encode({})}) == 1);                                         // build -1, set -1, nothing else
    CHECK(flag_for({encode({2, 1, 1, 0})}) == 0);                               // a word at +0x10
    CHECK(flag_for({encode({1, 2, 3})}) == 0);                                  // a message set
    CHECK(flag_for({encode({2, 0, 29, 0, 1, 2, 1, 2, 1, 1, 0})}) == 1);        // build 29, set 1, a word
    CHECK(flag_for({encode({2, 0, 29, 0, 1, 2, 1})}) == 0);                    // no word
    CHECK(flag_for({encode({2, 0, 29, 0, 1, 2, 2, 2, 1, 1, 0})}) == 0);        // set 2
    CHECK(flag_for({encode({2, 0, 30, 0, 1, 2, 1, 2, 1, 1, 0})}) == 0);        // build 30
    CHECK(flag_for({encode({4, 5, 0x6A, 0x98, 0xE3, 0x15})}) == 0);            // a scheme id
    const auto standard_layout = encode({4, 3, 1, 1, 1, 1, 4, 4, 1, 1, 1, 1});
    CHECK(flag_for({encode({}), standard_layout}) == 0);
    CHECK(flag_for({encode({}), encode({})}) == 1);
    // A version entry first but no flags entry after it: not the standard layout.
    CHECK(flag_for({encode({}), encode({4, 3, 1, 1, 1, 1, 4, 0, 1, 1, 1, 1})}) == 1);
}
