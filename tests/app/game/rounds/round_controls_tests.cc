// SPDX-License-Identifier: GPL-3.0-or-later
// What a round's controls make of the player's keys in an online match with
// simultaneous turns: the gamepad at the round's own weapon panel, and what a
// team's controls carry from one round to the next. The play-out shows what
// the player saw in the recording, also when the weapon was picked or the
// panel opened in a round before, and after a shot has hit.
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>
#include <rounds/team_controls.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/commands/recorded_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/gamepad_button_event.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/ids/weapon.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::WormheadTurnEndPolicy;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::MouseButton;
using wh::game::RoundInput;
using wh::game::TeamControls;
using wh::game::testing::pick_weapon;
using wh::game::testing::set_key;
using wh::game::testing::StageRig;
using wh::game::testing::team_worms;
using wh::game::testing::worms_seen;
using wh::game::testing::WormSeen;
using wh::sim::MatchState;
using wh::sim::Weapon;

namespace {

using Seen = std::vector<std::vector<WormSeen>>;

constexpr std::uint32_t TEAM = 1;
// The worms in the order of the teams: 1.1, 1.2, 2.1, 2.2.
constexpr std::size_t FIRST = 0;
constexpr std::size_t SECOND = 1;
constexpr std::size_t OTHERS_FIRST = 2;
constexpr int PICKS_AT = 10;
constexpr int PICKED_BY = 40;
// A Settle round's first turn starts once the match has opened.
constexpr int OPENING = 260;
constexpr std::uint8_t SETTLE_TURN_SECONDS = 30;

const auto KEEPS_STILL = [](int /*step*/, Devices& /*devices*/, const MatchState& /*match*/) {};

void click(int step, Devices& devices, MouseButton button, int at) {
    constexpr int HELD = 3;
    if (step == at || step == at + HELD) {
        devices.apply(wh::controls::PointerButtonEvent{.button = button, .down = step == at});
    }
}

// The pointer moves once, then the left button is clicked.
void point_and_click(int step, Devices& devices, int moves_at) {
    constexpr int CLICKS_AFTER = 5;
    constexpr std::int32_t RIGHT = 90;
    constexpr std::int32_t UP = -60;
    if (step == moves_at) {
        devices.apply(wh::controls::PointerMotion{.dx = RIGHT, .dy = UP});
    }

    click(step, devices, MouseButton::LEFT, moves_at + CLICKS_AFTER);
}

// A recording of `frames` steps of the first team, and what its player saw.
template <typename Play>
RoundInput recorded(StageRig& rig, const Play& play, Seen& seen, int frames) {
    return rig.record(TEAM, play, [&](const MatchState& match) { seen.push_back(worms_seen(match)); }, frames);
}

// Every step of the play-out shows what the player saw in the recording.
void check_as_seen(const Seen& played, const Seen& seen) {
    REQUIRE(played.size() >= seen.size());
    for (std::size_t step = 0; step < seen.size(); ++step) {
        CAPTURE(step);
        REQUIRE((played[step] == seen[step]));
    }
}

// The play-out of the first team's recording alone, which the match goes on
// from: every step shows what its player saw, of every worm.
void play_on_as_seen(StageRig& rig, const RoundInput& input, const Seen& seen) {
    Seen played;
    rig.play_on({input}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    check_as_seen(played, seen);
}

bool moved(const Seen& seen, std::size_t worm) {
    return seen.front().at(worm).x != seen.back().at(worm).x || seen.front().at(worm).y != seen.back().at(worm).y;
}

// The gamepad's keys at the open panel: its lit cell goes a row down and is
// picked.
void move_and_pick(int step, Devices& devices, int moves_at) {
    using wh::controls::GamepadButton;
    using wh::controls::GamepadButtonEvent;
    constexpr int PICKS_AFTER = 10;
    constexpr int HELD = 3;
    if (step == moves_at || step == moves_at + HELD) {
        devices.apply(GamepadButtonEvent{.button = GamepadButton::DPAD_DOWN, .down = step == moves_at});
    }

    const int picks_at = moves_at + PICKS_AFTER;
    if (step == picks_at || step == picks_at + HELD) {
        devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = step == picks_at});
    }
}

// The worm holds another weapon than before, has fired none and keeps its
// turn: the gamepad's button picked at the panel and did not fire.
void check_picked(const Seen& seen, std::size_t worm) {
    CHECK(seen.back().at(worm).weapon != seen.front().at(worm).weapon);
    CHECK(seen.back().at(worm).weapon != 0);
    CHECK(seen.back().at(worm).shots == seen.front().at(worm).shots);
    CHECK(seen.back().at(worm).has_turn != 0);
}

}  // namespace

