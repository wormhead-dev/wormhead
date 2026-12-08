// SPDX-License-Identifier: GPL-3.0-or-later
// The checksum WA.exe takes of a match: the hash of the state stream's hashed
// record (record 0) plus the hash of the landscape's collision mask.
// the local checksum's broadcast takes it once before the first step and sends it as
// command 9; the checksum step takes it at every
// sync point and keeps it in for command 8. Both rewrite the stream first and
// fold it from 0; the landscape's part is
// the landscape's checksum.
#pragma once

#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// The landscape's part: the sum of the collision mask's row hashes, one bit
// a pixel. Below logic version 33 WA.exe adds the art; wh-sim's stream
// starts at version 392, so it never does here.
[[nodiscard]] std::uint32_t landscape_checksum(const Landscape& landscape);

// The match's checksum: command 9 for the state before the first step, a sync
// point's hash for the state the step that took it leaves. WA.exe's hash of
// the stream peers running 3.6.22 to 3.6.25 have is not this; the
// dataset's matches never use it (is set in all of them).
[[nodiscard]] std::uint32_t match_checksum(const MatchState& state);

// Whether the step just run took a sync point: the game's snapshot branch,
// which latches the snapshot at the frame the step ended on (step.cc's
// sync_point). Its other gates are constant in wh-sim: counts the computer
// player's nested thinking, which is out of scope and back to 0 by the
// sync point, and a flag that is only ever cleared.
[[nodiscard]] bool took_sync_point(const MatchState& state);

}  // namespace wh::sim
