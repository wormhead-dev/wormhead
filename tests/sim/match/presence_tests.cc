// SPDX-License-Identifier: GPL-3.0-or-later
// The players of a played recording (match/presence.cc): their presence at
// the start, commands 6, 13, 43, 109 and 119 and the host election.
#include <match/presence.hh>

#include <wh/sim/match.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::sim::testing::noted;

namespace {

constexpr std::string_view OUTSIDE_THIRTEEN = "a recording's player outside the engine's thirteen";

// Three teams of players 0, 1 and 2 in a played recording of three players,
// at logic version 400, container and header format 20; `host` the
// participant this machine is.
TestMatch recording(std::int8_t host = -1) {
    TestMatch match({1, 1, 1});
    Settings& settings = match.state.settings;
    settings.plays_recording = true;
    settings.logic_version = 400;
    settings.container_format = 20;
    settings.header_format = 20;
    settings.participant_count = 3;
    settings.local_participant = host;
    reset_presence(match.state);
    return match;
}

const PlayerPresence& presence_of(const TestMatch& match) { return match.state.transient.presence; }

}  // namespace

// ---- the start ----

TEST_CASE("every player starts in the match; with a host the others cannot be elected", "[presence]") {
    const TestMatch match = recording(1);
    const PlayerPresence& presence = presence_of(match);
    CHECK(presence.in_match == std::array<std::uint8_t, 13>{1, 1, 1});
    CHECK(presence.host_marks == std::array<HostMark, 13>{HostMark::GONE, HostMark::HOSTS, HostMark::GONE});
    CHECK(presence.host == 1);
    CHECK(presence.left_reason == std::array<LeaveReason, 13>{});
}

TEST_CASE("without a host the players with a team may be elected, the others never", "[presence]") {
    TestMatch match = recording();
    match.state.settings.participant_count = 4;
    reset_presence(match.state);
    CHECK(presence_of(match).host_marks == std::array<HostMark, 13>{HostMark::CANDIDATE, HostMark::CANDIDATE,
                                                                    HostMark::CANDIDATE, HostMark::CANNOT_HOST});
    CHECK(presence_of(match).host == -1);
    // A team without a player is left out.
    match.state.settings.roster[1].player = -1;
    reset_presence(match.state);
    CHECK(presence_of(match).host_marks == std::array<HostMark, 13>{HostMark::CANDIDATE, HostMark::CANNOT_HOST,
                                                                    HostMark::CANDIDATE, HostMark::CANNOT_HOST});
    // A team's player past the engine's arrays is reported.
    match.state.settings.roster[2].player = 13;
    reset_presence(match.state);
    CHECK(noted(match.state, OUTSIDE_THIRTEEN));
    // As is a host past them.
    TestMatch far = recording();
    far.state.settings.local_participant = 13;
    reset_presence(far.state);
    CHECK(noted(far.state, OUTSIDE_THIRTEEN));
}

// ---- command 6 ----

TEST_CASE("command 6 notes a player's leaving", "[presence]") {
    TestMatch match = recording();
    note_leaving(match.state, 2);
    note_leaving(match.state, -1);
    CHECK(presence_of(match).leave_noted == std::array<std::uint8_t, 13>{0, 0, 1});
    note_leaving(match.state, 13);
    CHECK(noted(match.state, OUTSIDE_THIRTEEN));
}

// ---- a player leaves ----

