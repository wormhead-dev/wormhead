// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session::RoundExchange -- deterministic commit-reveal state
// machine for WORMHEAD's Battle Royale round exchange over Session's opt-in
// round channel (PacketType::ROUND).
//
// Each round:
//   1. COMMITTING: every machine submits its nonce and encoded RoundPayload,
//      sending SHA-256(domain || round || sender || nonce || len || payload)
//      to the host, with the checksum of its match as the round began. The
//      host closes the round once all playing peers commit, broadcasting one
//      CLOSE_LIST. While somebody still plays (PROGRESS, about once a second)
//      the round stays open; once every peer it waits for has stood still for
//      stall_ticks, or after commit_timeout_ticks, the host announces CLOSING
//      and closes closing_grace_ticks later. A machine that runs but does not
//      play commits what it has then; one that was stopped and moves again in
//      time takes the closing back by its PROGRESS and plays its turn on,
//      unless the round has had its longest time. Any peer omitted has no
//      payload in the result; one that is still connected stays in the match.
//      One omitted for standing still is not waited for in the next rounds
//      either, until it is heard again.
//   2. REVEALING: listed peers send chunked reveals paced through Session's
//      per-peer 0x1000 outbound queues and 75% backlog limit. The host buffers
//      and validates each peer's chunks, payload and SHA-256 digest before
//      relaying; any listed peer whose reveal is invalid, mismatched, timed
//      out or missing due to disconnect is marked as having left (and dropped
//      by the host with a PEER_LEFT broadcast). Once all listed peers are
//      resolved, the host broadcasts ROUND_FINAL; clients enter COMPLETE only
//      after validating ROUND_FINAL and enter HOST_LOST on any invalid host
//      message or contradiction.
//   3. COMPLETE: result() exposes the exact close list, verified payloads and
//      left peers for RoundPlayback.
//   4. HOST_LOST: terminal uncounted disconnect on a client when the host is
//      lost, inconsistent, silent for host_silence_ticks (host_startup_ticks
//      while it has not been heard at all) counted across rounds, or advances
//      past ROUND_FUTURE_WINDOW. A host sends PROGRESS in every phase, its
//      play-out included, until its own match is over. So a host is silent
//      once it has stopped or its match has ended: a client still in the last
//      play-out host_silence_ticks after that loses the host too.
#pragma once

#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/session.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <vector>

namespace wh::protocol::session {

inline constexpr std::uint32_t ROUND_FUTURE_WINDOW = 8;
inline constexpr std::size_t ROUND_FUTURE_CONTROL_MESSAGES_PER_ROUND = MAX_PEERS + 3;
inline constexpr std::size_t ROUND_MAX_FUTURE_MESSAGES_PER_PEER =
    ROUND_FUTURE_WINDOW * (ROUND_MAX_CHUNKS + ROUND_FUTURE_CONTROL_MESSAGES_PER_ROUND);
inline constexpr std::size_t ROUND_MAX_FUTURE_BYTES_PER_PEER =
    ROUND_FUTURE_WINDOW * (ROUND_MAX_REVEAL_WIRE_BYTES + FRAME_CAPACITY);
inline constexpr std::size_t ROUND_MAX_PENDING_OUTBOUND_MESSAGES = 2 * ROUND_MAX_CHUNKS;
inline constexpr std::size_t ROUND_MAX_PENDING_OUTBOUND_BYTES = 2 * ROUND_MAX_PAYLOAD_SIZE;

enum class RoundPhase : std::uint8_t {
    IDLE,
    COMMITTING,
    REVEALING,
    COMPLETE,
    HOST_LOST,
};

struct RoundExchangeOptions {
    std::uint16_t max_frames = static_cast<std::uint16_t>(ROUND_MAX_FRAMES);
    std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE;
    std::size_t action_count = ROUND_MAX_ACTION_BITS;
    std::array<std::int8_t, ROUND_MAX_TEAMS> team_owners{-1, -1, -1, -1, -1, -1};
    bool require_known_team_owner = false;
    // How long a round takes commits, a reveal may stand still, a peer that
    // has yet to commit may stand still, one never heard may take to begin, the
    // recordings are waited for once CLOSING is announced, and the host may be
    // silent. 0 is without end, and for the grace none.
    std::uint32_t commit_timeout_ticks = 0;
    std::uint32_t reveal_timeout_ticks = 0;
    std::uint32_t stall_ticks = 0;
    std::uint32_t first_progress_ticks = 0;
    std::uint32_t closing_grace_ticks = 0;
    std::uint32_t host_silence_ticks = 0;
    // A reveal stands still while no new chunk of it comes, whatever else
    // its sender shows, and may take reveal_limit_ticks in all. A host that
    // has not been heard yet, as one still loading, has host_startup_ticks
    // to be heard. 0 is without end.
    std::uint32_t reveal_limit_ticks = 0;
    std::uint32_t host_startup_ticks = 0;
    // The time between two PROGRESS messages; 0 sends none.
    std::uint32_t progress_interval_ticks = 0;
};

// The most a single tick() counts against a peer that stands still: after this
// machine's own long pause the others' messages are read before they are judged.
inline constexpr std::uint32_t ROUND_MOST_STALL_TICKS_COUNTED = 50;

struct VerifiedRoundPeer {
    std::uint8_t peer = 0;
    RoundPayload payload;

