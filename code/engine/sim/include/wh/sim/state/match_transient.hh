// SPDX-License-Identifier: GPL-3.0-or-later
// State WA.exe keeps outside the sync stream that still changes how a match
// plays: counters that reset within a few frames, the collision test's cache,
// the standings' moves and the line queue. WA.exe's instant
// replay does not restore most of them; they are part of the state wh-sim
// steps, and the comparisons with WA.exe read and check them apart from the
// stream.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/math/random.hh>
#include <wh/sim/command.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/camera_focus.hh>
#include <wh/sim/state/match_cursor.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

// The last entity the collision test checked its broad phase for.
// While the same entity tests again from the same place, the other
// entities' broad-phase flags are reused, even when one of them has moved
// since.
struct CollisionCache {
    ObjectId entity = NO_OBJECT;
    std::uint32_t shape = 0;
    std::uint32_t collides_with = 0;
    math::Fixed x;
    math::Fixed y;

    friend bool operator==(const CollisionCache&, const CollisionCache&) = default;
};

// Where a standings list's drop is: its bottom entry falls, then bounces
// until it settles and leaves the list.
enum class DropState : std::int32_t {
    NONE = 0,
    FALLING = 1,
    BOUNCING = 2,
};

// One list of the standings: the alliances, or one alliance's teams, top to
// bottom, with the swap and the drop it may be making. Health sorts the
// list: when a pair is out of order the two swap places over 16 frames, and
// the bottom entry, once its team is out, drops off and leaves the list. The
// turn's end waits for both.
struct StandingsList {
    std::int32_t count = 0;
    // The entries: an alliance's place in Standings::alliances, or a team
    // number. Entries from `count` on are 0.
    std::array<std::int32_t, 6> entries{};
    std::int32_t swap_index = -1;    // the upper entry of the swap, -1 for none
    std::int32_t swap_progress = 0;  // 16.16, 0xF5C a frame
    DropState drop_state = DropState::NONE;
    std::int32_t drop_index = -1;
    std::int32_t drop_progress = 0;  // 16.16 of the fall
    std::int32_t drop_velocity = 0;  // 16.16 a frame, +0x20C a frame
    // Set once the list is built: a landed entry leaves at once instead of
    // bouncing.
    std::int32_t skip_bounce = 0;

    friend bool operator==(const StandingsList&, const StandingsList&) = default;
};

// The standings, which WA.exe draws as the team panel: one list of
// alliances, each with its list of teams, in roster order at the start.
struct Standings {
    StandingsList alliances;
    // Per alliance in the order the roster first names them: the alliance
    // and its teams.
    std::array<std::int32_t, 6> alliance_of{};
    std::array<StandingsList, 6> teams{};

    friend bool operator==(const Standings&, const Standings&) = default;
};

// Where the line queue's shown line is: none shown, fading in,
// held, or fading out.
enum class LineState : std::uint32_t {
    NONE = 0,
    FADING_IN = 1,
    HOLDING = 2,
    FADING_OUT = 3,
};

// The line queue, which WA.exe draws as the message board at
// the top of the screen: a ring of 20 lines, each faded in, held and faded
// out in turn. The turn's end waits for it to empty, so the fade and the
// hold are the turn's timing. The lines' words go to the frontend in
// LineQueued; their text and icons are drawing.
struct LineQueue {
    std::uint32_t head = 0;      // The next line written, modulo 20
    std::uint32_t tail = 0;      // The line shown
    LineState state = LineState::NONE;
    std::uint32_t hold_ms = 0;
    std::int32_t fade = 0;       // 16.16, 0x4CCC a frame
    // Per line: a line of a negative kind is held three times as long.
    std::array<std::uint32_t, 20> long_hold{};

    friend bool operator==(const LineQueue&, const LineQueue&) = default;
};