TEST_CASE("a player leaving keeps its first reason over a later 1 or 2", "[presence]") {
    TestMatch match = recording(0);
    player_leaves(match.state, 1, LeaveReason::REASON_3);
    player_leaves(match.state, 1, LeaveReason::LEFT);
    player_leaves(match.state, 1, LeaveReason::REASON_2);
    CHECK(presence_of(match).left_reason[1] == LeaveReason::REASON_3);
    player_leaves(match.state, 1, LeaveReason::OUT_OF_STEP);
    CHECK(presence_of(match).left_reason[1] == LeaveReason::OUT_OF_STEP);
    // Reasons 0 and 9, and players past the arrays, change nothing.
    player_leaves(match.state, 2, LeaveReason::NONE);
    player_leaves(match.state, 2, LeaveReason::REASON_9);
    player_leaves(match.state, 13, LeaveReason::LEFT);
    player_leaves(match.state, -1, LeaveReason::LEFT);
    CHECK(presence_of(match).left_reason[2] == LeaveReason::NONE);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("leaving for 1, 7, 8, 11 or 12 takes a player out; 2, 3 and 6 do not", "[presence]") {
    for (const LeaveReason reason :
         {LeaveReason::LEFT, LeaveReason::REASON_7, LeaveReason::REASON_8, LeaveReason::REASON_11,
          LeaveReason::REASON_12, LeaveReason::REASON_2, LeaveReason::REASON_3, LeaveReason::OUT_OF_STEP}) {
        CAPTURE(std::to_underlying(reason));
        TestMatch match = recording(0);
        player_leaves(match.state, 2, reason);
        const bool out =
            reason != LeaveReason::REASON_2 && reason != LeaveReason::REASON_3 && reason != LeaveReason::OUT_OF_STEP;
        CHECK((presence_of(match).in_match[2] == 0) == out);
    }
}

TEST_CASE("leaving for any reason from 1 to 12 but 6 and 10 disconnects a player", "[presence]") {
    for (std::int32_t reason = 0; reason <= 13; ++reason) {
        CAPTURE(reason);
        TestMatch match = recording(0);
        CHECK(presence_of(match).connected == std::array<std::uint8_t, 13>{1, 1, 1});
        // Every value, 13 one without a name.
        player_leaves(match.state, 2, static_cast<LeaveReason>(reason));
        const bool gone = reason >= 1 && reason <= 12 && reason != 6 && reason != 9 && reason != 10;
        CHECK((presence_of(match).connected[2] == 0) == gone);
    }

    // Also when a later recording keeps the player in the match.
    TestMatch kept = recording(1);
    player_leaves(kept.state, 2, LeaveReason::REASON_4);
    CHECK(presence_of(kept).in_match[2] == 1);
    CHECK(presence_of(kept).connected[2] == 0);
}

TEST_CASE("leaving for 4 or 5 keeps a player in a later recording while another than the first hosts", "[presence]") {
    struct Case {
        bool plays_recording;
        std::uint32_t header_format;
        std::int32_t player;
        std::int8_t host;
        bool out;
    };

    for (const Case test : {Case{true, 18, 2, 1, false}, Case{true, 17, 2, 1, true}, Case{false, 18, 2, 1, true},
                            Case{true, 18, 0, 1, true}, Case{true, 18, 2, 0, true}, Case{true, 18, 2, -1, false}}) {
        CAPTURE(test.plays_recording, test.header_format, test.player, test.host);

        for (const LeaveReason reason : {LeaveReason::REASON_4, LeaveReason::REASON_5}) {
            TestMatch match = recording(test.host);
            match.state.settings.plays_recording = test.plays_recording;
            match.state.settings.header_format = test.header_format;
            player_leaves(match.state, test.player, reason);
            CHECK((presence_of(match).in_match[static_cast<std::size_t>(test.player)] == 0) == test.out);
        }
    }
}

TEST_CASE("the first player leaving takes every other out, the host aside", "[presence]") {
    TestMatch match = recording(2);
    player_leaves(match.state, 0, LeaveReason::LEFT);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{0, 0, 1});
    TestMatch hostless = recording();
    hostless.state.transient.presence.host_marks = {HostMark::GONE, HostMark::GONE, HostMark::GONE};
    player_leaves(hostless.state, 0, LeaveReason::LEFT);
    CHECK(presence_of(hostless).in_match == std::array<std::uint8_t, 13>{});
}

// ---- the election ----

