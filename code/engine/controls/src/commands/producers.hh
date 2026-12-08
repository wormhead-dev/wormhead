// SPDX-License-Identifier: GPL-3.0-or-later
// The producers a team runs on message PRODUCE_INPUT, one file each, in WA.exe's order.
#pragma once

#include <commands/produce_context.hh>

#include <wh/sim/state/team.hh>

#include <cstdint>

namespace wh::controls {

// The gates, then the others.
void produce_team(ProduceContext& context, const sim::Team& team, TeamInput& input);

// Detonation and steering while a shot of the team flies.
void produce_held(ProduceContext& context, const sim::Team& team, TeamInput& input);

// The weapon panel.
void produce_panel(ProduceContext& context, const sim::Team& team, TeamInput& input);

// An away player's turn, and a weapon to choose again.
void produce_automatic(ProduceContext& context, const sim::Team& team, TeamInput& input);

// The cursor and the keys of weapons aimed with it.
void produce_cursor(ProduceContext& context, const sim::Team& team, TeamInput& input);

// The weapon keys and the worm's keys while the team has the keyboard.
void produce_active_worm(ProduceContext& context, const sim::Team& team, TeamInput& input);

// The weapon groups, the fuse, the count and the bounce.
void produce_weapon_keys(ProduceContext& context, const sim::Team& team);

// The worm's own keys.
void produce_worm_keys(ProduceContext& context, const sim::Team& team, TeamInput& input, bool hold_movement);

// Command 51 for a player's choice.
void select_weapon(ProduceContext& context, const sim::Team& team, sim::Weapon weapon);

// A weapon's status reset, the input part: the team's latches and requests are
// cleared, and a Space press is taken while another part has the keyboard.
void reset_latches(ProduceContext& context, TeamInput& input);

}  // namespace wh::controls
