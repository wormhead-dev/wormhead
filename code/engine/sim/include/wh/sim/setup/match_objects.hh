// SPDX-License-Identifier: GPL-3.0-or-later
// S3 to S4 of the match setup (docs/design/setup.md, 2.1 step 6): the
// tree of objects, built as the setup's last pass builds it from its call
// of the manager's construction to its return.
#pragma once

#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <expected>

namespace wh::sim::setup {

// The manager's construction and the rest of the setup's last pass, on a
// match whose state is the setup's last pass's at that call (S3) and whose
// tree is empty. The tree in the manager's construction's order:
// the manager, the landscape entity, the projectiles' listener with the
// scheme's mines and oil drums under it, the teams with their worms, the
// effects' and fires' listeners and, on a map without a border, the decor
// under its listener. The mines and drums take spawn keys, the keys are
// thinned to one per worm and each worm takes one, drawing from the placement
// generator; with too few keys the worms wait to be placed by hand. Then
// the turn block, the scheduler's cursors and the placement wait, and the
// frame-time scale the stream ends with (the start state's writer). The
// settings block is not changed.
//
// Refuses, before building anything:
// - LEGACY_MANAGER: logic version -2's derived manager;
// - STREAM_LAYOUT: a logic version older than first_stream_version.
// Stops with the match half built on UNPORTED: a worm with no spawn key
// left, which WA.exe places by a landscape search; only a team
// without a player gets there, and the pre-match refuses computer teams.
//
// Not reproduced, being drawing, sound or the engine's own: the HUD texts
// and the worms', the particle and sound listeners (kinds 13 and 14, which
// write nothing to the stream), the sound channel pools, the camera ceiling
// and two more of the engine's fields.
[[nodiscard]] std::expected<void, SetupStop> construct_objects(BuiltMatch& built);

}  // namespace wh::sim::setup