TEST_CASE("the one candidate left is elected the host, unless some players can never host", "[presence]") {
    TestMatch match = recording();
    // Players 0 and 1 have worms in play.
    match.state.data.teams.teams[0].active_worm = 1;
    match.state.data.teams.teams[1].active_worm = 1;
    player_leaves(match.state, 0, LeaveReason::REASON_2);
    CHECK(presence_of(match).host == -1);
    player_leaves(match.state, 1, LeaveReason::REASON_2);
    const PlayerPresence& presence = presence_of(match);
    CHECK(presence.host_marks == std::array<HostMark, 13>{HostMark::GONE, HostMark::GONE, HostMark::ELECTED});
    CHECK(presence.host == 2);
    // The host's teams and the others' are counted again.
    CHECK(match.state.setup.local_player == 2);
    CHECK(match.state.transient.active_teams.with_player == 2);
    CHECK(match.state.transient.active_teams.local == 0);
    CHECK(match.state.transient.active_teams.remote == 2);

    // A player who can never host blocks the election.
    TestMatch blocked = recording();
    blocked.state.transient.presence.host_marks = {HostMark::CANDIDATE, HostMark::CANDIDATE, HostMark::CANNOT_HOST};
    player_leaves(blocked.state, 0, LeaveReason::REASON_2);
    CHECK(presence_of(blocked).host == -1);

    // So does the engine's first container format below logic version 3.
    for (const auto& [container, version, elected] :
         {std::tuple{1u, 2, false}, std::tuple{1u, 3, true}, std::tuple{2u, 2, true}}) {
        CAPTURE(container, version);
        TestMatch early = recording();
        early.state.settings.container_format = container;
        early.state.settings.logic_version = version;
        early.state.transient.presence.host_marks = {HostMark::CANDIDATE, HostMark::CANDIDATE, HostMark::GONE};
        player_leaves(early.state, 0, LeaveReason::REASON_2);
        CHECK((presence_of(early).host == 1) == elected);
    }
}

TEST_CASE("with no candidate left the one player who can never host hosts, or else the first", "[presence]") {
    TestMatch one = recording();
    one.state.transient.presence.host_marks = {HostMark::CANDIDATE, HostMark::GONE, HostMark::CANNOT_HOST};
    // A team of the host's has a worm in play.
    one.state.data.teams.teams[2].active_worm = 1;
    player_leaves(one.state, 0, LeaveReason::REASON_2);
    CHECK(presence_of(one).host == 2);
    CHECK(presence_of(one).host_marks[2] == HostMark::HOSTS);
    CHECK(one.state.transient.active_teams.local == 1);

    TestMatch none = recording();
    none.state.transient.presence.host_marks = {HostMark::GONE, HostMark::CANDIDATE, HostMark::GONE};
    player_leaves(none.state, 1, LeaveReason::REASON_2);
    CHECK(presence_of(none).host == 0);
    CHECK(presence_of(none).host_marks[0] == HostMark::HOSTS);

    // With two who can never host, no one is elected.
    TestMatch two = recording();
    two.state.transient.presence.host_marks = {HostMark::CANDIDATE, HostMark::CANNOT_HOST, HostMark::CANNOT_HOST};
    player_leaves(two.state, 0, LeaveReason::REASON_2);
    CHECK(presence_of(two).host == -1);

    // Without players the first hosts.
    TestMatch empty = recording();
    empty.state.settings.participant_count = 0;
    empty.state.transient.presence.host_marks = {HostMark::CANDIDATE};
    player_leaves(empty.state, 0, LeaveReason::REASON_2);
    CHECK(presence_of(empty).host == 0);
    // A team without a player is not counted.
    empty.state.data.teams.teams[0].active_worm = 1;
    empty.state.data.teams.teams[0].player = -1;
    empty.state.transient.presence.host_marks = {HostMark::CANDIDATE};
    player_leaves(empty.state, 0, LeaveReason::REASON_2);
    CHECK(empty.state.transient.active_teams.with_player == 0);
}

// ---- command 13 ----

TEST_CASE("before logic version 17 a player's report has it leave, its reason by the header format", "[presence]") {
    for (const auto& [header, reason] : {std::pair{20u, LeaveReason::REASON_12}, std::pair{10u, LeaveReason::REASON_12},
                                         std::pair{9u, LeaveReason::REASON_11}, std::pair{7u, LeaveReason::REASON_11},
                                         std::pair{6u, LeaveReason::OUT_OF_STEP}}) {
        CAPTURE(header);
        TestMatch match = recording(0);
        match.state.settings.logic_version = 16;
        match.state.settings.header_format = header;
        report_player(match.state, 1, static_cast<PeerReportCode>(3));  // any code, one without a name
        CHECK(presence_of(match).left_reason[1] == reason);
    }
}