    friend bool operator==(const VerifiedRoundPeer&, const VerifiedRoundPeer&) = default;
};

struct RoundFault {
    std::uint8_t peer = 0;
    RoundPeerFault fault = RoundPeerFault::INVALID_REVEAL;

    friend bool operator==(const RoundFault&, const RoundFault&) = default;
};

struct RoundResult {
    std::uint32_t round = 0;
    std::vector<CloseEntry> accepted;
    std::vector<VerifiedRoundPeer> verified;
    std::vector<RoundFault> left_peers;

    friend bool operator==(const RoundResult&, const RoundResult&) = default;
};

class RoundExchange {
public:
    explicit RoundExchange(Session& session, RoundExchangeOptions options = {});

    void start_round(std::uint32_t round);

    [[nodiscard]] std::expected<void, RoundError> submit_local(const RoundNonce& nonce, const RoundPayload& payload,
                                                               std::uint32_t start_checksum = 0);

    // This machine's match has moved: its player records or watches.
    void note_progress();

    // The host has announced that this round closes, and nothing this machine
    // does takes that back: a recording is committed as it is.
    [[nodiscard]] bool closing() const;

    // `payload`, or the longest start of its recording that submit_local()
    // takes.
    [[nodiscard]] std::expected<RoundPayload, RoundError> longest_payload(const RoundPayload& payload) const;

    // Host-only: closes COMMITTING with all peers that have committed so far.
    bool close_round();

    // Advances pacing, inbound dispatch, disconnects and timeouts by
    // `elapsed_ticks` service ticks (default 1).
    void tick(std::uint32_t elapsed_ticks = 1);

    // Flushes any queued outbound round messages without advancing deadlines.
    void flush_outbound();

    // True while outbound round messages or peer link backlogs remain unsent.
    [[nodiscard]] bool delivery_pending() const;

    // Host-only: removes peers whose final round delivery is still pending.
    void drop_undelivered_peers();

    [[nodiscard]] RoundPhase phase() const { return phase_; }

    [[nodiscard]] std::uint32_t round() const { return round_; }

    [[nodiscard]] bool local_submitted() const { return local_submitted_; }

    [[nodiscard]] std::size_t pending_outbound() const;

    [[nodiscard]] std::size_t broadcast_size() const { return broadcast_.size(); }

    // Available once phase() == COMPLETE.
    [[nodiscard]] RoundResult result() const;

private:
    enum class PeerState : std::uint8_t {
        NONE,
        COMMITTED,
        WAITING_REVEAL,
        VERIFIED,
        LEFT,
    };

