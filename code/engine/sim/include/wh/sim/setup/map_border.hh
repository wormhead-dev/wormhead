// SPDX-License-Identifier: GPL-3.0-or-later
// The map's indestructible border, painted into the collision mask when the
// match is set up.
#pragma once

#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/settings_block.hh>

namespace wh::sim::setup {

// The map border with the map border: with settings
// SettingsBlock::indestructible_border (the map has an indestructible border)
// an 8-pixel solid strip along all four edges, the clip moved inside them, and
// the border latched in (setup.has_border); otherwise, on a map whose land.dat
// has a border, the top strip alone, the latch left as it is. The strips' art
// in the two picture layers is drawing and stays out.
void apply_map_border(const SettingsBlock& settings, MatchSetup& setup, Landscape& landscape);

}  // namespace wh::sim::setup