TEST_CASE("TeamControls keeps the controls of the match's six teams, each team's last and without its frames",
          "[game]") {
    using wh::controls::ActionFrame;
    using wh::controls::RecordedInput;
    TeamControls kept;
    CHECK(kept.of(1) == nullptr);

    kept.keep(1, RecordedInput({.frames = {ActionFrame{}}}, 1));
    kept.keep(6, RecordedInput({}, 6));
    REQUIRE(kept.of(1) != nullptr);
    // The frames they played are dropped: the next round brings its own.
    CHECK(kept.of(1)->log().empty());
    CHECK(kept.of(1)->input().own_panel());
    REQUIRE(kept.of(6) != nullptr);
    CHECK(kept.of(2) == nullptr);

    // A team's newer controls take the older ones' place.
    kept.keep(1, RecordedInput({}, 1, std::nullopt, false));
    REQUIRE(kept.of(1) != nullptr);
    CHECK_FALSE(kept.of(1)->input().own_panel());

    kept.keep(0, RecordedInput({}, 1));
    kept.keep(7, RecordedInput({}, 1));
    CHECK(kept.of(0) == nullptr);
    CHECK(kept.of(7) == nullptr);
    CHECK(kept.of(-1) == nullptr);
}

TEST_CASE("a Teleport picked and used in one Immediate round moves the worm in the play-out as in the recording",
          "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = 10});
    // The stage opens the round for its own team alone, the play-out for
    // every team: the player's own worms are what both show alike.
    Seen seen;
    const RoundInput input = rig.record(
        TEAM,
        [](int step, Devices& devices, const MatchState& match) {
            constexpr int POINTS_AT = PICKED_BY + 10;
            if (step >= PICKS_AT && step < PICKED_BY) {
                pick_weapon(step, devices, match, TEAM, Weapon::TELEPORT, Key::F8);
            }
            point_and_click(step, devices, POINTS_AT);
        },
        [&](const MatchState& match) { seen.push_back(team_worms(match, TEAM)); });
    REQUIRE(moved(seen, FIRST));
    Seen played;
    rig.play_on({input}, [&](const MatchState& match) { played.push_back(team_worms(match, TEAM)); });
    check_as_seen(played, seen);
}

TEST_CASE("a Teleport picked in one Settle round still takes the cursor's click in the next",
          "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = SETTLE_TURN_SECONDS, .turn_end = WormheadTurnEndPolicy::SETTLE});
    Seen picking;
    const RoundInput picks = recorded(
        rig,
        [](int step, Devices& devices, const MatchState& match) {
            if (step >= OPENING + PICKS_AT && step < OPENING + PICKED_BY) {
                pick_weapon(step, devices, match, TEAM, Weapon::TELEPORT, Key::F8);
            }
        },
        picking, OPENING + PICKED_BY);
    REQUIRE(picking.back().at(FIRST).weapon == static_cast<std::uint32_t>(Weapon::TELEPORT));
    REQUIRE_FALSE(moved(picking, FIRST));
    play_on_as_seen(rig, picks, picking);

    // The worm still holds the Teleport, and its cursor is still the team's.
    constexpr int POINTS_AT = 20;
    constexpr int FRAMES = 120;
    Seen using_it;
    const RoundInput uses = recorded(
        rig, [](int step, Devices& devices, const MatchState& /*match*/) { point_and_click(step, devices, POINTS_AT); },
        using_it, FRAMES);
    REQUIRE(using_it.front().at(FIRST).weapon == static_cast<std::uint32_t>(Weapon::TELEPORT));
    CHECK(moved(using_it, FIRST));
    play_on_as_seen(rig, uses, using_it);
}

TEST_CASE("the gamepad moves and picks at a weapon panel opened in the same Immediate round",
          "[game][online][simultaneous]") {
    constexpr int OPENS_AT = 10;
    constexpr int MOVES_AT = 30;
    constexpr int FRAMES = 60;
    StageRig rig({.turn_seconds = 30});
    Seen picking;
    std::size_t step_count = 0;
    const RoundInput picks = rig.record(
        TEAM,
        [](int step, Devices& devices, const MatchState& /*match*/) {
            click(step, devices, MouseButton::RIGHT, OPENS_AT);
            move_and_pick(step, devices, MOVES_AT);
        },
        [&](const MatchState& match) {
            if (step_count++ < FRAMES) {
                picking.push_back(team_worms(match, TEAM));
            }
        });
    REQUIRE(picking.size() == FRAMES);
    check_picked(picking, FIRST);
}

