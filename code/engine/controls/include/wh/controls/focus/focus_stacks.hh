// SPDX-License-Identifier: GPL-3.0-or-later
// The three focus stacks a match keeps (focus_stack.hh). Each is named after
// what the parts that hold places in it do while they are on top.
#pragma once

#include <wh/controls/focus/focus_stack.hh>

namespace wh::controls {

struct FocusStacks {
    // The cursor's aim and clicks (the team aiming, the weapon panel, the
    // engine's keys).
    FocusStack pointer;
    // The cursor and weapon keys of the turn's team as a whole.
    FocusStack turn;
    // The keyboard (the manager, the turn's team, the chat line, the pause
    // menu).
    FocusStack keyboard;

    friend bool operator==(const FocusStacks&, const FocusStacks&) = default;
};

}  // namespace wh::controls
