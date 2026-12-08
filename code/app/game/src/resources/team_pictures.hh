// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/renderer/art/hud_art.hh>
#include <wh/sim/state/settings_block.hh>

#include <vector>

namespace wh::game {

// Each team's own flag and gravestone as the match's settings hold them,
// copied there from its team file, in the teams' order: for the art's
// builder. They view `settings`, which must outlive them.
[[nodiscard]] std::vector<renderer::TeamPictures> team_pictures(const sim::SettingsBlock& settings);

}  // namespace wh::game
