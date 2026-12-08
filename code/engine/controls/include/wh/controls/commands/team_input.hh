// SPDX-License-Identifier: GPL-3.0-or-later
// What a team keeps of this machine's input: its places in the focus stacks,
// the latches its producers hold between steps, and the requests its handler
// leaves for them. None of it is in the sync stream: only the machine whose
// player the team is uses it.
#pragma once

#include <wh/controls/actions/action.hh>
#include <wh/controls/focus/focus_handle.hh>
#include <wh/ids/weapon.hh>

#include <cstdint>

namespace wh::controls {

// The aim hold of worm state WALKING: the first frame of Up, Down or AIM_HOLD
// defers the walk keys once, then holds them while the keys stay.
enum class AimHold : std::uint8_t {
    NONE = 0,
    HOLDING = 1,
    DEFERRING = 2,
};

struct TeamInput {
    FocusHandle pointer;   // in FocusStacks::pointer while it aims with the cursor
    FocusHandle turn;      // in FocusStacks::turn for its turn
    FocusHandle keyboard;  // in FocusStacks::keyboard for its turn
    // This machine aims the team's weapon with the cursor.
    bool aims_with_cursor = false;
    // The fire key is held from a press that fired, and which action's key it
    // was (FIRE, or JUMP's where the two swap).
    bool fire_held = false;
    Action fire_action = Action::FIRE;
    AimHold aim_hold = AimHold::NONE;
    // A teleport aimed with the cursor fires once the worm can act (set by
    // message SET_TARGET with a zero fourth word).
    bool place_when_ready = false;
    // A weapon to choose again, and where its cursor was, after a placement the
    // landscape refused.
    ids::Weapon reselect_weapon = ids::Weapon::NONE;
    std::int32_t reselect_x = 0;
    std::int32_t reselect_y = 0;
    // Message DETONATE_OWED asks for a detonation without the fire key.
    bool detonate_requested = false;

    friend bool operator==(const TeamInput&, const TeamInput&) = default;
};

}  // namespace wh::controls
