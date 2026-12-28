// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session -- wire codec, chunking and validation for WORMHEAD's
// Battle Royale round exchange (commit, host close list, chunked reveal, host
// peer-left notice, progress and closing notices). Pure byte functions: no
// sockets, clocks or global state; every message fits inside FRAME_CAPACITY
// (1,017 bytes). Every message and every payload starts with the wire version,
// so builds that write them differently refuse each other's.
#pragma once

#include <wh/protocol/session/session.hh>
#include <wh/protocol/sha256.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace wh::protocol::session {

inline constexpr std::uint8_t ROUND_WIRE_VERSION = 3;
inline constexpr std::size_t ROUND_NONCE_SIZE = 32;
inline constexpr std::size_t ROUND_MAX_TEAMS = 6;
// Five minutes at 50 Hz: no peer's recording is longer, whatever its scheme.
inline constexpr std::size_t ROUND_MAX_FRAMES = 15000;
inline constexpr std::size_t ROUND_MAX_PAYLOAD_SIZE = 262144;
inline constexpr std::size_t ROUND_ENVELOPE_HEADER_SIZE = ROUND_NONCE_SIZE + 4;
inline constexpr std::size_t ROUND_MAX_ENVELOPE_SIZE = ROUND_MAX_PAYLOAD_SIZE + ROUND_ENVELOPE_HEADER_SIZE;
inline constexpr std::size_t ROUND_CHUNK_HEADER_SIZE = 16;
// Leaves room for the 16-byte chunk header inside FRAME_CAPACITY (1,017 bytes).
inline constexpr std::size_t ROUND_MAX_CHUNK_DATA_SIZE = 960;
inline constexpr std::size_t ROUND_MAX_CHUNKS =
    (ROUND_MAX_ENVELOPE_SIZE + ROUND_MAX_CHUNK_DATA_SIZE - 1) / ROUND_MAX_CHUNK_DATA_SIZE;
inline constexpr std::size_t ROUND_MAX_REVEAL_WIRE_BYTES =
    ROUND_MAX_CHUNKS * (ROUND_CHUNK_HEADER_SIZE + ROUND_MAX_CHUNK_DATA_SIZE);
inline constexpr std::size_t ROUND_ACTION_WORDS = 2;
inline constexpr std::size_t ROUND_MAX_ACTION_BITS = ROUND_ACTION_WORDS * 64;
inline constexpr std::int32_t ROUND_DEFAULT_ELAPSED = 0x10000;
// 16.16 frames: 1,000 ms at 50 Hz (four times EngineTiming's 250 ms cap).
inline constexpr std::int32_t ROUND_MAX_FRAME_ELAPSED = 50 * ROUND_DEFAULT_ELAPSED;
inline constexpr std::int32_t ROUND_DEFAULT_STEP_STATE = -1;

using RoundNonce = std::array<std::uint8_t, ROUND_NONCE_SIZE>;

enum class RoundMessageKind : std::uint8_t {
    COMMIT = 1,
    CLOSE_LIST = 2,
    REVEAL_CHUNK = 3,
    PEER_LEFT = 4,
    ROUND_FINAL = 5,
    PROGRESS = 6,
    CLOSING = 7,
};

enum class RoundPeerFault : std::uint8_t {
    INVALID_REVEAL = 1,
    HASH_MISMATCH = 2,
    DISCONNECTED = 3,
    REVEAL_TIMEOUT = 4,
    OTHER_VERSION = 5,  // the peer's messages are of another wire version
};

// Why the host is about to close a round.
enum class RoundClosing : std::uint8_t {
    STOOD_STILL = 1,  // everybody it waits for has stood still; one that moves again plays on
    TIME_OVER = 2,    // the round has had its longest time
};

enum class RoundError : std::uint8_t {
    BAD_VERSION,
    BAD_KIND,
    BAD_LENGTH,
    TRAILING_BYTES,
    WRONG_ROUND,
    OUT_OF_RANGE,
    NOT_SORTED,
    NON_CANONICAL,
    UNAUTHORIZED_TEAM,
    BAD_CHUNK,
    DUPLICATE_CHUNK,
    PAYLOAD_TOO_LARGE,
};

