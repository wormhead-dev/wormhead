// SPDX-License-Identifier: GPL-3.0-or-later
// What a round's controls make of the player's keys in an online match with
// simultaneous turns: the gamepad at the round's own weapon panel.
#include <rounds/stage_rig.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/gamepad_button_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using wh::controls::Devices;
using wh::controls::MouseButton;
using wh::game::RoundInput;
using wh::game::testing::StageRig;
using wh::game::testing::team_worms;
using wh::game::testing::WormSeen;
using wh::sim::MatchState;

namespace {

using Seen = std::vector<std::vector<WormSeen>>;

constexpr std::uint32_t TEAM = 1;
// The worms in the order of the teams: 1.1, 1.2, 2.1, 2.2.
constexpr std::size_t FIRST = 0;

void click(int step, Devices& devices, MouseButton button, int at) {
    constexpr int HELD = 3;
    if (step == at || step == at + HELD) {
        devices.apply(wh::controls::PointerButtonEvent{.button = button, .down = step == at});
    }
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