TEST_CASE("a player's report from logic version 17 by its code", "[presence]") {
    struct Case {
        PeerReportCode code;
        std::uint32_t header;
        LeaveReason reason;
    };

    for (const Case test :
         {Case{PeerReportCode::CODE_MINUS_1, 7, LeaveReason::LEFT},
          Case{PeerReportCode::CODE_MINUS_1, 6, LeaveReason::NONE},
          Case{PeerReportCode::CODE_1, 6, LeaveReason::OUT_OF_STEP},
          Case{PeerReportCode::CODE_2, 7, LeaveReason::REASON_7}, Case{PeerReportCode::CODE_2, 6, LeaveReason::NONE},
          Case{PeerReportCode::CODE_4, 7, LeaveReason::REASON_8}, Case{PeerReportCode::CODE_4, 6, LeaveReason::NONE},
          Case{PeerReportCode::CODE_5, 20, LeaveReason::NONE},
          // A code without a name.
          Case{static_cast<PeerReportCode>(3), 20, LeaveReason::NONE}}) {
        CAPTURE(std::to_underlying(test.code), test.header);
        TestMatch match = recording(0);
        match.state.settings.header_format = test.header;
        report_player(match.state, 1, test.code);
        CHECK(presence_of(match).left_reason[1] == test.reason);
    }

    // Code 0 only for a participant of version 17.
    for (const std::int32_t version : {17, 18}) {
        TestMatch match = recording(0);
        match.state.settings.participant_versions[1] = version;
        report_player(match.state, 1, PeerReportCode::CODE_0);
        CHECK(presence_of(match).left_reason[1] == (version == 17 ? LeaveReason::OUT_OF_STEP : LeaveReason::NONE));
    }
}

TEST_CASE("a report about the host, no player or none of the recording's changes nothing", "[presence]") {
    for (const std::int32_t player : {0, -1, 3}) {
        CAPTURE(player);
        TestMatch match = recording(0);
        report_player(match.state, player, PeerReportCode::CODE_1);
        CHECK(presence_of(match).left_reason == std::array<LeaveReason, 13>{});
    }

    TestMatch empty = recording(0);
    empty.state.settings.participant_count = 0;
    report_player(empty.state, 1, PeerReportCode::CODE_1);
    CHECK(presence_of(empty).left_reason == std::array<LeaveReason, 13>{});
    // A participant past the thirteen records is reported.
    TestMatch many = recording(0);
    many.state.settings.participant_count = 20;
    report_player(many.state, 14, PeerReportCode::CODE_0);
    CHECK(noted(many.state, OUTSIDE_THIRTEEN));
}

// ---- command 43 ----

TEST_CASE("from container format 17 a team quitting leaves the players' presence as it is", "[presence]") {
    for (const bool playback : {true, false}) {
        CAPTURE(playback);
        TestMatch match = recording(0);
        match.state.settings.plays_recording = playback;
        match.state.settings.container_format = playback ? 17 : 0;
        team_quits(match.state, 3);
        team_quits(match.state, 4);
        team_quits(match.state, 0);
        CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
        CHECK(match.state.unported.parts.empty());
    }
}

namespace {

// A recording older than container format 17, its three teams in three
// alliances and alive, the host `host`.
TestMatch old_recording(std::int8_t host, std::int32_t container = 16) {
    TestMatch match = recording(host);
    Settings& settings = match.state.settings;
    settings.container_format = static_cast<std::uint32_t>(container);

    for (std::uint32_t team = 1; team <= 3; ++team) {
        settings.roster[team - 1].alliance = static_cast<std::int8_t>(team - 1);
        match.record(team, 1).health = 50;
    }

    return match;
}

}  // namespace

TEST_CASE("before container format 7 a team's quit says its player left, and nothing more", "[presence]") {
    TestMatch match = old_recording(0, 6);
    CHECK_FALSE(team_quits(match.state, 2));
    CHECK(presence_of(match).left_reason[1] == LeaveReason::REASON_11);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
}

