// SPDX-License-Identifier: GPL-3.0-or-later
// The instant replay's start on the match: the reload
// puts the match back to the snapshot the turn took at a sync point. A live
// engine calls it for the replay, with the landscape put back first and its
// own fields after. In a match by WORMHEAD's own rules it calls the rewind.
#pragma once

#include <wh/sim/match_observer.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/state_stream.hh>

#include <optional>

namespace wh::sim {

// Reads `snapshot` (write_state's image of the match at the sync point) the way the
// reload does and keeps the rest of `match`: its setup, landscape and its undo, spawn
// keys and the state outside the stream; the simultaneous side state comes from the
// snapshot beside the stream. Then, as the reload does, the teams with a
// worm in play are counted again and the camera's focus level is 14. What the match
// counts of its objects outside the stream (the drowning worms, the crates on the
// map, the weight of the shots in flight) loses the old objects and gains the new
// ones: a crate collected since the snapshot is on the map again. The entities and
// teams come new from the stream, with none of their state outside it, so the
// collision cache and the registries of mines and fires by object start over. On an
// image that does not read, `match` is left as it was and the error comes back.
std::optional<StateLoadError> reload(MatchState& match, const StateImage& snapshot);

// Goes back to `snapshot`, a copy of the match as the sync point left it, for the
// instant replay of a match by WORMHEAD's own rules (plays_wormhead_rules). The
// reload above leaves the rest of the state outside the stream as the turn left it,
// because the original game does. By WORMHEAD's own rules, which the original can't
// play, that isn't enough: the sync point can come while the standings still move
// (the Immediate turn end) or while other worms wait with their turns (simultaneous
// turns), so the turn would not play again as it did, and the match would go on as
// another one than its recording plays. So all of the match goes back here, the
// objects with their old ids. Only the replay's own state stays, the hand-shake with
// the engine and the log of the turn's commands, and what was noted of the match
// (unported, deviations). The camera's focus level is 14, as after the reload.
void rewind(MatchState& match, const MatchState& snapshot);

// What the reloaded objects start as WA.exe builds them from the stream, told
// to `observer`: each projectile whose shot has a loop in flight starts it
// again (the projectile's read ends), heard from the shot at
// priority 4, as a fired shot does. WA.exe builds an object after its
// children (the base constructor reads them first), so the sounds start in
// that order. The caller tells this after it has stopped the old objects'
// sounds, which the reload's destruction of the old tree does in WA.exe.
void restart_reloaded_sounds(MatchState& match, MatchObserver* observer);

}  // namespace wh::sim
