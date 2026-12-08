// SPDX-License-Identifier: GPL-3.0-or-later
// A match recorded inside WA.exe, stepped through wh-sim with a Recorder
// watching: the facts it collects, for the highlights' tests.
#pragma once

#include <wh/highlights/facts.hh>
#include <wh/sim/recording/recording.hh>

namespace wh::highlights::testing {

// A recorded match playback can take as it is: a start checksum to check,
// no state taken over between steps and no keys (playback feeds none).
[[nodiscard]] bool playable(const sim::recording::Recording& match);

// Steps `match` from its recorded start, taking its state over where WA.exe
// changed it between steps, a Recorder hearing every step.
[[nodiscard]] Facts facts_of(const sim::recording::Recording& match);

}  // namespace wh::highlights::testing
