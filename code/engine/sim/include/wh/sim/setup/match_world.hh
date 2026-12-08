// SPDX-License-Identifier: GPL-3.0-or-later
// The match world, S1 to S2 of docs/design/setup.md: what
// the world's construction does from its settings block up to
// the setup's last pass, as far as the simulation sees it.
#pragma once

#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/game_data.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/land_facts.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/settings_block.hh>

#include <expected>

namespace wh::sim::setup {

// From the settings block the world's construction starts from (S1), the land.dat
// it names, the game data and the host:
// - the landscape's load: a recording played
// (SettingsBlock::plays_recording) has no local player,
// SettingsBlock::local_player = 12;
// - the match's start, its simulation part:
// the match's data cleared (the match data's start and
// set nothing the simulation reads), the display flag (from the host),
// the compatibility flags, the landscape with land.dat's border and the
// map's width, the landscape's own collision shape (subtype 1) beside the
// game data's shapes and sprite timings, and the spawn keys.
// The result's settings are that block with the playback store and its state
// is the world as the setup's last pass finds it (S2).
// Stops with LEGACY_MANAGER at logic version -2, whose legacy object
// is not ported.
[[nodiscard]] std::expected<BuiltMatch, SetupStop> init_match_world(const SettingsBlock& launch, const LandFacts& land,
                                                                    const GameData& data, const HostSwitches& host);

}  // namespace wh::sim::setup
