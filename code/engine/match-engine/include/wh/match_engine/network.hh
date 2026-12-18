// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine -- what the engine keeps of a match over a network: the
// session that carries its commands (the event sink) and what it waits on each
// peer for.
//
// Over a network each engine frame runs the network frame's steps instead of
// the offline ones: the start's checksum goes out once; every peer's control
// commands are taken from the front of its queue; the frame is held while a
// peer's backlog is too long, a peer still connects, or a peer's start
// checksum has not come. Then, while no team of another machine's player is in
// play, the engine puts its step together as offline and sends it while one of
// this machine's is; while one is, the step is that player's next one from its
// queue, and the frame is held until it comes. A player who no longer plays
// has its team quit by every machine alike.
#pragma once

#include <wh/protocol/session/session.hh>
#include <wh/protocol/sha256.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace wh::match_engine {

class LiveInput;

// The session the match's commands go through, and this machine's keys.
// With no session there is no match to run: each engine frame is ENDED.
struct NetworkSource {
    protocol::session::Session* session = nullptr;
    LiveInput* input = nullptr;
};

// The most peers the engine keeps (its arrays of 13).
inline constexpr std::size_t NETWORK_PEERS = 13;

// Whether a peer's start checksum has come.
enum class StartCheck : std::int8_t {
    // It differed from this machine's, or the peer left before it came.
    REFUSED = -1,
    WAITING = 0,
    AGREED = 1,
};

// What the engine waits on one peer for.
struct PeerWait {
    // The peer's loading percent, from its command 10s before its start
    // checksum. WA.exe keeps it and never reads it.
    std::int32_t loading_percent = 0;
    StartCheck start = StartCheck::WAITING;
    // The frames the peer may still connect, or keep its start checksum,
    // before it is dropped (50 times the settings' start_wait_seconds).
    std::int32_t start_countdown = 0;
    // Its backlog is too long, or its next step has not come.
    bool lagging = false;
    // The frames its backlog, and its turn's next step, may keep the match
    // waiting (50 times the settings' lag_wait_seconds).
    std::int32_t backlog_countdown = 0;
    std::int32_t step_countdown = 0;

    friend bool operator==(const PeerWait&, const PeerWait&) = default;
};

struct NetworkWaits {
    std::array<PeerWait, NETWORK_PEERS> peers{};
    // The start checksum has not gone out yet.
    bool start_unsent = true;
    // Set as the match is set up, and by a peer's loading percent (command
    // 10).
    bool loading_heard = true;
    // The frames the round's end waits for the peers to reach theirs (500 as
    // the match is set up).
    std::int32_t round_end_countdown = 500;
    // The frames held waiting for a peer's step.
    std::int32_t held_frames = 0;

    friend bool operator==(const NetworkWaits&, const NetworkWaits&) = default;
};

// A machine's checksum at one of a realtime match's check frames.
struct RealtimeCheck {
    std::uint32_t frame = 0;
    std::uint32_t checksum = 0;

    friend bool operator==(const RealtimeCheck&, const RealtimeCheck&) = default;
};

// The check frames' checksums a machine keeps, each in the place of its
// frame: far more than the frames a part goes out ahead.
inline constexpr std::size_t REALTIME_CHECKS_KEPT = 8;

// A machine's part of one of the rule's steps, as it goes out: a header
// (command 112 of kind REALTIME_PART: the rule's turn it belongs to, and the
// machine's check due), its commands, and a frame.
inline constexpr std::uint8_t REALTIME_PART = 0x57;

struct RealtimePart {
    // The frame the rule's turn it belongs to began at.
    std::uint32_t turn = 0;
    // Its commands, without the header and the frame.
    std::vector<sim::Command> commands{};
    // The check it carries.
    std::optional<RealtimeCheck> check{};
};

// A step taken before every part of it came: its parts, guessed or come,
// the players whose parts came (as bits), the keys it was taken with, what it
// recorded, the events it raised as last taken, and the match after it.
struct AheadStep {
    std::array<RealtimePart, NETWORK_PEERS> parts{};
    std::uint32_t came = 0;
    sim::LocalInput input{};
    std::vector<sim::Command> recorded;
    std::vector<sim::MatchEvent> events;
    sim::MatchState after;
};

// A match on the heap that copies as a value: a copy of the engine (a
// replay player's checkpoint, wh::player) holds a match of its own.
class HeapMatch {
public:
    HeapMatch() = default;

    HeapMatch(const HeapMatch& other)
        : match_(other.match_ != nullptr ? std::make_unique<sim::MatchState>(*other.match_) : nullptr) {}