// One sparse non-default held-action frame inside a team's round input.
struct RoundActionFrame {
    std::uint16_t frame_index = 0;
    std::int32_t elapsed = ROUND_DEFAULT_ELAPSED;
    std::int32_t step_state = ROUND_DEFAULT_STEP_STATE;
    bool plays_back = false;
    bool records = false;
    bool online = false;
    bool replay_again = false;
    std::int32_t pan_threshold = 0;
    std::int32_t camera_rest = 0;
    std::int32_t phase = 0;
    std::int32_t motion_dx = 0;
    std::int32_t motion_dy = 0;
    std::array<std::uint64_t, ROUND_ACTION_WORDS> held{};
    std::array<std::uint64_t, ROUND_ACTION_WORDS> repeated{};

    friend bool operator==(const RoundActionFrame&, const RoundActionFrame&) = default;
};

struct RoundTeamInput {
    std::uint8_t team = 0;  // 1..ROUND_MAX_TEAMS
    std::uint16_t frame_count = 0;
    std::vector<RoundActionFrame> frames;

    friend bool operator==(const RoundTeamInput&, const RoundTeamInput&) = default;
};

struct RoundPayload {
    std::uint32_t round = 0;
    std::vector<RoundTeamInput> teams;

    friend bool operator==(const RoundPayload&, const RoundPayload&) = default;
};

struct RoundValidation {
    std::uint32_t expected_round = 0;
    std::uint8_t sender_slot = 0;
    std::uint16_t max_frames = static_cast<std::uint16_t>(ROUND_MAX_FRAMES);
    std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE;
    std::size_t action_count = ROUND_MAX_ACTION_BITS;
    std::array<std::int8_t, ROUND_MAX_TEAMS> team_owners{-1, -1, -1, -1, -1, -1};
    bool require_known_team_owner = false;
};

struct CommitMessage {
    std::uint32_t round = 0;
    std::uint32_t start_checksum = 0;  // the sender's match as the round began
    sha256::Digest hash{};

    friend bool operator==(const CommitMessage&, const CommitMessage&) = default;
};

struct CloseEntry {
    std::uint8_t peer = 0;
    std::uint32_t start_checksum = 0;  // as the peer's commit gave it
    sha256::Digest hash{};

    friend bool operator==(const CloseEntry&, const CloseEntry&) = default;
};

struct CloseListMessage {
    std::uint32_t round = 0;
    std::vector<CloseEntry> entries;

    friend bool operator==(const CloseListMessage&, const CloseListMessage&) = default;
};

struct RevealChunkMessage {
    std::uint32_t round = 0;
    std::uint32_t total_size = 0;
    std::uint16_t chunk_index = 0;
    std::uint16_t chunk_count = 0;
    std::vector<std::uint8_t> data;

    friend bool operator==(const RevealChunkMessage&, const RevealChunkMessage&) = default;
};

struct PeerLeftMessage {
    std::uint32_t round = 0;
    std::uint8_t peer = 0;
    RoundPeerFault fault = RoundPeerFault::INVALID_REVEAL;

    friend bool operator==(const PeerLeftMessage&, const PeerLeftMessage&) = default;
};

struct RoundFinalFault {
    std::uint8_t peer = 0;
    RoundPeerFault fault = RoundPeerFault::INVALID_REVEAL;

    friend bool operator==(const RoundFinalFault&, const RoundFinalFault&) = default;
};

struct RoundFinalMessage {
    std::uint32_t round = 0;
    std::vector<std::uint8_t> verified;
    std::vector<RoundFinalFault> left;

    friend bool operator==(const RoundFinalMessage&, const RoundFinalMessage&) = default;
};

// The sender is still playing: a client recording or watching its play-out in
// `round`, or the host at any time.
struct ProgressMessage {
    std::uint32_t round = 0;

    friend bool operator==(const ProgressMessage&, const ProgressMessage&) = default;
};

// The host is about to close `round`: whoever still records commits what it has,
// unless the round closes because they stood still and they move again.
struct ClosingMessage {
    std::uint32_t round = 0;
    RoundClosing reason = RoundClosing::STOOD_STILL;

    friend bool operator==(const ClosingMessage&, const ClosingMessage&) = default;
};

using RoundMessage = std::variant<CommitMessage, CloseListMessage, RevealChunkMessage, PeerLeftMessage,
                                  RoundFinalMessage, ProgressMessage, ClosingMessage>;

