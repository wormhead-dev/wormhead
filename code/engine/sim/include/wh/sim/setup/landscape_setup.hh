// SPDX-License-Identifier: GPL-3.0-or-later
// What the match world takes from land.dat (docs/design/setup.md, 4.7):
// the landscape the simulation collides with, and the spawn points as the
// list of keys the worms are placed from.
#pragma once

#include <wh/sim/setup/land_facts.hh>
#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/spawn_keys.hh>

#include <span>

namespace wh::sim::setup {

// The landscape's construction, its simulation part: land.dat's collision mask with
// every row from the water line down cleared (the line is height * (100 -
// water percent) / 100, signed, from the art's size, and the clear is
// clipped to the mask), explosions allowed over the whole art
// (0, 0, width, height), and the landscape not indestructible.
[[nodiscard]] Landscape landscape_from_land(const LandFacts& land);

// The match's start' spawn key list: each spawn point in
// land.dat's order as the key x << 16 | y (summed, so a negative y borrows
// from x), duplicates and keys past the capacity left out.
[[nodiscard]] SpawnKeys spawn_keys_from_land(std::span<const LandFacts::SpawnPoint> points);

}  // namespace wh::sim::setup