TEST_CASE("before container format 17 a quitting team's player leaves, the host's and the gone ones aside",
          "[presence]") {
    // The host's own team changes nothing.
    TestMatch host = old_recording(1);
    CHECK_FALSE(team_quits(host.state, 2));
    CHECK(presence_of(host).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
    // Under the first player as host, another player leaves.
    TestMatch first = old_recording(0);
    CHECK_FALSE(team_quits(first.state, 2));
    CHECK(presence_of(first).left_reason[1] == LeaveReason::LEFT);
    CHECK(presence_of(first).in_match == std::array<std::uint8_t, 13>{1, 0, 1});

    // A player out of step (6) is taken out too; one gone another way is not.
    for (const auto& [reason, stays] :
         {std::pair{LeaveReason::OUT_OF_STEP, false}, std::pair{LeaveReason::REASON_7, true}}) {
        TestMatch gone = old_recording(0);
        gone.state.transient.presence.left_reason[2] = reason;
        team_quits(gone.state, 3);
        CHECK(presence_of(gone).left_reason[2] == reason);
        CHECK((presence_of(gone).in_match[2] == 1) == stays);
    }
}

TEST_CASE("under a host past the first, a team's quit waits when this machine has teams in play", "[presence]") {
    TestMatch match = old_recording(1);
    match.state.transient.active_teams.local = 1;
    CHECK(team_quits(match.state, 3));
    CHECK(presence_of(match).quit_queue_end == 3);
    CHECK(presence_of(match).quit_waiting == std::array<std::uint8_t, 6>{0, 0, 1});
    // Played from the queue it is weighed, not kept.
    CHECK_FALSE(team_quits(match.state, 3, true));
    // The step plays it before its next command, and the manager takes it.
    step(match.state, std::vector<Command>{{.id = MessageId::FRAME}});
    CHECK(presence_of(match).quit_queue_end == 0);
    CHECK(match.state.data.teams.teams[2].eliminated == 1u);
}

TEST_CASE("the last team to play quitting with two alliances standing makes the engine assume the host left",
          "[presence]") {
    TestMatch match = old_recording(1);
    match.state.transient.active_teams.last_team = 3;
    match.state.data.frame.frame = 40;
    CHECK_FALSE(team_quits(match.state, 3));
    const PlayerPresence& presence = presence_of(match);
    CHECK(presence.end_assumed == EndAssumption::ASSUMED);
    CHECK(presence.in_match_before == std::array<std::uint8_t, 13>{1, 1, 1});
    // Every player but the host is out.
    CHECK(presence.in_match == std::array<std::uint8_t, 13>{0, 1, 0});
    // A chat from another player does not fit: the presence comes back.
    const std::array<std::int32_t, 1> other{2};
    check_end_assumption(match.state, Command{.id = MessageId::CHAT, .payload = {other.begin(), other.end()}});
    CHECK(presence.end_assumed == EndAssumption::NONE);
    CHECK(presence.in_match == std::array<std::uint8_t, 13>{1, 1, 1});
    CHECK(presence.assumption_dropped_frame == 40);
    // Not again on the same frame.
    team_quits(match.state, 3);
    CHECK(presence.end_assumed == EndAssumption::NONE);
}

TEST_CASE("an assumed end is dropped by another team's quit, and given up when too few alliances stand", "[presence]") {
    // Another team than the last to play quits: the assumption no longer fits.
    TestMatch other = old_recording(1);
    other.state.transient.presence.end_assumed = EndAssumption::ASSUMED;
    other.state.transient.presence.in_match_before = {1, 1, 1};
    other.state.transient.presence.in_match = {1, 1, 0};
    team_quits(other.state, 3);
    CHECK(presence_of(other).end_assumed == EndAssumption::NONE);
    CHECK(presence_of(other).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
    // With one alliance standing besides the team's, it cannot be.
    TestMatch few = old_recording(1);
    few.record(1, 1).health = 0;
    few.state.transient.presence.end_assumed = EndAssumption::ASSUMED;
    few.state.transient.presence.left_reason[2] = LeaveReason::REASON_7;
    team_quits(few.state, 3);
    CHECK(presence_of(few).end_assumed == EndAssumption::RULED_OUT);
    // A quit played from the queue, or with the first player gone, is only
    // weighed.
    TestMatch gone = old_recording(1);
    gone.state.transient.presence.in_match[0] = 0;
    gone.state.transient.active_teams.local = 1;
    CHECK_FALSE(team_quits(gone.state, 3));
    CHECK(presence_of(gone).quit_queue_end == 0);
    // A team past the roster, or one whose player is outside the engine's
    // arrays, changes nothing.
    TestMatch outside = old_recording(1);
    CHECK_FALSE(team_quits(outside.state, 4));
    outside.state.settings.roster[2].player = 13;
    CHECK_FALSE(team_quits(outside.state, 3));
    CHECK(noted(outside.state, OUTSIDE_THIRTEEN));
}

TEST_CASE("while the end is assumed, each command that does not fit it drops the assumption", "[presence]") {
    struct Case {
        MessageId id;
        EndAssumption assumed;
        std::int32_t with_player;
        std::int32_t remote;
        std::int32_t word;
        bool drops;
    };

    for (const Case& test : {Case{MessageId::CONTROL_SPACER, EndAssumption::ASSUMED, 1, 1, 0, false},
                             Case{MessageId::MATCH_END, EndAssumption::ASSUMED, 1, 1, 0, false},
                             Case{MessageId::FRAME, EndAssumption::ASSUMED, 0, 1, 0, false},
                             Case{MessageId::FRAME, EndAssumption::ASSUMED, 1, 0, 0, true},
                             Case{MessageId::END_OF_INPUT, EndAssumption::RULED_OUT, 1, 0, 0, false},
                             Case{MessageId::END_OF_INPUT, EndAssumption::RULED_OUT, 1, 1, 0, true},
                             Case{MessageId::CHAT, EndAssumption::ASSUMED, 1, 1, 1, false},
                             Case{MessageId::CHAT, EndAssumption::ASSUMED, 1, 1, 0, true},
                             Case{MessageId::SELECT_WEAPON, EndAssumption::ASSUMED, 0, 0, 0, true},
                             Case{MessageId::SELECT_WEAPON, EndAssumption::NONE, 0, 0, 1, false}}) {
        CAPTURE(std::to_underlying(test.id), std::to_underlying(test.assumed), test.with_player, test.remote);
        TestMatch match = old_recording(1);
        PlayerPresence& presence = match.state.transient.presence;
        presence.end_assumed = test.assumed;
        presence.in_match_before = {1, 1, 1};
        presence.in_match = {0, 1, 0};
        match.state.transient.active_teams.with_player = test.with_player;
        match.state.transient.active_teams.remote = test.remote;
        const std::array<std::int32_t, 1> words{test.word};
        check_end_assumption(match.state, Command{.id = test.id, .payload = {words.begin(), words.end()}});
        CHECK((presence.in_match[0] == 1) == test.drops);
    }

    // A chat without words fits.
    TestMatch empty = old_recording(1);
    empty.state.transient.presence.end_assumed = EndAssumption::ASSUMED;
    check_end_assumption(empty.state, Command{.id = MessageId::CHAT});
    CHECK(presence_of(empty).end_assumed == EndAssumption::ASSUMED);
}

TEST_CASE("the queue takes the other players out when every team is the host's, out or waiting", "[presence]") {
    TestMatch match = old_recording(1);
    match.state.transient.presence.quit_waiting = {1, 0, 0};
    match.state.data.teams.teams[2].eliminated = 1;
    open_quit_queue(match.state);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{0, 1, 0});
    TestMatch waiting = old_recording(1);
    open_quit_queue(waiting.state);
    CHECK(presence_of(waiting).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
}

TEST_CASE("with one alliance left besides the quitting team the match's end cannot be assumed", "[presence]") {
    TestMatch match = old_recording(1);
    match.record(1, 1).health = 0;
    CHECK_FALSE(team_quits(match.state, 3));
    CHECK(presence_of(match).end_assumed == EndAssumption::RULED_OUT);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{0, 1, 0});
}

TEST_CASE("a team out, or a second team of an alliance, does not count as another alliance standing", "[presence]") {
    // Team 1 out of the match: one alliance stands besides team 3's.
    TestMatch out = old_recording(1);
    out.state.data.teams.teams[0].eliminated = 1;
    CHECK_FALSE(team_quits(out.state, 3));
    CHECK(presence_of(out).end_assumed == EndAssumption::RULED_OUT);
    // Teams 1 and 2 in one alliance: one alliance again.
    TestMatch allied = old_recording(1);
    allied.state.settings.roster[1].alliance = 0;
    CHECK_FALSE(team_quits(allied.state, 3));
    CHECK(presence_of(allied).end_assumed == EndAssumption::RULED_OUT);
}

TEST_CASE("under a host past the first, the first player's team quitting takes every player out but the host",
          "[presence]") {
    TestMatch match = old_recording(1);
    CHECK_FALSE(team_quits(match.state, 1));
    CHECK(presence_of(match).left_reason[0] == LeaveReason::LEFT);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{0, 1, 0});
}