struct RevealEnvelope {
    RoundNonce nonce{};
    std::vector<std::uint8_t> payload;

    friend bool operator==(const RevealEnvelope&, const RevealEnvelope&) = default;
};

// Domain-separated SHA-256 commitment binding round, sender, nonce and
// length-prefixed payload bytes.
[[nodiscard]] sha256::Digest round_commit_hash(std::uint32_t round, std::uint8_t sender_slot, const RoundNonce& nonce,
                                               std::span<const std::uint8_t> payload);

// Canonical encoding and strict decoding of a team round input payload.
// `version` u8, `round` u32 and the count of teams u8; then each team's number
// u8, its recording's length u16 and its count of entries u16. An entry stands
// for a frame that differs from the one before it (the first from a frame of
// nothing): the frames since the last entry as a varint, a u8 mask of what
// follows, and those fields. The held actions (u64 words), the elapsed time,
// the engine's flags and the camera's figures last until an entry changes them;
// the repeated actions and the pointer's motion are that frame's alone. Signed
// values are zigzag varints. Only the shortest form of anything is read.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_round_payload(const RoundPayload& payload,
                                                                                        const RoundValidation& rules);
// `payload` as it is when it fits what `rules` let a payload hold, or else with
// its last team's recording cut to the most frames from its start that fit.
[[nodiscard]] std::expected<RoundPayload, RoundError> longest_round_payload(const RoundPayload& payload,
                                                                            const RoundValidation& rules);
[[nodiscard]] std::expected<RoundPayload, RoundError> decode_round_payload(std::span<const std::uint8_t> bytes,
                                                                           const RoundValidation& rules);

// Reveal envelope: nonce[32] || u32(payload_size) || payload.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_reveal_envelope(
    const RoundNonce& nonce, std::span<const std::uint8_t> payload);
[[nodiscard]] std::expected<RevealEnvelope, RoundError> decode_reveal_envelope(
    std::span<const std::uint8_t> bytes, std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);

// Wire message encoders and strict decoder.
[[nodiscard]] std::vector<std::uint8_t> encode_commit(const CommitMessage& message);
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_close_list(const CloseListMessage& message,
                                                                                     std::size_t max_peers = MAX_PEERS);
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_reveal_chunk(
    const RevealChunkMessage& message, std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_peer_left(const PeerLeftMessage& message,
                                                                                    std::size_t max_peers = MAX_PEERS);
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RoundError> encode_round_final(
    const RoundFinalMessage& message, std::size_t max_peers = MAX_PEERS);
[[nodiscard]] std::vector<std::uint8_t> encode_progress(const ProgressMessage& message);
[[nodiscard]] std::vector<std::uint8_t> encode_closing(const ClosingMessage& message);
[[nodiscard]] std::expected<RoundMessage, RoundError> decode_round_message(
    std::span<const std::uint8_t> bytes, std::size_t max_peers = MAX_PEERS,
    std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);

// Splits a round's reveal envelope into FRAME_CAPACITY-safe REVEAL_CHUNK
// messages.
[[nodiscard]] std::expected<std::vector<std::vector<std::uint8_t>>, RoundError> chunk_round_reveal(
    std::uint32_t round, const RoundNonce& nonce, std::span<const std::uint8_t> payload,
    std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);

// Reassembles one peer's reveal chunks for a round, rejecting size mismatches,
// out-of-range indices and duplicates.
class RevealReassembler {
public:
    explicit RevealReassembler(std::uint32_t round = 0, std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);

    void reset(std::uint32_t round, std::size_t max_payload_bytes = ROUND_MAX_PAYLOAD_SIZE);

    [[nodiscard]] std::expected<std::optional<RevealEnvelope>, RoundError> push(const RevealChunkMessage& chunk);

    [[nodiscard]] std::uint16_t received_chunks() const { return received_count_; }

    [[nodiscard]] std::uint16_t total_chunks() const { return chunk_count_; }

private:
    std::uint32_t round_ = 0;
    std::size_t max_payload_bytes_ = ROUND_MAX_PAYLOAD_SIZE;
    std::uint32_t total_size_ = 0;
    std::uint16_t chunk_count_ = 0;
    std::uint16_t received_count_ = 0;
    std::vector<std::uint8_t> buffer_;
    std::vector<bool> received_;
};

}  // namespace wh::protocol::session