// The turn's hand-shake with the match engine's sync points and its instant
// replay. The manager sets and clears them; the engine reads them
// between steps: a ready turn takes a snapshot and a checksum, and a
// requested replay reloads that snapshot.
struct TurnSync {
    std::uint32_t computer_turn = 0;    // The team whose turn it is has no player; no snapshot
    std::uint32_t snapshot_frame = 0;   // The frame of the last snapshot
    std::uint32_t ready = 0;            // The turn's worm has acted; take a snapshot
    std::uint32_t snapshot_taken = 0;
    std::uint32_t replay_requested = 0;
    std::uint32_t replaying = 0;
    std::uint32_t replay_slowdown_over = 0;

    friend bool operator==(const TurnSync&, const TurnSync&) = default;
};

// The engine's count of its own frames, as commands 0 and 2 keep it while
// the step takes its commands: a command 0 says a turn ended, and one taken
// with no team's worm with a player in play (as the step's earlier commands
// left it) before the engine ran a frame of its own queues a frame command at the end of the engine's queue. The engine's
// queue is its frontend's (a played recording's feed), which adds those
// frames after the step and counts the frames it runs itself.
struct EngineFrames {
    // The frames the engine ran itself since the turn ended, counted up,
    // then down from -1 once a command 0 said it ended.
    std::int32_t own = 0;
    // The frame commands the step's commands 0 queued.
    std::int32_t queued = 0;

    friend bool operator==(const EngineFrames&, const EngineFrames&) = default;
};

// A command the instant replay's log keeps, and where its entry starts in
// the ring.
struct LoggedCommand {
    std::int32_t offset = 0;
    Command command;

    friend bool operator==(const LoggedCommand&, const LoggedCommand&) = default;
};

// The instant replay's log of commands (a ring of 0x10000 bytes): from the
// turn's snapshot on, every command the manager takes goes into it, an
// entry 12 bytes plus its payload rounded up to dwords.
// A log more than 95 percent full drops the
// snapshot. The engine plays the entries again for the replay
// (the engine's step loop).
struct ReplayLog {
    static constexpr std::int32_t CAPACITY = 0x10000;
    std::int32_t write = 0;  // Where the next entry goes
    std::int32_t read = 0;   // The oldest entry not yet replayed
    // The entries, oldest first: the ring's contents.
    std::vector<LoggedCommand> entries;

    friend bool operator==(const ReplayLog&, const ReplayLog&) = default;
};

// The teams with a worm in play, kept by
// the active worm for the engine's pacing.
struct ActiveTeams {
    std::int32_t count = 0;
    std::int32_t with_player = 0;
    std::int32_t local = 0;           // Their player is this machine's
    std::int32_t remote = 0;
    std::int32_t last_team = 0;
    std::int32_t last_player = 0;

    friend bool operator==(const ActiveTeams&, const ActiveTeams&) = default;
};

inline constexpr std::size_t PARTICIPANT_SLOTS = 13;

// A player's mark in the host election: it cannot host, it is gone, it may
// host, it hosts, or it was elected the host.
enum class HostMark : std::int32_t {
    CANNOT_HOST = -2,
    GONE = -1,
    CANDIDATE = 0,
    HOSTS = 1,
    ELECTED = 2,
};

// Whether the engine assumes the host left and the match is ending: ASSUMED
// while it does, RULED_OUT once that cannot be.
enum class EndAssumption : std::int8_t {
    RULED_OUT = -1,
    NONE = 0,
    ASSUMED = 1,
};