TEST_CASE("with two alliances standing another team than the last to play quitting assumes nothing", "[presence]") {
    TestMatch match = old_recording(1);
    match.state.transient.active_teams.last_team = 1;
    CHECK_FALSE(team_quits(match.state, 3));
    CHECK(presence_of(match).end_assumed == EndAssumption::NONE);
    CHECK(presence_of(match).in_match == std::array<std::uint8_t, 13>{1, 1, 1});
}

TEST_CASE("a team's quit kept for later goes to the engine, and the step's next command plays it", "[presence]") {
    TestMatch match = old_recording(1);
    match.state.transient.active_teams.local = 1;
    // A key starts the step; the quit waits; the frame plays it.
    step(match.state, std::vector<Command>{{.id = MessageId::WALK_LEFT},
                                           {.id = MessageId::SURRENDER, .payload = {3}, .size = 4},
                                           {.id = MessageId::FRAME}});
    CHECK(presence_of(match).quit_queue_end == 0);
    CHECK(match.state.data.teams.teams[2].eliminated == 1u);
}

// ---- command 119 ----

TEST_CASE("a quitting player leaves; the step ends there when its team is in play and it is gone", "[presence]") {
    TestMatch match = old_recording(0);
    ActiveTeams& active = match.state.transient.active_teams;
    active.count = 1;
    active.last_player = 2;
    CHECK(player_quits(match.state, match.manager(), 2));
    CHECK(presence_of(match).left_reason[2] == LeaveReason::LEFT);
    CHECK(presence_of(match).in_match[2] == 0);
    // Another player's team in play: it leaves all the same.
    TestMatch other = old_recording(0);
    other.state.transient.active_teams.count = 1;
    other.state.transient.active_teams.last_player = 1;
    CHECK_FALSE(player_quits(other.state, other.manager(), 2));
    CHECK(presence_of(other).left_reason[2] == LeaveReason::LEFT);
    // From container format 17 the manager always takes it.
    TestMatch later = recording(0);
    later.state.transient.active_teams.count = 1;
    later.state.transient.active_teams.last_player = 2;
    CHECK_FALSE(player_quits(later.state, later.manager(), 2));
    CHECK(presence_of(later).left_reason[2] == LeaveReason::LEFT);
}

