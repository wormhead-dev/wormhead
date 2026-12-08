// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
namespace sim = wh::sim;

namespace {

// The keys alone: a live match also tells where the cursor is.
sim::LocalInput keys(sim::LocalInput input) {
    input.cursor.reset();
    return input;
}

}  // namespace

TEST_CASE("a live match tells where this machine's cursor is; a played recording does not") {
    InputMatch match;
    match.input.cursor().x = 0x123456;
    match.input.cursor().y = -0x10000;
    CHECK(match.input.local_input(match.state, match.devices).cursor ==
          sim::MatchCursor{.x = wh::math::Fixed::from_raw(0x123456), .y = wh::math::Fixed::from_int(-1)});
    match.state.settings.plays_recording = true;
    CHECK_FALSE(match.input.local_input(match.state, match.devices).cursor.has_value());
}

TEST_CASE("R between turns is the manager's request, and asking takes nothing") {
    InputMatch match;
    match.team(1).block.has_turn = 0;
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{});
    match.key(Key::R, true);
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.manager_replay_key = true});
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.manager_replay_key = true});
}

TEST_CASE("R in this machine's turn is the team's request") {
    InputMatch match;
    match.start_turn();
    match.key(Key::R, true);
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.team_replay_key = true});
}

TEST_CASE("a request taken takes the press") {
    InputMatch match;
    match.start_turn();
    match.key(Key::R, true);
    match.input.on_event(sim::LocalRequestTaken{.request = sim::LocalRequest::TEAM_REPLAY_KEY});
    match.input.settle(match.state, match.devices);
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{});
    // Again only after the key comes up.
    match.key(Key::R, false);
    match.key(Key::R, true);
    CHECK(match.input.local_input(match.state, match.devices).team_replay_key);
}

TEST_CASE("Space during the instant replay is the manager's skip, taken when the step takes it") {
    InputMatch match;
    match.team(1).block.has_turn = 0;
    match.state.transient.sync.replaying = 1;
    match.key(Key::R, true);
    match.key(Key::SPACE, true);
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.skip_key = true});
    match.input.on_event(sim::LocalRequestTaken{.request = sim::LocalRequest::SKIP_KEY});
    match.input.settle(match.state, match.devices);
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{});
}

TEST_CASE("a request waits for its asker's keyboard place on top") {
    InputMatch match(2);
    match.start_turn();
    match.key(Key::R, true);
    SECTION("another part above the team") {
        static_cast<void>(match.input.focus().keyboard.acquire(3));
        CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{});
    }

    SECTION("another machine's team at its turn") {
        match.team(1).block.has_turn = 0;
        match.team(2).block.has_turn = 1;
        match.input.on_event(sim::TurnEnds{.team = 1});
        match.start_turn(2);
        CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.manager_replay_key = true});
    }
}

TEST_CASE("teams that are removed or numbered outside the six ask nothing") {
    InputMatch match;
    match.team(1).block.has_turn = 0;
    match.key(Key::R, true);
    sim::Team stray{};
    stray.block.team = 7;
    stray.block.has_turn = 1;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), stray));
    sim::Team zero{};
    zero.block.has_turn = 1;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), zero));
    match.state.objects.remove(match.worm_id());
    CHECK(keys(match.input.local_input(match.state, match.devices)) == sim::LocalInput{.manager_replay_key = true});
}