// The players of a recording as the engine keeps them while it plays: why
// each left (commands 13 and 109), whether it still counts as in the match,
// whether its leaving was noted (command 6), and the marks of the host
// election their leaving runs. A team whose player is out surrenders when
// the round ends.
struct PlayerPresence {
    // Why it left, NONE while it plays.
    std::array<LeaveReason, PARTICIPANT_SLOTS> left_reason{};
    std::array<std::uint8_t, PARTICIPANT_SLOTS> in_match{};
    // Whether the player is still connected; its leaving for any reason from
    // 1 to 12 but 6, 9 and 10 clears it, and command 119 reads it.
    std::array<std::uint8_t, PARTICIPANT_SLOTS> connected{};
    std::array<std::uint8_t, PARTICIPANT_SLOTS> leave_noted{};
    std::array<HostMark, PARTICIPANT_SLOTS> host_marks{};
    // Settings SettingsBlock::local_participant: the host, negative for none.
    std::int8_t host = -1;
    // Before container format 17 a played recording's engine may keep a
    // team's quit (command 43) for later: the teams waiting, then the last
    // team queued (the queue is played up to it before the next command).
    std::array<std::uint8_t, 6> quit_waiting{};
    std::int8_t quit_queue_end = 0;
    // Whether the engine assumes the host left and the match is ending;
    // then the players' presence before the assumption, restored when it
    // no longer fits.
    EndAssumption end_assumed = EndAssumption::NONE;
    std::array<std::uint8_t, PARTICIPANT_SLOTS> in_match_before{};
    // The frame the assumption was last given up, -1 before.
    std::int32_t assumption_dropped_frame = -1;

    friend bool operator==(const PlayerPresence&, const PlayerPresence&) = default;
};

struct MatchTransient {
    // Like the physics countdown, re-armed to 12 while something moves;
    // the turn's loss of control waits for it.
    std::int32_t lose_control_timer = 0;
    // The worms that have started to drown and are still in the match
    // (counted on entering state DROWNING, uncounted when they go).
    std::int32_t drowning_worms = 0;
    // The instant replay is wanted whatever the turn's kills and damage;
    // set when a worm skims the water.
    std::uint32_t replay_wanted = 0;
    // A team whose reaction the manager speaks next frame.
    std::int32_t queued_team_reaction = 0;
    // The next step's start also sends the manager message ANNOUNCE.
    std::uint8_t announce_pending = 0;
    // A byte WA.exe keeps for the process rather than in the match's data:
    // the scheme's anti-lock aim has levelled the worms' aim since the last
    // turn.
    std::uint8_t aim_levelled = 0;
    // Sudden death has begun; from then
    // SettingsBlock::worm_select_until_sudden_death takes the worm select away.
    std::uint32_t sudden_death_begun = 0;
    // Crates on the map; past the scheme's limit no more fall.
    std::int32_t crate_count = 0;
    // What the weapons' objects in flight weigh: 7 a projectile, 2 a
    // type-16 entity. A launcher fires only while the load stays at or
    // under 700.
    std::int32_t weapon_load = 0;
    // Fires lit, +1 a fire; each fire keeps its low byte to be drawn by.
    std::uint32_t fires_lit = 0;
    // The placement generator (and inline in the worm constructor and the
    // mines and drums), seeded with SettingsBlock::match_seed by
    // the match's reset. The effects' generator beside it
    // is left out until a port draws it.
    math::Lcg placement_random{0};
    // The mines the match keeps, by their registry slot
    // (MineBlock::registry_slot), the scheme's max_mines of them. A mine
    // leaves its slot as it goes.
    std::vector<ObjectId> mines;
    // The fires the match keeps, by their registry slot
    // (FireBlock::registry_slot), the scheme's max_fires of them.
    std::vector<ObjectId> fires;
    CollisionCache collision_cache;
    // Where the camera is wanted (match/camera);
    // read only by a frontend.
    CameraFocus camera_focus;
    // The cursor, where a team's frame has the camera look after
    // message AIM_POSITION. The match's start puts it in the map's middle; message AIM_POSITION
    // and message SET_TARGET's Teleport place it, a weapon aimed with it puts it over
    // the worm, and the Girder and the Bridge kit keep it where their picture
    // fits. Between the steps this machine's input moves it
    // (LocalInput::cursor).
    MatchCursor cursor;
    Standings standings;
    LineQueue lines;
    TurnSync sync;
    EngineFrames engine_frames;
    ReplayLog replay_log;
    ActiveTeams active_teams;
    PlayerPresence presence;
    // A hidden move's private copy on this machine: only a local player's
    // teams move here; the shared merged replay has false.
    bool realtime_private = false;

    friend bool operator==(const MatchTransient&, const MatchTransient&) = default;
};

}  // namespace wh::sim