    struct PendingMessage {
        std::uint8_t sender = 0;
        std::vector<std::uint8_t> body;
    };

    struct FutureMessage {
        std::uint32_t round = 0;
        RoundMessage decoded;
        std::vector<std::uint8_t> raw;
    };

    struct PeerSlot {
        PeerState state = PeerState::NONE;
        sha256::Digest hash{};
        std::uint32_t start_checksum = 0;
        std::uint32_t quiet_ticks = 0;         // since its last sign of life in this phase
        std::uint32_t reveal_quiet_ticks = 0;  // since the last chunk of its reveal
        bool heard = false;                    // it has shown progress in this match
        // A round closed without it as it stood still, and nothing has been
        // heard of it since.
        bool left_out = false;
        RevealReassembler reassembler;
        std::vector<std::vector<std::uint8_t>> buffered_chunks;
        std::optional<RoundPayload> payload;
        RoundPeerFault fault = RoundPeerFault::INVALID_REVEAL;
        std::size_t next_seq = 0;
        std::size_t pending_count = 0;
        std::size_t pending_bytes = 0;
        std::deque<FutureMessage> future_inbound;
        std::size_t future_bytes = 0;
    };

    [[nodiscard]] RoundValidation rules_for(std::size_t peer) const;
    void enqueue_broadcast(std::uint8_t sender, std::span<const std::uint8_t> body);
    void notify_overflowed(std::span<const std::size_t> overflowed);
    void prune_broadcast();
    void enqueue_own(const std::vector<std::uint8_t>& body);
    void enqueue_relay(std::size_t sender, std::span<const std::uint8_t> body);
    void drain_pending();
    void consume_inbound();
    [[nodiscard]] bool process_decoded(std::size_t peer, const RoundMessage& decoded, std::span<const std::uint8_t> raw,
                                       std::optional<RoundFinalMessage>& deferred_final);
    void handle_message(std::size_t sender, const RoundMessage& message, std::span<const std::uint8_t> raw);
    void handle_reveal_chunk(std::size_t sender, const RevealChunkMessage& chunk, std::span<const std::uint8_t> raw);
    void apply_round_final(const RoundFinalMessage& final_msg);
    void enter_revealing(const CloseListMessage& close_list);
    void enter_host_lost();
    void mark_peer_left(std::size_t peer, RoundPeerFault fault);
    void check_progress(std::uint32_t elapsed_ticks);
    void check_commits(std::uint32_t elapsed_ticks);
    void tell_progress(std::uint32_t elapsed_ticks);
    [[nodiscard]] bool waits_for(std::size_t peer) const;
    [[nodiscard]] bool stands_still(const PeerSlot& slot) const;
    void close_without_the_silent();
    void refuse_version(std::size_t peer);
    void finish_if_ready();

    Session& session_;
    RoundExchangeOptions options_;
    RoundPhase phase_ = RoundPhase::IDLE;
    std::uint32_t round_ = 0;
    std::uint32_t highest_host_round_ = 0;
    std::uint32_t phase_ticks_ = 0;
    std::uint32_t closing_ticks_ = 0;
    std::uint32_t progress_ticks_ = 0;
    // A client's: how long nothing has come from the host, whatever rounds
    // have opened since.
    std::uint32_t host_quiet_ticks_ = 0;
    bool progressed_ = false;
    std::optional<RoundClosing> closing_;
    bool local_submitted_ = false;
    RoundNonce local_nonce_{};
    RoundPayload local_payload_;
    std::vector<std::uint8_t> local_encoded_;
    sha256::Digest local_hash_{};
    std::vector<CloseEntry> accepted_;
    std::deque<PendingMessage> broadcast_;
    std::size_t base_seq_ = 0;
    std::vector<PeerSlot> peers_;
    std::vector<bool> announced_left_;
};

}  // namespace wh::protocol::session