TEST_CASE("a quitting player's leaving ends no step live, and the first player's ends it under no host", "[presence]") {
    // Live, the manager takes it.
    TestMatch live = old_recording(0);
    live.state.settings.plays_recording = false;
    live.state.transient.active_teams.count = 1;
    live.state.transient.active_teams.last_player = 2;
    CHECK_FALSE(player_quits(live.state, live.manager(), 2));
    CHECK(presence_of(live).left_reason[2] == LeaveReason::LEFT);
    // The first player under host 0: back in the match as the host, but
    // disconnected.
    TestMatch first = old_recording(0);
    first.state.transient.active_teams.count = 1;
    first.state.transient.active_teams.last_player = 0;
    CHECK(player_quits(first.state, first.manager(), 0));
    CHECK(presence_of(first).in_match[0] == 1);
    CHECK(presence_of(first).connected[0] == 0);
    // A player past the thirteen leaves nothing and ends nothing.
    TestMatch past = old_recording(0);
    past.state.transient.active_teams.count = 1;
    past.state.transient.active_teams.last_player = 13;
    CHECK_FALSE(player_quits(past.state, past.manager(), 13));
    CHECK(std::ranges::find(past.state.unported.parts,
                            std::string_view{"a recording's player outside the engine's thirteen"}) !=
          past.state.unported.parts.end());
}

TEST_CASE("under a known host a player other than the first quits only while the first player's team is in play",
          "[presence]") {
    struct Case {
        std::int32_t count;
        std::int32_t last_player;
        bool leaves;
    };

    for (const Case test : {Case{0, 0, false}, Case{1, 1, false}, Case{1, 0, true}}) {
        CAPTURE(test.count, test.last_player);
        TestMatch match = old_recording(1);
        match.state.transient.active_teams.count = test.count;
        match.state.transient.active_teams.last_player = test.last_player;
        CHECK_FALSE(player_quits(match.state, match.manager(), 2));
        CHECK((presence_of(match).left_reason[2] == LeaveReason::LEFT) == test.leaves);
    }
}

