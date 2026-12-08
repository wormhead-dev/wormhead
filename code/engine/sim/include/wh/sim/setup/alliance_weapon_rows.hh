// SPDX-License-Identifier: GPL-3.0-or-later
// Each alliance's starting weapons
// (ammunition and delays per weapon kind) from the scheme, the built-in
// scheme's resource, the stocked weapons and the team weapons.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

namespace wh::sim::setup {

// The delays are the scheme's for every alliance; each alliance in use
// starts its ammunition from its stocked weapons, then its first team in
// roster order adds the scheme's ammunition and its team weapon's bonus,
// and each later team of it only the bonus (anti- stockpiling skips the
// teams after the first game). Counts this game in. WA.exe's special-slot
// list is empty in a process that has not hosted a WormNET game, and its 22
// slot records are zero; both are taken as such.
void rebuild_alliance_weapon_rows(const MatchRequest& request, PreMatch& match);

}  // namespace wh::sim::setup
