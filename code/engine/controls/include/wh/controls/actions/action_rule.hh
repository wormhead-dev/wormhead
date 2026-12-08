// SPDX-License-Identifier: GPL-3.0-or-later
// How an action answers from its triggers. Most actions fire when one of their
// triggers does; three of WA.exe's do more, and keep doing it when they are
// bound to other controls.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class ActionRule : std::uint8_t {
    // The triggers in order, until one fires.
    FIRST_TRIGGER,
    // A lock: the first trigger with Ctrl down locks it, without Ctrl unlocks
    // it; answers true for that press and the lock otherwise (WA's Ctrl+Home).
    CONTROL_LOCKS,
    // The first trigger; once it fires, its control and its DOWN modifiers are
    // let go, in WA.exe's tables and in the system's key state, so none stays
    // stuck behind a minimised window (WA's Shift+Esc).
    RELEASE_KEYS,
    // The light of the first trigger's lock key; nothing is tested (WA's Scroll
    // Lock).
    LOCK_LIGHT,
};

}  // namespace wh::controls
