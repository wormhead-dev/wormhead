// SPDX-License-Identifier: GPL-3.0-or-later
// What the recording's reader does to the settings after the land is built
// (mode 4): the map's border, then the team flags' last pass.
#pragma once

#include <wh/sim/setup/pre_match.hh>

namespace wh::sim::setup {

// What the map stage stores once the land is built.
struct MapChoice {
    bool indestructible_border = false;  // the map header's border flag

    friend bool operator==(const MapChoice&, const MapChoice&) = default;
};

// SettingsBlock::indestructible_border from the map, then fix_team_flags.
void finish_settings(const MapChoice& map, PreMatch& match);

// The Nuclear Bomb's delay of 99 for the recordings that had it, and the
// launch flags and the weapon-drop flag (SettingsBlock::launch_flags,
// SettingsBlock::weapon_drop_flags_hidden), each from the version the
// recording's participants played (the local one's when it is known).
void fix_team_flags(PreMatch& match);

}  // namespace wh::sim::setup
