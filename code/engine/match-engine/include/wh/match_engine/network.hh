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

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::protocol::session {
class Session;
}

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

}  // namespace wh::match_engine
