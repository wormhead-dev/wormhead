// SPDX-License-Identifier: GPL-3.0-or-later
// What the machine playing a match tells each step besides its commands: the
// keys WA.exe reads inside the step and the engine's queue. WA.exe takes a
// key only when this machine's sound allows it (a team's turn voice, the
// replay's own sound), so the machine reports each key as taken or not at
// the place WA.exe asks. They change only the instant replay, which is this
// machine's alone; and where the machine's input moved the cursor, which
// changes only the camera.
#pragma once

#include <wh/sim/state/match_cursor.hh>

#include <array>
#include <cstddef>
#include <optional>

namespace wh::sim {

// In a match over a network, the session's view of each participant ('s slots
// 6 and 7), which the manager reads during the step.
struct SessionPeers {
    static constexpr std::size_t SLOTS = 13;
    // The participant is still in the session (its status -1 or more).
    std::array<bool, SLOTS> present{};
    // It still plays (status 1).
    std::array<bool, SLOTS> playing{};

    friend bool operator==(const SessionPeers&, const SessionPeers&) = default;
};

struct LocalInput {
    // R (input action 47) asks for the turn's instant replay, taken by the
    // team whose turn it is once its turn voice is over...
    bool team_replay_key = false;
    // ...or by the manager once the turn has its snapshot, when the replay's
    // sound is not playing.
    bool manager_replay_key = false;
    // While a replay plays, Space (action 53) ends its slow motion, taken by
    // the manager while the replay's sound is the first one playing.
    bool skip_key = false;
    // Space ended the replay's slow motion between the steps, as the engine's
    // keys do on a displayed frame: the step finds the flag set.
    bool slowdown_ended = false;
    // The engine's queue is empty after the step's commands: a replay that
    // is playing has played them all and ends at the sync point.
    bool queue_drained = true;
    // The display's ticks since the last step: message PRESENTATION, which WA.exe's
    // display sends the manager once a display tick, once
    // a step when a match plays at its own speed. Most objects only draw on
    // it, but a worm idle with its turn for 500 frames whose tags have faded
    // calls out on it and starts its idle count over, which the stream holds:
    // a WA.exe quirk by which the checksum depends on the display's pace, like
    // the draw-time rope leak.
    std::int32_t display_ticks = 1;
    // The engine takes no frame of its own once the step's commands are
    // played: a played recording whose round's end has begun
    // (the engine's step sends no message FRAME while the round's end is held and
    // its phase is 4).
    bool engine_frame_held = false;
    // Where this machine's input left the cursor between the steps, when the
    // machine keeps one (the pointer's and the keys' moves, and
    // the team's cursor and weapon commands): the step starts from it.
    // The match's own moves are in it already. A recording carries the moves
    // in its steps' takeovers instead.
    std::optional<MatchCursor> cursor{};
    // The session's view of the participants, in a match over a network.
    SessionPeers peers{};
    // Over a network the engine's own dispatch of the step's command at this
    // index ends the step: a peer's sync checksum that differs from this
    // machine's, or a command that comes where that checksum is missing. The
    // match doesn't hear the command. The step returns after it with no
    // frame, as the engine's step does, and the engine drops the commands
    // after it.
    std::optional<std::size_t> ends_after{};

    friend bool operator==(const LocalInput&, const LocalInput&) = default;
};

}  // namespace wh::sim