TEST_CASE("between turns the step ends at a quitting player unless the next turn is the host's", "[presence]") {
    for (const std::int8_t host : {std::int8_t{0}, std::int8_t{1}}) {
        CAPTURE(host);
        TestMatch match = old_recording(host);
        TurnCursors& cursors = match.manager().turn.cursors;
        match.manager().turn.scheduler_team_count = 3;
        cursors.alliance = 0;
        cursors.teams[0] = 1;
        match.state.data.teams.worm_awaiting_spawn = 7;
        const TurnCursors before = cursors;
        // Team 1, player 0's, has the next turn.
        CHECK(player_quits(match.state, match.manager(), 0) == (host != 0));
        CHECK(match.manager().turn.cursors.alliance == before.alliance);
        CHECK(match.manager().turn.cursors.teams == before.teams);
        CHECK(match.state.data.teams.worm_awaiting_spawn == 7u);
        CHECK(presence_of(match).left_reason[0] == LeaveReason::LEFT);
    }

    // No team to play next.
    TestMatch none = old_recording(0);
    CHECK(player_quits(none.state, none.manager(), 0));
}

// ---- a command 12 the pump reads as command 119 ----

TEST_CASE("from container format 12 a command 12 of 32 from a player but the host near an old peer is a quit",
          "[presence]") {
    constexpr std::int32_t FROM_TWO = 0x02002745;
    TestMatch match = recording(0);
    match.state.setup.participant_builds_57_to_72[0] = 1;
    CHECK(pumped_quit(match.state, FROM_TWO, 32) == 2);
    // Another size, an older container, a player outside the recording or the host: still a 12.
    CHECK_FALSE(pumped_quit(match.state, FROM_TWO, 31).has_value());
    CHECK_FALSE(pumped_quit(match.state, 0x03002745, 32).has_value());
    CHECK_FALSE(pumped_quit(match.state, static_cast<std::int32_t>(0xFF002745u), 32).has_value());
    CHECK_FALSE(pumped_quit(match.state, 0x00002745, 32).has_value());
    match.state.settings.container_format = 11;
    CHECK_FALSE(pumped_quit(match.state, FROM_TWO, 32).has_value());
    // No old peer: the first player's build decides for the others.
    TestMatch current = recording(0);
    current.state.setup.participant_builds_57_to_72[2] = 1;
    CHECK_FALSE(pumped_quit(current.state, FROM_TWO, 32).has_value());
}

TEST_CASE("over a network the host's command 12 is read as a quit whatever the format", "[presence]") {
    constexpr std::int32_t FROM_TWO = 0x02002745;
    TestMatch match = recording(0);
    match.state.settings.plays_recording = false;
    match.state.settings.container_format = 0;
    match.state.setup.participant_builds_57_to_72[0] = 1;
    CHECK(quit_in_timing_report(match.state, FROM_TWO, 32) == 2);
    CHECK_FALSE(quit_in_timing_report(match.state, FROM_TWO, 31).has_value());
    CHECK_FALSE(pumped_quit(match.state, FROM_TWO, 32).has_value());
}

TEST_CASE("over a network a peer's commands 6, 13 and 109 do what a recording's do", "[presence]") {
    TestMatch match = recording(0);
    peer_reached_end(match.state, 2);
    CHECK(presence_of(match).leave_noted == std::array<std::uint8_t, 13>{0, 0, 1});
    peer_reported(match.state, 1, PeerReportCode::CODE_1);
    CHECK(presence_of(match).left_reason[1] == LeaveReason::OUT_OF_STEP);
    peer_left(match.state, 2, LeaveReason::REASON_7);
    CHECK(presence_of(match).left_reason[2] == LeaveReason::REASON_7);
    CHECK(presence_of(match).in_match[2] == 0);
}

TEST_CASE("the first player's quit is read by the host's build; with no host it is reported", "[presence]") {
    TestMatch match = recording(1);
    match.state.setup.participant_builds_57_to_72[1] = 1;
    CHECK(pumped_quit(match.state, 0x00002745, 32) == 0);
    match.state.setup.participant_builds_57_to_72 = {};
    match.state.setup.participant_builds_57_to_72[0] = 1;
    CHECK_FALSE(pumped_quit(match.state, 0x00002745, 32).has_value());
    TestMatch alone = recording();
    CHECK_FALSE(pumped_quit(alone.state, 0x00002745, 32).has_value());
    CHECK(noted(alone.state, "a first player quitting with no host"));
}
