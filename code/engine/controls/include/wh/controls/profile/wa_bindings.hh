// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's keys: the keys the game tests for each action, as a binding set, on
// a US keyboard.
//
// Where WA.exe names a key by its Windows code and the code has no position,
// the set follows the key that sends it: the console key, which WA.exe finds
// through the layout (MapVirtualKeyA(0x29) and VkKeyScanA('`')), is GRAVE,
// the key left of 1; both Shift, Ctrl, Alt and Enter keys are listed, which
// WA.exe's shared slots make one (devices.hh). Two codes of WA's AIM_HOLD
// (number 10) have no key: 0xFF, which Windows sends for keys it has no code
// for, and Clear, the keypad's 5 with Num Lock off; the set leaves them out.
#pragma once

#include <wh/controls/actions/binding_set.hh>

#include <cstdint>

namespace wh::controls {

// `console_key_mode` is the option WA.exe reads for the console key: with mode
// % 4 == 3 neither of its two lookups runs, and WEAPON_GROUP_0 is unbound.
[[nodiscard]] BindingSet wa_bindings(std::int32_t console_key_mode = 0);

}  // namespace wh::controls