TEST_CASE("a weapon panel opened in one Settle round takes its pick in the next", "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = SETTLE_TURN_SECONDS, .turn_end = WormheadTurnEndPolicy::SETTLE});
    Seen opening;
    const RoundInput opens = recorded(
        rig,
        [](int step, Devices& devices, const MatchState& /*match*/) {
            click(step, devices, MouseButton::RIGHT, OPENING + PICKS_AT);
        },
        opening, OPENING + PICKED_BY);
    play_on_as_seen(rig, opens, opening);

    constexpr int MOVES_AT = 10;
    constexpr int FRAMES = 60;
    Seen picking;
    const RoundInput picks = recorded(
        rig, [](int step, Devices& devices, const MatchState& /*match*/) { move_and_pick(step, devices, MOVES_AT); },
        picking, FRAMES);
    check_picked(picking, FIRST);
    play_on_as_seen(rig, picks, picking);
}

TEST_CASE("a shot that hits in a Settle round plays out as recorded, and the rounds go on",
          "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = SETTLE_TURN_SECONDS, .turn_end = WormheadTurnEndPolicy::SETTLE});
    rig.put_worm(1, 1, 300);
    rig.put_worm(1, 2, 60);
    rig.put_worm(2, 1, 420);
    rig.put_worm(2, 2, 620);

    constexpr int TURNS_AT = OPENING + 40;
    constexpr int FIRES_AT = OPENING + 60;
    constexpr int CHARGED = 14;
    constexpr int FRAMES = OPENING + 300;
    Seen shooting;
    const RoundInput shoots = recorded(
        rig,
        [](int step, Devices& devices, const MatchState& match) {
            if (step >= OPENING + PICKS_AT && step < OPENING + PICKED_BY) {
                pick_weapon(step, devices, match, TEAM, Weapon::BAZOOKA, Key::F1);
            }
            if (step == TURNS_AT || step == TURNS_AT + 1) {
                set_key(devices, Key::RIGHT, step == TURNS_AT);
            }
            if (step == FIRES_AT || step == FIRES_AT + CHARGED) {
                set_key(devices, Key::SPACE, step == FIRES_AT);
            }
        },
        shooting, FRAMES);
    REQUIRE(shooting.back().at(OTHERS_FIRST).health < shooting.front().at(OTHERS_FIRST).health);
    play_on_as_seen(rig, shoots, shooting);

    // The match has settled: the next round is recorded from it and plays out,
    // with the team's next worm.
    constexpr int WALKS_AT = 30;
    constexpr int WALKS_FOR = 40;
    constexpr int NEXT_FRAMES = 100;
    Seen walking;
    const RoundInput walks = recorded(
        rig,
        [](int step, Devices& devices, const MatchState& /*match*/) {
            if (step == WALKS_AT || step == WALKS_AT + WALKS_FOR) {
                set_key(devices, Key::LEFT, step == WALKS_AT);
            }
        },
        walking, NEXT_FRAMES);
    CHECK(moved(walking, SECOND));
    play_on_as_seen(rig, walks, walking);
}

TEST_CASE("a team that plays nothing in a round still hears the match, and plays the next with what it heard",
          "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = SETTLE_TURN_SECONDS, .turn_end = WormheadTurnEndPolicy::SETTLE});
    Seen picking;
    const RoundInput picks = recorded(
        rig,
        [](int step, Devices& devices, const MatchState& match) {
            if (step >= OPENING + PICKS_AT && step < OPENING + PICKED_BY) {
                pick_weapon(step, devices, match, TEAM, Weapon::TELEPORT, Key::F8);
            }
        },
        picking, OPENING + PICKED_BY);
    play_on_as_seen(rig, picks, picking);

    // A round the team is left out of: only the other team plays.
    constexpr int IDLE_FRAMES = 30;
    Seen idle;
    const RoundInput others = rig.record(2, KEEPS_STILL, [](const MatchState& /*match*/) {}, IDLE_FRAMES);
    rig.play_on({others}, [&](const MatchState& match) { idle.push_back(worms_seen(match)); });
    REQUIRE_FALSE(moved(idle, FIRST));

    constexpr int POINTS_AT = 20;
    constexpr int FRAMES = 120;
    Seen using_it;
    const RoundInput uses = recorded(
        rig, [](int step, Devices& devices, const MatchState& /*match*/) { point_and_click(step, devices, POINTS_AT); },
        using_it, FRAMES);
    CHECK(moved(using_it, FIRST));
    play_on_as_seen(rig, uses, using_it);
}
