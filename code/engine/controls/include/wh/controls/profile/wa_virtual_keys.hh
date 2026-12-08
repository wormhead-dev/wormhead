// SPDX-License-Identifier: GPL-3.0-or-later
// The Windows key code each key sends on a US keyboard with Num Lock on: the
// numbers WA.exe's key tables are indexed by. Anything that feeds WA.exe's own
// tables, or compares with them, translates through it.
#pragma once

#include <wh/controls/events/key.hh>

#include <cstdint>
#include <optional>

namespace wh::controls {

// The code a key sends; both keys of Shift, Ctrl and Alt send the unsided
// code, both Enter keys send Return's. Nothing for a key without one.
[[nodiscard]] std::optional<std::uint8_t> wa_virtual_key(Key key);
// The key that sends a code: the left one of a pair, Return for Enter.
[[nodiscard]] std::optional<Key> key_of_wa_virtual_key(std::uint8_t code);

}  // namespace wh::controls
