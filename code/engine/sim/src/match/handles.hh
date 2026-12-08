// SPDX-License-Identifier: GPL-3.0-or-later
// The entity-handle registry: mines, worms and other entities
// hold a slot in it, and the slots keep an age order.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// The slot becomes the newest, every slot younger than it ages by one; with
// no slot (negative), every slot is aged and the count restarts, while the
// registry holds at most 256 slots.
void touch_handle(MatchState& match, std::int32_t slot);

// The slot goes back to the free stack; the slots older than it grow one
// younger.
void release_handle(MatchState& match, std::int32_t slot);

// A new entity's slot, popped off the free stack and made the newest
// handle; -1 when the stack is empty. The constructor touches it
// afterwards.
[[nodiscard]] std::int32_t take_handle(MatchState& match);

}  // namespace wh::sim
