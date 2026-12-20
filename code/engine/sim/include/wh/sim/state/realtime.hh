// SPDX-License-Identifier: GPL-3.0-or-later
// Realtime play (docs/plans/realtime.md): every team still in play takes its
// turn at the same time. It is a WORMHEAD rule: only a match under the
// WORMHEAD logic version with a realtime rule has it, and only wormhead's own
// match setup turns it on (enable_realtime), so no WA match and no recording
// ever does. Its state is kept outside WA's stream image; the match's
// checksum adds it (realtime_checksum) under the WORMHEAD logic version only.
//
// The manager keeps one team's turn as WA does, the holder's: it owns the
// wind, the turn's clock and the turn's end. When the holder's turn starts,
// every other team in play gets its next worm and its turn's start as the
// holder does; when the holder's turn ends, theirs end with it. A team takes only its own key commands
// (their first word is the team), so every team's worm moves on its own keys
// in the same frame. The placing of worms stays one team at a time.
//
// What a team's own worms do draws from the team's own generator (its voices,
// its idle animations, its rope's twang, the wind's push on it, its drill), so
// one team's moves never shift another team's draws: a team's worm moves the
// same whatever the others do. The match's own events (the wind, crates, the
// clock) keep the match's generator. Nothing the display's pace drives
// changes the match either, as every machine's match must step alike: a worm
// idle with its turn calls out on its frame, not on the display's tick.
//
// The race mode: no clock runs (the turn's and the round's time stand still),
// nothing ends the turn (the turn's time, a worm losing control or hurt, a
// used weapon, the end-turn key), and a used weapon starts no retreat. With a
// finish, the first team whose living worm stands in it wins: every other team
// is out at once (as a surrender leaves it), so WA's own round's end finds one
// alliance standing. Teams that reach it on the same frame are taken in team
// order. Each team's finishing frame is kept for the results.
//
// The hidden move mode, a battle royale turn's move (docs/plans/realtime.md,
// BR3a): every team moves at once, and nothing one team does reaches another
// team's worm, so each team's worm moves as it would alone. The turn's clock
// runs whatever any team does, and its time running out ends every
// team's turn; nothing else does (as in a race, and neither the holder's
// surrender nor its worm's death). Two teams' entities pass through each
// other and worms through crates; only the moving tools fire (the rope, the
// bungee, the parachute, the jet pack and the teleport), so the land stays as
// it is; mines go off for no worm; a crate a worm touches is only claimed,
// with the frame of the team's first touch, its contents left hidden. There
// is no instant replay, and no ready time: the clock starts with the move,
// whichever team's key comes first. The placing of worms keeps WA's turns.
// When the move ends (BR3c) each claimed crate goes to the team whose claim
// came first, its worm taking it as WA's pickup would; claims of one frame
// go by an order of the teams drawn from the match's generator at the move's
// start, and a team whose worm is out of the match claims nothing. Once the
// turns are over a team's worm that overlaps another worm, the later of the
// two to arrive where it stands, goes to the nearest place within 16 pixels
// that is clear of worms and land; the mines sense the worms again.
//
// The move, aim and fire mode, a battle royale turn of kind A
// (docs/plans/realtime.md, BR4b and BR4c): the turn is the hidden move, then
// three phases more. The look: for LOOK_FRAMES every team sees where the
// others went, and no key does anything. The aim: hidden as the move is,
// with the turn's time again; a team's worm may turn (a walk key turns it
// and moves it not), aim, choose a weapon and set it, but neither walk nor
// jump. Its fire key, for any weapon but the moving tools, is held, not
// used: the press and its release are kept with their frames counted from
// the press, and once a team holds its press no other key of the team does
// anything. The fire: every held key is given to its team's worm as the
// phase goes, the presses all on its first frame, in team order, and each
// release as many frames after as the player held the key; no player's key
// does anything. Once every held key is given, FIRE_SETTLE_FRAMES have gone
// by since the last, no team's shot is still under way and the match is
// still, or after FIRE_MOST_FRAMES whatever, the turn ends. The move's
// crates go to their claims, and its worms move apart, as the move ends.
//
// The move and shoot mode, a battle royale turn of kind B
// (docs/plans/realtime.md, BR4d): the turn is the hidden move with every
// weapon in it but the steered sheep (the super sheep and the aqua sheep,
// steered after their launch), the low gravity and the fast walk (as in the
// hidden move, they change the whole frame for the holder's team). A team's
// shots reach every other team: only two teams' worms pass through each
// other, and worms through crates. A team's weapon put away starts the
// team's own retreat as WA's turn's would: once its worm is done with the
// shot it keeps its keys for the weapon's retreat but chooses no weapon, and
// then its worm is done (message 53) and takes no key. The turn's clock goes on for the
// others, and its end ends the turn. Over a network each machine's copy
// shows its own teams' moves and shots alone, and the merged run is the
// turn: the front end plays it as the turn's replay.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/stage/object_id.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim {

struct MatchState;

enum class RealtimeMode : std::uint8_t {
    RACE,           // every team moves at once, with no clock and no turn's end
    HIDDEN_MOVE,    // every team moves at once, apart, until the turn's time runs out
    MOVE_AIM_FIRE,   // the hidden move, a look, a hidden aim, and every held shot fired at once
    MOVE_AND_SHOOT,  // the hidden move with the weapons, every team's shots reaching the others
};

// The phase of a turn of the move, aim and fire mode; the hidden move mode's
// turn is all MOVE.
enum class HiddenPhase : std::uint8_t {
    MOVE,  // the hidden move
    LOOK,  // every team sees where the others went
    AIM,   // hidden: the worms aim, and their fire keys are held
    FIRE,  // the held keys are given, every team's at once
};

// The look's frames: two seconds.
inline constexpr std::uint32_t LOOK_FRAMES = 100;
// The fire's frames after the last held key before its turn may end, and
// its most frames: fifteen seconds.
inline constexpr std::uint32_t FIRE_SETTLE_FRAMES = 50;
inline constexpr std::uint32_t FIRE_MOST_FRAMES = 750;

// A key a team's worm was given in the aim and holds for the fire (FIRE or
// FIRE_RELEASED), and its frame, counted from the team's press.
struct HeldKey {
    MessageId id = MessageId::FIRE;
    std::uint32_t at = 0;

    friend bool operator==(const HeldKey&, const HeldKey&) = default;
};

// Where a team's retreat is in a turn of the move and shoot mode: not begun,
// its weapon put away while its worm is still busy with the shot, running,
// or over.
enum class RetreatStage : std::uint8_t {
    NONE,
    PENDING,
    RUNNING,
    OVER
};

// A team's retreat in a turn of the move and shoot mode, and its time in
// milliseconds: all of it while pending, what is left while running.
struct HiddenRetreat {
    RetreatStage stage = RetreatStage::NONE;
    std::uint32_t ms = 0;

    friend bool operator==(const HiddenRetreat&, const HiddenRetreat&) = default;
};

// A race's finish: a rectangle of the map, in pixels, its left and top
// inside, its right and bottom outside.
struct FinishZone {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend bool operator==(const FinishZone&, const FinishZone&) = default;
};

// Whether the pixel (x, y) lies in the zone.
[[nodiscard]] constexpr bool contains(const FinishZone& zone, std::int32_t x, std::int32_t y) {
    return x >= zone.left && x < zone.right && y >= zone.top && y < zone.bottom;
}

// The realtime rule's options.
struct RealtimeRule {
    RealtimeMode mode = RealtimeMode::RACE;
    std::optional<FinishZone> finish{};

    friend bool operator==(const RealtimeRule&, const RealtimeRule&) = default;
};

inline constexpr std::size_t REALTIME_TEAM_SLOTS = 6;

