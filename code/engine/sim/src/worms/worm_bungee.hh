// SPDX-License-Identifier: GPL-3.0-or-later
// The Bungee (weapon 38: aim style 4, type 7): a worm holding it that walks
// off a ledge high enough drops on an elastic line tied where it stood, and
// bobs at its end (state BUNGEE) until the fire key lets go or its turn ends.
// The line is an entity's line (world/line.hh).
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// The drill's jump, when walking finds no ground: with the Bungee
// in hand during its turn, the worm takes it if the fall before the ground
// or the water is longer than it would fall reaching 8 pixels a frame; it
// hangs 12 pixels below where it stood, and the line's rest length is 7/8
// of the drop less 50 pixels. The shot is taken and the weapon put away.
void bungee_off_ledge(Worm& worm, MatchDelivery& delivery);

// State BUNGEE's entry: the body hangs, and the line lets the worm swing
// further.
void enter_bungee(Worm& worm, MatchState& match);

// State BUNGEE's frame: the body turns with the line, which stretches toward
// its rest length, springing back when the worm cannot follow; under the
// plain control rules the worm lets go once its turn is over.
void tick_bungee(Worm& worm, MatchDelivery& delivery);

// The walking keys swing the worm, up and down pull its stretch.
void bungee_keys(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
