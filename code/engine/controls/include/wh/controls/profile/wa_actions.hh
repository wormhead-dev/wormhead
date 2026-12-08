// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's action numbers (1..111, what the game asks its keys by) and the
// actions they are. Two of WA's numbers are one action here: 3 and 4 both test
// Return, and 3 is what WA.exe asks for the fire key in the worm states where
// Return and Space swap, which is JUMP's key.
#pragma once

#include <wh/controls/actions/action.hh>

#include <cstdint>
#include <optional>

namespace wh::controls {

inline constexpr std::int32_t LAST_WA_ACTION = 111;

// The action of a WA.exe number; nothing for 27..30, 36, 42..44 (unbound in
// WA.exe) and numbers outside 1..111.
[[nodiscard]] std::optional<Action> action_of_wa(std::int32_t wa_action);
// The WA.exe number of an action (JUMP: 4); nothing for wh-controls's own
// (POINTER_PRIMARY and those after it).
[[nodiscard]] std::optional<std::int32_t> wa_action_of(Action action);

}  // namespace wh::controls