// A crate a team's worm touched in a hidden move, and the match frame of the
// team's first touch.
struct CrateClaim {
    ObjectId crate;
    std::uint32_t team = 0;
    std::uint32_t frame = 0;

    friend bool operator==(const CrateClaim&, const CrateClaim&) = default;
};

// A team's worm in play in a hidden move (its slot, 1-based), where it stood
// when it last moved, in pixels, and the match frame then: the frame it
// arrived where it stands.
struct MoveMark {
    std::uint32_t worm = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint32_t frame = 0;

    friend bool operator==(const MoveMark&, const MoveMark&) = default;
};

// The rule, the teams whose turn it started beside the holder's (bit k - 1
// for team k), each team's generator,
// the match frame each team reached the finish on plus one (0 while it has
// not), the race's winner (0 while there is none), and the hidden move's
// crate claims, in the order they were made; the team first in the order
// its ties go by (0 outside a hidden move), and each team's mark (none for a
// team without a worm in play); the turn's phase and the frames it has run
// (the look's and the fire's), each team's held keys and the match frame of
// its press, and each team's retreat.
struct RealtimeState {
    RealtimeRule rule;
    std::uint8_t playing = 0;
    std::uint8_t choosing_worm = 0;  // eligible teams beside the holder, with the same bits as playing
    std::array<std::uint32_t, REALTIME_TEAM_SLOTS> team_random{};
    std::array<std::uint32_t, REALTIME_TEAM_SLOTS> finished{};
    std::uint32_t winner = 0;
    std::vector<CrateClaim> claims;
    std::uint8_t tie_first = 0;
    std::array<std::optional<MoveMark>, REALTIME_TEAM_SLOTS> marks{};
    HiddenPhase phase = HiddenPhase::MOVE;
    std::uint32_t phase_frames = 0;
    std::array<std::vector<HeldKey>, REALTIME_TEAM_SLOTS> held{};
    std::array<std::uint32_t, REALTIME_TEAM_SLOTS> held_from{};
    std::array<HiddenRetreat, REALTIME_TEAM_SLOTS> retreats{};

    friend bool operator==(const RealtimeState&, const RealtimeState&) = default;
};

// Turns realtime on for a match wormhead's own setup has set up at a WA
// logic version: the match moves to the WORMHEAD logic version, every team
// plays from the next turn's start, and each team's generator is seeded from
// the match's and the team's number.
void enable_realtime(MatchState& match, const RealtimeRule& rule);

// Whether team `team` takes its turn now: the manager's turn is its own, or
// the rule started it beside the holder's. Under no rule, only the holder.
[[nodiscard]] bool realtime_plays(const MatchState& match, std::uint32_t team);

// Whether the rule has started teams' turns beside the holder's: while it
// has, every team in play takes its keys in each step, from whichever
// machine its player is on.
[[nodiscard]] bool realtime_turn(const MatchState& match);

// Whether a team's worm may still be chosen. The holder uses the WA frame's
// flag; in simultaneous play each other team keeps its own.
[[nodiscard]] bool may_choose_worm(const MatchState& match, std::uint32_t team);

// Whether a hidden part of a turn is under way: under the hidden move mode,
// and the move and shoot mode, a team's turn that is not one of placing
// worms; under the move, aim and fire mode, its move and its aim. Over a network each machine plays its own
// copy of the match through it (wh-engine's HiddenMove).
[[nodiscard]] bool hidden_move(const MatchState& match);

// The players whose teams the rule has in play now, as bits (player k as
// bit k, for the players below 32); none while it has started no team
// beside the holder's.
[[nodiscard]] std::uint32_t realtime_players(const MatchState& match);

// The rule's part of the match's checksum (match_checksum.h): the hash of
// the rule, the teams it started, their generators, the finish and who
// reached it when, the hidden move's tie order and marks, the turn's phase
// and its frames, the held keys and their presses' frames, the retreats, and
// the crate claims; 0 without the rule.
[[nodiscard]] std::uint32_t realtime_checksum(const MatchState& match);

}  // namespace wh::sim