    HeapMatch& operator=(const HeapMatch& other) {
        if (other.match_ == nullptr) {
            match_.reset();
        } else if (match_ == nullptr) {
            match_ = std::make_unique<sim::MatchState>(*other.match_);
        } else if (this != &other) {
            *match_ = *other.match_;
        }

        return *this;
    }

    HeapMatch(HeapMatch&&) noexcept = default;
    HeapMatch& operator=(HeapMatch&&) noexcept = default;
    ~HeapMatch() = default;

    HeapMatch& operator=(std::unique_ptr<sim::MatchState> match) noexcept {
        match_ = std::move(match);
        return *this;
    }

    [[nodiscard]] sim::MatchState& operator*() const { return *match_; }

    [[nodiscard]] explicit operator bool() const { return match_ != nullptr; }

private:
    std::unique_ptr<sim::MatchState> match_;
};

// The engine's steps under the realtime rule.
struct RealtimeLink {
    // The players with a team in play at the last frame, as bits, and the
    // frame the rule's turn they play in began at.
    std::uint32_t players = 0;
    std::uint32_t turn = 0;
    // This machine's parts, sent, waiting for their steps.
    std::deque<RealtimePart> own;
    // Each peer's part as it comes, up to its frame, then its parts that
    // came for steps not taken yet.
    std::array<std::deque<sim::Command>, NETWORK_PEERS> partial{};
    std::array<std::deque<RealtimePart>, NETWORK_PEERS> ready{};
    // Each peer's last part that came: its guessed parts are its held keys.
    std::array<std::vector<sim::Command>, NETWORK_PEERS> last{};
    // The steps taken ahead, and the match before the first of them (on the
    // heap, as the steps' are: a match is too big for the engine to hold
    // twice on a 1 MB stack).
    std::deque<AheadStep> ahead;
    HeapMatch base;
    // The times the match went back for a part not guessed.
    std::int32_t rollbacks = 0;
    // The players gone from the session whose teams quit on every machine.
    std::uint32_t quit = 0;
    // This machine's checksums at the last check frames, and the one that
    // goes out with its next part.
    std::array<RealtimeCheck, REALTIME_CHECKS_KEPT> checks{};
    std::optional<RealtimeCheck> check_due;
    // Time sync, over the rule's turn: each peer's lead as this machine
    // measures it (the frames its match was past the frame the peer's part
    // went out at when the part came), smoothed, in 16ths of a frame; and
    // the peer's own measure of its lead over this machine, from its last
    // part. A machine whose lead over a peer is the greater by two frames
    // runs a frame ahead of it, and gives a step's slot up.
    std::array<std::optional<std::int32_t>, NETWORK_PEERS> lead{};
    std::array<std::optional<std::int32_t>, NETWORK_PEERS> their_lead{};
    // The frames before this machine may give a slot up again, and the slots
    // it gave up.
    std::int32_t hold_cooldown = 0;
    std::int32_t sync_holds = 0;
};

// A machine's script of a hidden move: its part of each of the move's steps,
// in order.
using HiddenScript = std::vector<std::vector<sim::Command>>;

// A hidden move's blobs (command 112, as a realtime part's header): after
// the blob's two words its kind and the move's frame, then a machine's
// commit (its shared match's checksum at the move's start, and its script's
// digest, hidden_script.h); a piece of its reveal (where in the reveal the
// piece goes, the reveal's whole size, and the piece: the reveal is the
// salt, then the script's bytes); the host's verdict (whose scripts the
// move takes, and who has gone, as bits); or the host's word that players
// it took back sit the move out (as bits).
inline constexpr std::uint8_t HIDDEN_COMMIT = 0x58;
inline constexpr std::uint8_t HIDDEN_REVEAL = 0x59;
inline constexpr std::uint8_t HIDDEN_VERDICT = 0x5A;
inline constexpr std::uint8_t HIDDEN_SIT = 0x5B;

// A machine's commit to its script of a hidden move.
struct HiddenCommit {
    std::uint32_t check = 0;
    protocol::Sha256 digest{};

    friend bool operator==(const HiddenCommit&, const HiddenCommit&) = default;
};

// The host's verdict on a hidden move: the players whose scripts it takes,
// and the players gone from the session, whose teams surrender in its first
// step instead, as bits. A player in the move in neither moves no more. In
// the battle royale's turns a player is gone only once it has been away from
// the session REJOIN_GRACE frames, or reported its quit.
struct HiddenVerdict {
    std::uint32_t taken = 0;
    std::uint32_t gone = 0;

    friend bool operator==(const HiddenVerdict&, const HiddenVerdict&) = default;
};

