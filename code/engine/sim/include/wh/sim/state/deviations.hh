// SPDX-License-Identifier: GPL-3.0-or-later
// Where wh-sim does not do what WA.exe does, on purpose: the faults of the
// game that a human match can reach, where WA.exe hangs or divides by zero.
// wh-sim ends that step safely instead and the match goes on. Every path
// WA.exe finishes is left as it is, so no checksum WA.exe can reach changes;
// these are the only departures from WA.exe's behaviour (its quirks are
// kept). A match notes each it takes.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace wh::sim {

enum class Deviation : std::uint8_t {
    // An air strike aimed below its flight height whose drops never fall
    // there (no gravity, or a negative one that wraps round past the target):
    // WA.exe's drift loop never ends. wh-sim calls the strike off,
    // nothing dropped.
    STRIKE_NEVER_FALLS,
    // The Bungee off a ledge where the worm never reaches the release speed
    // (no gravity and slower than 8 pixels a frame, or a gravity whose speed
    // wraps round past it): WA.exe's fall loop never ends. wh-sim
    // leaves the worm off the line.
    BUNGEE_NEVER_RELEASED,
    // A burrowing shot surfacing exactly level with where its path says it
    // should be: WA.exe divides 0 by 0. wh-sim lets it out at the
    // speed it dug with.
    BURROW_SURFACES_LEVEL,
};

struct Deviations {
    // Each one once, in the order first taken.
    std::vector<Deviation> taken;

    void note(Deviation deviation) {
        if (std::ranges::find(taken, deviation) == taken.end()) {
            taken.push_back(deviation);
        }
    }

    friend bool operator==(const Deviations&, const Deviations&) = default;
};

}  // namespace wh::sim
