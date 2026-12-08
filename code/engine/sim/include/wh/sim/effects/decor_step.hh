// SPDX-License-Identifier: GPL-3.0-or-later
// How the landscape decor moves a frame.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/decor.hh>

namespace wh::sim {

// The decor's frame, a frame: the sprite animates by its frame
// step, drifts by its own drift and ten times its wind, and comes back on
// the far side once it is 128 px past either of the map's sides; its wind
// eases toward its target.
void step_decor(DecorBlock& block, math::Fixed map_left, math::Fixed map_right);

}  // namespace wh::sim
