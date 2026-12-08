// SPDX-License-Identifier: GPL-3.0-or-later
// When the loop of a minimized window wakes without an event: never while
// the menu only waits for the player, a frame's time on while a match plays
// or a game hosted or joined holds its connections.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::app {

// The time, in SDL's milliseconds, a minimized window's loop waits for an
// event until; none waits for one however long it takes. `served` is a
// match playing, or a game hosted or joined: a game's players, and
// players coming to join it, are answered as the loop goes round.
[[nodiscard]] std::optional<std::uint64_t> minimized_wake(std::uint64_t now_ms, bool served);

}  // namespace wh::app