// The engine's hidden move. While this machine's copy plays the move, each
// step has this machine's part alone (its teams' keys, and on the holder's
// machine what WA.exe's step has besides), kept in its script; nothing of
// the copy's is recorded or told final. Once the copy's move is over a
// machine with a team in it commits to its script (a salt drawn, the digest
// sent with its match's checksum at the move's start); once every commit of
// a player still in the session is in, or the verdict is, it sends its
// reveal, a piece a frame. A reveal that does not match its player's commit
// is refused. A commit whose checksum is not this machine's is reported and
// its player dropped. The host gives its verdict once every player in the
// move still in the session and not sitting it out has its reveal taken or
// refused, or HIDDEN_DEADLINE frames after its copy's move ended and the
// shared turn's scheduled clock end: the players whose scripts it has taken,
// and those gone. Once the verdict, every script it
// takes and the whole of this machine's own reveal are in and out, the shared
// match goes back to the move's start and plays the merged steps one an engine
// frame through the live path: each step every taken script's part in player
// order (a gone player's teams' surrender in the first), an empty part past a
// script's end, until the shared match leaves the move. A step inside this
// machine's captured inputs keeps their keys and display ticks; a step past
// them takes a clean local input with the current peers and its display ticks
// set to tick_messages' one or zero; events reach the front end and are told
// final. Before the replay starts the front end's landscape art and
// children are reset to the move's start (EngineOptions::hidden_replay_started)
// and its held sounds are reconciled to that base (after_rollback with no steps
// ahead); one-shots already heard from the preview play again with the merged
// replay.
struct HiddenMove {
    // The frame the move began at, and the players with a team in it, as
    // bits.
    std::uint32_t turn = 0;
    std::uint32_t players = 0;
    // The shared match at the move's start (on the heap, as RealtimeLink's
    // base, and copied with the engine: a replay player's checkpoint).
    HeapMatch base;
    // This machine's script, and the keys each of its steps was taken with,
    // which the merged steps inside the script are taken with; past its end
    // a clean local input is made with refreshed peers.
    HiddenScript own;
    std::vector<sim::LocalInput> inputs;
    // This machine's copy has played the move through: its script is whole.
    bool over = false;
    // The scripts taken, each in its player's place: this machine's own once
    // its copy's move is over, as its bytes give it back, and each reveal
    // that matched its player's commit.
    std::array<std::optional<HiddenScript>, NETWORK_PEERS> scripts{};
    // Each player's commit, and the bytes of its reveal as they come.
    std::array<std::optional<HiddenCommit>, NETWORK_PEERS> commits{};
    std::array<std::vector<std::uint8_t>, NETWORK_PEERS> reveals{};
    // The players whose reveals were refused, as bits.
    std::uint32_t refused = 0;
    // This machine's reveal, and how much of it has gone out.
    std::vector<std::uint8_t> reveal;
    std::size_t revealed = 0;
    // The host's verdict, once it is given.
    std::optional<HiddenVerdict> verdict;
    // The players back in the session since the move began, who sit it out:
    // the host takes no script of theirs and gives no surrender for them.
    std::uint32_t sitting = 0;
};

// The frames the host waits for the scripts of a hidden move once both its own
// copy's move is over and the shared turn's scheduled clock end, before it
// gives its verdict without them.
inline constexpr std::int32_t HIDDEN_DEADLINE = 500;
// The most bytes of a reveal one frame sends.
inline constexpr std::size_t HIDDEN_REVEAL_PIECE = 768;

// The host's frames a player gone from the session keeps its teams in the
// battle royale's turns: two minutes.
inline constexpr std::int32_t REJOIN_GRACE = 6000;

// A step that is the match's for good, as the engine took it: the commands
// it took and the keys (EngineOptions::keeps_steps).
struct KeptStep {
    std::vector<sim::Command> commands;
    sim::LocalInput input{};

    friend bool operator==(const KeptStep&, const KeptStep&) = default;
};

// What a player who rejoins a match needs of the host's engine, at the start
// of a turn's move before its verdict: the match's steps for good from its
// start to the move's; what the peers' control commands made of the players
// there (the shared match's sim::PlayerPresence); the realtime link's
// players, turn and quits, and its check frames' checksums; the move as the
// host has heard it (its players, the scripts it has taken, the commits,
// each player's reveal as far as it came, the host's own as far as it went
// out, those refused, those sitting it out, the rejoining player among
// them); and the host's session's sequences and statuses.
struct RejoinPoint {
    std::vector<KeptStep> steps;
    sim::PlayerPresence presence{};
    std::uint32_t players = 0;
    std::uint32_t turn = 0;
    std::uint32_t quit = 0;
    std::array<RealtimeCheck, REALTIME_CHECKS_KEPT> checks{};
    HiddenMove move;
    protocol::session::Rejoining session;
};

}  // namespace wh::match_engine
