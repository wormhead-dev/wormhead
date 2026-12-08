// SPDX-License-Identifier: GPL-3.0-or-later
// The instant replay inside a step: the snapshot a turn takes at the sync
// point, this machine's R and Space, and the replay's end.
#include <wh/sim/match.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

// A drawn match with one team, between turns, whose manager's update stops
// right after it reads the keys: the physics is still settling.
TestMatch drawn_match() {
    TestMatch match({1});
    match.state.setup.has_display = true;
    match.state.data.frame.physics_countdown = 5;
    return match;
}

}  // namespace

TEST_CASE("a turn whose worm has acted takes its snapshot at the sync point", "[replay]") {
    TestMatch match = drawn_match();
    match.state.data.frame.frame = 70;
    TurnSync& sync = match.state.transient.sync;
    sync.ready = 1;
    sync.replay_slowdown_over = 1;
    sync.replay_requested = 1;
    step(match.state, {});
    CHECK(sync.snapshot_taken == 1u);
    // The frame after the step's.
    CHECK(sync.snapshot_frame == 71u);
    CHECK(sync.replay_slowdown_over == 0u);
    CHECK(sync.ready == 0u);
    CHECK(sync.replay_requested == 0u);
}

TEST_CASE("a live match's sync point tells of the replay the turn asked for", "[replay]") {
    TestMatch match = drawn_match();
    TurnSync& sync = match.state.transient.sync;
    sync.replay_requested = 1;
    step(match.state, {}, {}, &match.events);
    CHECK(match.events.told<ReplayRequested>().size() == 1);
    CHECK(sync.replay_requested == 0u);
}

TEST_CASE("no replay is told of while one plays, while the snapshot is kept, or in a played recording", "[replay]") {
    for (const int blocker : {0, 1, 2, 3}) {
        CAPTURE(blocker);
        TestMatch match = drawn_match();
        TurnSync& sync = match.state.transient.sync;
        sync.replay_requested = blocker == 0 ? 0 : 1;
        sync.replaying = blocker == 1 ? 1 : 0;
        sync.snapshot_taken = blocker == 2 ? 1 : 0;
        match.state.settings.plays_recording = blocker == 3;
        step(match.state, {}, LocalInput{.queue_drained = false}, &match.events);
        CHECK(match.events.told<ReplayRequested>().empty());
        CHECK(sync.replay_requested == 0u);
    }
}

TEST_CASE("no snapshot is taken twice, during a replay or for a computer's turn", "[replay]") {
    for (const auto blocker : {&TurnSync::snapshot_taken, &TurnSync::replaying, &TurnSync::computer_turn}) {
        TestMatch match = drawn_match();
        TurnSync& sync = match.state.transient.sync;
        sync.ready = 1;
        sync.snapshot_frame = 3;
        sync.*blocker = 1;
        // A replay still has commands queued.
        step(match.state, {}, LocalInput{.queue_drained = false});
        CHECK(sync.snapshot_frame == 3u);
        CHECK(sync.ready == 0u);
    }
}

TEST_CASE("a replay ends at the sync point once its commands are played", "[replay]") {
    for (const std::uint32_t cut_short : {0u, 1u}) {
        TestMatch match = drawn_match();
        TurnSync& sync = match.state.transient.sync;
        sync.replaying = 1;
        sync.replay_slowdown_over = cut_short;
        step(match.state, {}, LocalInput{.queue_drained = false});
        CHECK(sync.replaying == 1u);
        CHECK(sync.replay_slowdown_over == cut_short);
        step(match.state, {});
        CHECK(sync.replaying == 0u);
        CHECK(sync.replay_slowdown_over == 0u);
    }
}

TEST_CASE("the team whose turn it is takes R as a wish for the replay", "[replay]") {
    TestMatch match = drawn_match();
    match.team(1).block.has_turn = 1;
    step(match.state, {}, LocalInput{.team_replay_key = true});
    CHECK(match.state.transient.replay_wanted == 1u);
    // The key is the step's alone.
    CHECK_FALSE(match.state.local_input.team_replay_key);
}

TEST_CASE("the team's R needs a drawn match and the turn", "[replay]") {
    TestMatch undrawn = drawn_match();
    undrawn.state.setup.has_display = false;
    undrawn.team(1).block.has_turn = 1;
    step(undrawn.state, {}, LocalInput{.team_replay_key = true});
    CHECK(undrawn.state.transient.replay_wanted == 0u);

    TestMatch waiting = drawn_match();
    step(waiting.state, {}, LocalInput{.team_replay_key = true});
    CHECK(waiting.state.transient.replay_wanted == 0u);

    TestMatch untouched = drawn_match();
    untouched.team(1).block.has_turn = 1;
    step(untouched.state, {});
    CHECK(untouched.state.transient.replay_wanted == 0u);
}

TEST_CASE("the manager takes R once the turn has its snapshot", "[replay]") {
    TestMatch match = drawn_match();
    match.state.transient.sync.snapshot_taken = 1;
    step(match.state, {}, LocalInput{.manager_replay_key = true});
    CHECK(match.state.transient.replay_wanted == 1u);

    TestMatch early = drawn_match();
    step(early.state, {}, LocalInput{.manager_replay_key = true});
    CHECK(early.state.transient.replay_wanted == 0u);

    TestMatch untouched = drawn_match();
    untouched.state.transient.sync.snapshot_taken = 1;
    step(untouched.state, {});
    CHECK(untouched.state.transient.replay_wanted == 0u);
}

TEST_CASE("a wish for the replay stays as it is", "[replay]") {
    TestMatch match = drawn_match();
    match.team(1).block.has_turn = 1;
    match.state.transient.sync.snapshot_taken = 1;
    match.state.transient.replay_wanted = 1;
    step(match.state, {}, LocalInput{.team_replay_key = true, .manager_replay_key = true});
    CHECK(match.state.transient.replay_wanted == 1u);
}

TEST_CASE("Space ends a playing replay's slow motion; R does nothing then", "[replay]") {
    TestMatch match = drawn_match();
    TurnSync& sync = match.state.transient.sync;
    sync.replaying = 1;
    sync.snapshot_taken = 1;
    step(match.state, {}, LocalInput{.manager_replay_key = true, .queue_drained = false});
    CHECK(sync.replay_slowdown_over == 0u);
    CHECK(match.state.transient.replay_wanted == 0u);
    step(match.state, {}, LocalInput{.skip_key = true, .queue_drained = false});
    CHECK(sync.replay_slowdown_over == 1u);
    step(match.state, {}, LocalInput{.skip_key = true, .queue_drained = false});
    CHECK(sync.replay_slowdown_over == 1u);
}

TEST_CASE("a match nobody watches takes no keys from the manager", "[replay]") {
    TestMatch match = drawn_match();
    match.state.setup.has_display = false;
    TurnSync& sync = match.state.transient.sync;
    sync.replaying = 1;
    step(match.state, {}, LocalInput{.skip_key = true, .queue_drained = false});
    CHECK(sync.replay_slowdown_over == 0u);
}
