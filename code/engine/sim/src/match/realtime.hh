// SPDX-License-Identifier: GPL-3.0-or-later
// Realtime play's hooks in the manager's turn (wh/sim/state/realtime.h).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/command.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/realtime.hh>

#include <cstdint>

namespace wh::sim {

// Whether the match plays by a realtime rule, by the race mode, by one of
// the hidden modes (the hidden move mode, the move, aim and fire mode, the
// move and shoot mode), and by the move and shoot mode, whose hidden move
// takes shots.
[[nodiscard]] bool realtime_active(const MatchState& match);
[[nodiscard]] bool realtime_race(const MatchState& match);
[[nodiscard]] bool realtime_hidden(const MatchState& match);
[[nodiscard]] bool hidden_shots(const MatchState& match);

// Whether the race itself is under way, rather than a placement turn.
[[nodiscard]] bool race_turn(const MatchState& match);
void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);

// Whether a turn of the hidden modes is under way, one that is not of
// placing worms, in any phase; and whether it is in its move.
[[nodiscard]] bool hidden_turn(const MatchState& match);
[[nodiscard]] bool move_phase(const MatchState& match);

// The end of the holder's turn's start under the rule: every other
// team still in play gets its next worm (message 67), its turn's start (52)
// and its started notice (56), as the holder did. Not while worms are being
// placed. Nothing without the rule.
void start_realtime_turns(Manager& manager, MatchDelivery& delivery);

// The holder's turn's end under the rule: each team the rule
// started hears 55, 57 and 61 after the holder. Nothing without the rule.
void end_realtime_turns(MatchDelivery& delivery);

// A draw for what team `team`'s own worms do: under the rule from the team's
// generator, with the frame mixed in as the match's is; else, and for a team
// past the six, the match's own draw.
std::uint32_t draw_team_random(MatchState& match, std::uint32_t team);

// The race's finish, each frame of the manager's update under the
// race mode with a finish: each team's first living worm in it is noted with
// the frame; the first to reach it wins and every other team is out.
void finish_race(MatchState& match);

// Whether the manager's turn stays as it is whatever a team's worm does (a
// used weapon, its loss of control or its hurt, the end-turn key, and in a
// race the turn's time): in a race or hidden turn, not during placement.
[[nodiscard]] bool realtime_keeps_turn(const MatchState& match);

// Whether a hidden move refuses `command`: a fire key, or the jump key of a
// flung worm under the scheme's super-weapon rope rolls, that would use a
// weapon of any team's worm other than the moving tools; under the move and
// shoot mode, only one that would use the super sheep, the aqua sheep, the
// low gravity or the fast walk. Never while the instant replay plays.
[[nodiscard]] bool hidden_move_refuses(const MatchState& match, const Command& command);

// What a hidden turn does with a player's command before the manager hears
// it. In the move it refuses what hidden_move_refuses does, and the team's
// worm beeps, as WA's own refusals do. In the aim a walk key turns
// the worm instead, the jump keys, the walking shot's and the swim's keys,
// the detonator and the worm select are refused, and a fire key that would
// use a weapon other than the moving tools is held with its frame (another
// is refused), its release after it too; once the team holds its press, its
// other keys are refused. In the look and the fire every player's key is
// refused. Whether the manager does not hear it. Never while the instant
// replay plays.
bool refused_in_hidden_move(MatchStage& stage, MatchState& match, const Command& command);

// A weapon put away (message 74) in the move and shoot mode's
// move: when the weapon starts a retreat and the scheme's shots do not keep
// the turn, its team's retreat is pending, its time the weapon's
// (weapon_retreat_ms) after the scheme's, by its worm's state; once only.
void start_hidden_retreat(MatchState& match, const WeaponPutAway& put_away);

// Each frame of the manager's update in a hidden move: each team's
// pending retreat starts once its worm in play is done with the shot, and
// the team's weapon choice closes (message 70); a running one counts its
// frames down, and at its end the team's worm is done (message 53), as
// run_turn's retreat does.
void run_hidden_retreats(MatchDelivery& delivery);

// Whether team `team`'s retreat has begun in the move and shoot mode's move:
// its weapon choice is refused (message 51), as WA's retreat refuses the
// holder's.
[[nodiscard]] bool hidden_retreat_begun(const MatchState& match, std::int32_t team);

// A crate team `team`'s worm touched in a hidden move: claimed for the team
// with the frame, unless the team has claimed it before.
void claim_crate(MatchState& match, ObjectId crate, std::uint32_t team);

// Each frame of the manager's update in a hidden move: each
// playing team's mark (MoveMark) of its worm in play, renewed with the frame
// when the worm is somewhere new.
void track_hidden_moves(MatchState& match);

// As a hidden move's turn ends, before its messages: each claimed
// crate goes to the team whose claim came first, a frame's claims by the
// move's order of ties, and its worm in play takes it (take_claimed_crate);
// a team whose worm is out of the match claims nothing. Then the claims are
// gone. Nothing outside a hidden move.
void give_claimed_crates(MatchDelivery& delivery);

// As a hidden move's or an aim's time runs out under the move,
// aim and fire mode: the move's end gives out its crates
// (give_claimed_crates) and moves its worms apart (move_worms_apart), and the
// look starts; the aim's end starts the fire. Whether it did: under the
// hidden move mode it does nothing, and the turn ends.
bool next_hidden_phase(MatchDelivery& delivery);

// Each frame of the manager's update in a hidden turn's look or
// fire: the look's frames run out into the aim, its clock set to the turn's
// time again; the fire gives each team's held keys due on its frame, in team
// order, as the team's player's keys. Whether the fire is over: every held
// key given and FIRE_SETTLE_FRAMES gone by since the last, no team's shot
// under way and the match still; or FIRE_MOST_FRAMES gone by.
bool run_hidden_phase(ManagerTurnBlock& turn, MatchDelivery& delivery);

// Once a turn's end is over under the hidden move mode: each marked worm
// still in the match, the latest to arrive first and on one frame the later
// in the order of ties, that overlaps another worm moves to the nearest
// point within 16 pixels where it overlaps none and nothing stops it, or
// stays. Then the marks and the order are gone.
void move_worms_apart(MatchState& match);

}  // namespace wh::sim
