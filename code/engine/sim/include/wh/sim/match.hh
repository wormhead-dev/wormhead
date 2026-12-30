// SPDX-License-Identifier: GPL-3.0-or-later
// One step of a match, the way WA.exe's engine runs it: the step's
// commands go to the manager one by one, the frame runs, and the step
// ends by squeezing every list and moving the frame counter on. The
// order of work inside is the stage's (stage.hh).
#pragma once

#include <wh/sim/command.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace wh::sim {

// The engine's own look at a command, once the step has done everything the
// commands before it ask: over a network it compares a peer's sync checksum
// there. False ends the step at the command: the match doesn't hear it, and
// the step returns after it with no frame.
using TakesCommand = std::function<bool(const Command&)>;

// Runs one engine step: the commands up to and including the first frame
// command, each handed to the manager, then the frame itself when no frame
// command came; then every child list and world list loses its empty slots,
// the frame counter moves on, and the sync point follows. A played peer's
// report (command 112) ends WA.exe's step there, with no frame and none of
// that. Returns how many of `commands` the step took: the rest are the
// engine's next step. `input` is what
// this machine's keys and queue say during the step, and the display's ticks
// before it (message PRESENTATION, LocalInput::display_ticks). `observer`, if given,
// hears every delivery of the step as it happens (match_observer.hh). `takes`,
// if given, is the engine's own look at each command as the step comes to it.
std::size_t step(MatchState& state, std::span<const Command> commands, const LocalInput& input = {},
                 MatchObserver* observer = nullptr, const TakesCommand& takes = {});

// The manager's part of message PRODUCE_INPUT, which the engine sends before each frame
// of a live match and each frame it runs itself between a played recording's
// turns (the sync point):
// - over a network, while a team of this machine's player has a worm in
//   play, a quit (command 43) for each team still in whose player no longer
//   plays (`peers`) and has not reached its round's end;
// - a weapon drop that wants message ANNOUNCE while its crate falls: a
//   recording made online marks the next step to send it; otherwise the
//   manager adds command 23 to the engine's queue.
std::vector<Command> produce_input(MatchState& state, const SessionPeers& peers = {});

// Before a step whose commands were recorded (a recorded match played back
// through wh-sim, step by step): what message PRODUCE_INPUT changes in the match, if the
// engine sends it before this step: a live match before every step, a played
// online recording between turns and at its end, a played offline one
// never. The commands it makes are among the recorded ones already.
void before_recorded_step(MatchState& state);

// The water rise as the engine's end of the round begins: from
// logic version 77 the manager hears message ROUND_END_BEGINS (a worm still owed its
// placement takes it). A peer's command 22 that the manager takes begins it
// inside step; the round's end, which the engine's frame record runs after each
// engine frame once the manager has seen the round over, is the driver's to
// call this for, as it keeps the engine's phase
// (LocalInput::engine_frame_held).
void begin_round_end(MatchState& state, MatchObserver* observer = nullptr);

// As the engine's pump reads a recording: from container format 12, a command
// 12 {word, 32} is a player quitting, command 119 {player, word & 0xFFFFFF},
// when the player (the word's top byte) is one of the recording's but not the
// host, and a peer of build 57 to 72 is involved: the host for player 0, else
// the first player. The player, or nothing when the command stays a command
// 12.
std::optional<std::int32_t> pumped_quit(MatchState& state, std::int32_t first_word, std::int32_t second_word);

// The same, as the active team's commands reads the host's command 12 over
// a network, with no format to gate it: the player quitting, or nothing.
std::optional<std::int32_t> quit_in_timing_report(MatchState& state, std::int32_t first_word, std::int32_t second_word);

// Over a network the engine takes a peer's control commands itself, before
// any step (the recorded commands and the active team's commands), with what a played recording's step does with them:
// - command 6: the player has reached its round's end;
void peer_reached_end(MatchState& state, std::int32_t player);
// - command 13: its report, live;
void peer_reported(MatchState& state, std::int32_t player, PeerReportCode code);
// - command 109: it leaves for `reason`, as the command carries it.
void peer_left(MatchState& state, std::int32_t player, LeaveReason reason);

}  // namespace wh::sim
