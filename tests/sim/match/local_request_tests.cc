// SPDX-License-Identifier: GPL-3.0-or-later
// The step tells which of this machine's key requests it took, so the input
// that answered can take the press as WA.exe's query does.
#include <wh/sim/match.hh>

#include <support/event_log.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace wh::sim;
using wh::sim::testing::EventLog;
using wh::sim::testing::TestMatch;

namespace {

TestMatch drawn_match() {
    TestMatch match({1});
    match.state.setup.has_display = true;
    match.state.data.frame.physics_countdown = 5;
    return match;
}

std::vector<LocalRequestTaken> taken(TestMatch& match, const LocalInput& input) {
    EventLog log;
    step(match.state, {}, input, &log);
    return log.told<LocalRequestTaken>();
}

}  // namespace

TEST_CASE("the team's R, taken, is told", "[replay]") {
    TestMatch match = drawn_match();
    match.team(1).block.has_turn = 1;
    CHECK(taken(match, LocalInput{.team_replay_key = true}) ==
          std::vector{LocalRequestTaken{.request = LocalRequest::TEAM_REPLAY_KEY}});
    // Wished for already, the next R is not asked for.
    CHECK(taken(match, LocalInput{.team_replay_key = true}).empty());
}

TEST_CASE("the manager's R, taken, is told", "[replay]") {
    TestMatch match = drawn_match();
    match.state.transient.sync.snapshot_taken = 1;
    CHECK(taken(match, LocalInput{.manager_replay_key = true}) ==
          std::vector{LocalRequestTaken{.request = LocalRequest::MANAGER_REPLAY_KEY}});
}

TEST_CASE("Space, taken during a replay, is told once", "[replay]") {
    TestMatch match = drawn_match();
    match.state.transient.sync.replaying = 1;
    CHECK(taken(match, LocalInput{.skip_key = true, .queue_drained = false}) ==
          std::vector{LocalRequestTaken{.request = LocalRequest::SKIP_KEY}});
    CHECK(taken(match, LocalInput{.skip_key = true, .queue_drained = false}).empty());
}

TEST_CASE("requests the step does not ask for are not told", "[replay]") {
    TestMatch match = drawn_match();
    CHECK(taken(match, LocalInput{.team_replay_key = true, .manager_replay_key = true}).empty());
}

TEST_CASE("Space between the steps ends a replay's slow motion, and only a replay's", "[replay]") {
    TestMatch match = drawn_match();
    match.state.transient.sync.replaying = 1;
    // The manager's own Space is not asked for once the slow motion is over.
    CHECK(taken(match, LocalInput{.skip_key = true, .slowdown_ended = true, .queue_drained = false}).empty());
    CHECK(match.state.transient.sync.replay_slowdown_over == 1);
    TestMatch live = drawn_match();
    CHECK(taken(live, LocalInput{.slowdown_ended = true}).empty());
    CHECK(live.state.transient.sync.replay_slowdown_over == 0);
}
