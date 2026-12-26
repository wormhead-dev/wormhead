// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_messages.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace wh::protocol::session {

namespace {

constexpr std::string_view COMMIT_DOMAIN = "WORMHEAD-BR-COMMIT-V1";

constexpr std::uint8_t HAS_HELD_0 = 0x01;
constexpr std::uint8_t HAS_HELD_1 = 0x02;
constexpr std::uint8_t HAS_REPEATED_0 = 0x04;
constexpr std::uint8_t HAS_REPEATED_1 = 0x08;
constexpr std::uint8_t HAS_MOTION = 0x10;
constexpr std::uint8_t HAS_ELAPSED = 0x20;
constexpr std::uint8_t HAS_ENGINE_FLAGS = 0x40;
constexpr std::uint8_t HAS_CAMERA = 0x80;

constexpr std::uint8_t FLAG_PLAYS_BACK = 0x01;
constexpr std::uint8_t FLAG_RECORDS = 0x02;
constexpr std::uint8_t FLAG_ONLINE = 0x04;
constexpr std::uint8_t FLAG_REPLAY_AGAIN = 0x08;
constexpr std::uint8_t VALID_FLAGS_MASK = 0x0F;

constexpr std::size_t COMMIT_MESSAGE_SIZE = 2 + 4 + sha256::DIGEST_SIZE;
constexpr std::size_t CLOSE_HEADER_SIZE = 2 + 4 + 1;
constexpr std::size_t CLOSE_ENTRY_SIZE = 1 + sha256::DIGEST_SIZE;
constexpr std::size_t CHUNK_HEADER_SIZE = 2 + 4 + 4 + 2 + 2 + 2;
constexpr std::size_t PEER_LEFT_SIZE = 2 + 4 + 1 + 1;

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) { out.push_back(value); }

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value));
    append_u8(out, static_cast<std::uint8_t>(value >> 8));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u16(out, static_cast<std::uint16_t>(value));
    append_u16(out, static_cast<std::uint16_t>(value >> 16));
}

void append_s32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
    append_u32(out, static_cast<std::uint32_t>(value >> 32));
}

std::uint64_t read_u64(ByteReader& reader) {
    const std::uint64_t low = reader.u32();
    return low | (std::uint64_t{reader.u32()} << 32);
}

bool word_bits_valid(std::size_t word_index, std::uint64_t value, std::size_t action_count) {
    const std::size_t base = word_index * 64;
    if (action_count >= base + 64) {
        return true;
    }

    if (action_count <= base) {
        return value == 0;
    }

    const std::uint64_t allowed = action_count - base;
    const std::uint64_t mask = (std::uint64_t{1} << allowed) - 1U;
    return (value & ~mask) == 0;
}

std::uint8_t frame_flags(const RoundActionFrame& frame) {
    std::uint8_t flags = 0;
    if (frame.plays_back) {
        flags |= FLAG_PLAYS_BACK;
    }

    if (frame.records) {
        flags |= FLAG_RECORDS;
    }

    if (frame.online) {
        flags |= FLAG_ONLINE;
    }

    if (frame.replay_again) {
        flags |= FLAG_REPLAY_AGAIN;
    }

    return flags;
}

std::uint8_t presence_mask(const RoundActionFrame& frame) {
    std::uint8_t mask = 0;
    if (frame.held[0] != 0) {
        mask |= HAS_HELD_0;
    }

    if (frame.held[1] != 0) {
        mask |= HAS_HELD_1;
    }

    if (frame.repeated[0] != 0) {
        mask |= HAS_REPEATED_0;
    }

    if (frame.repeated[1] != 0) {
        mask |= HAS_REPEATED_1;
    }

    if (frame.motion_dx != 0 || frame.motion_dy != 0) {
        mask |= HAS_MOTION;
    }

    if (frame.elapsed != ROUND_DEFAULT_ELAPSED) {
        mask |= HAS_ELAPSED;
    }

    if (frame.step_state != ROUND_DEFAULT_STEP_STATE || frame_flags(frame) != 0) {
        mask |= HAS_ENGINE_FLAGS;
    }

    if (frame.pan_threshold != 0 || frame.camera_rest != 0 || frame.phase != 0) {
        mask |= HAS_CAMERA;
    }

    return mask;
}

std::optional<RoundError> validate_team_header(std::uint8_t team, std::uint8_t previous_team, std::uint16_t frame_count,
                                               const RoundValidation& rules) {
    if (team < 1 || team > ROUND_MAX_TEAMS || frame_count > rules.max_frames) {
        return RoundError::OUT_OF_RANGE;
    }

    if (team <= previous_team) {
        return RoundError::NOT_SORTED;
    }

    if (rules.require_known_team_owner &&
        rules.team_owners.at(static_cast<std::size_t>(team - 1)) != static_cast<std::int8_t>(rules.sender_slot)) {
        return RoundError::UNAUTHORIZED_TEAM;
    }

    return std::nullopt;
}

std::optional<RoundError> validate_action_bits(const RoundActionFrame& frame, std::size_t action_count) {
    for (std::size_t word = 0; word < ROUND_ACTION_WORDS; ++word) {
        if (!word_bits_valid(word, frame.held.at(word), action_count) ||
            !word_bits_valid(word, frame.repeated.at(word), action_count)) {
            return RoundError::OUT_OF_RANGE;
        }
    }

    return std::nullopt;
}

bool valid_fault(std::uint8_t raw) {
    return raw >= std::to_underlying(RoundPeerFault::INVALID_REVEAL) &&
           raw <= std::to_underlying(RoundPeerFault::REVEAL_TIMEOUT);
}

std::uint16_t expected_chunk_count(std::uint32_t total_size) {
    return static_cast<std::uint16_t>((std::size_t{total_size} + ROUND_MAX_CHUNK_DATA_SIZE - 1) /
                                      ROUND_MAX_CHUNK_DATA_SIZE);
}

std::size_t expected_chunk_len(std::uint32_t total_size, std::uint16_t chunk_index, std::uint16_t chunk_count) {
    if (chunk_index + 1 < chunk_count) {
        return ROUND_MAX_CHUNK_DATA_SIZE;
    }

    return std::size_t{total_size} - std::size_t{chunk_index} * ROUND_MAX_CHUNK_DATA_SIZE;
}

std::size_t clamp_max_payload(std::size_t max_payload_bytes) {
    return std::min(max_payload_bytes, ROUND_MAX_PAYLOAD_SIZE);
}

std::vector<std::uint8_t> build_reveal_envelope(const RoundNonce& nonce, std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> out;
    out.reserve(ROUND_ENVELOPE_HEADER_SIZE + payload.size());
    out.insert(out.end(), nonce.begin(), nonce.end());
    append_u32(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::optional<RoundError> validate_chunk_header(std::uint32_t total_size, std::uint16_t chunk_index,
                                                std::uint16_t chunk_count, std::size_t data_len,
                                                std::size_t max_payload_bytes) {
    const std::size_t max_envelope = ROUND_ENVELOPE_HEADER_SIZE + clamp_max_payload(max_payload_bytes);
    if (total_size < ROUND_ENVELOPE_HEADER_SIZE || total_size > max_envelope) {
        return RoundError::BAD_CHUNK;
    }

    if (chunk_count != expected_chunk_count(total_size) || chunk_index >= chunk_count) {
        return RoundError::BAD_CHUNK;
    }

    if (data_len != expected_chunk_len(total_size, chunk_index, chunk_count)) {
        return RoundError::BAD_CHUNK;
    }

    return std::nullopt;
}

}  // namespace

sha256::Digest round_commit_hash(std::uint32_t round, std::uint8_t sender_slot, const RoundNonce& nonce,
                                 std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> header;
    header.reserve(COMMIT_DOMAIN.size() + 1 + 4 + 1 + ROUND_NONCE_SIZE + 4);
    for (const char ch : COMMIT_DOMAIN) {
        append_u8(header, static_cast<std::uint8_t>(ch));
    }
    append_u8(header, 0);
    append_u32(header, round);
    append_u8(header, sender_slot);
    header.insert(header.end(), nonce.begin(), nonce.end());
    append_u32(header, static_cast<std::uint32_t>(payload.size()));

    sha256::Hasher hasher;
    hasher.update(header);
    hasher.update(payload);
    return hasher.finish();
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_round_payload(const RoundPayload& payload,
                                                                          const RoundValidation& rules) {
    if (payload.round != rules.expected_round) {
        return std::unexpected(RoundError::WRONG_ROUND);
    }

    if (payload.teams.size() > ROUND_MAX_TEAMS) {
        return std::unexpected(RoundError::OUT_OF_RANGE);
    }

    std::vector<std::uint8_t> out;
    append_u8(out, ROUND_WIRE_VERSION);
    append_u32(out, payload.round);
    append_u8(out, static_cast<std::uint8_t>(payload.teams.size()));
    if (out.size() > rules.max_payload_bytes) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    std::uint8_t previous_team = 0;
    for (const RoundTeamInput& team : payload.teams) {
        if (const auto error = validate_team_header(team.team, previous_team, team.frame_count, rules)) {
            return std::unexpected(*error);
        }

        previous_team = team.team;
        if (team.frames.size() > team.frame_count) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        append_u8(out, team.team);
        append_u16(out, team.frame_count);
        append_u16(out, static_cast<std::uint16_t>(team.frames.size()));

        if (out.size() > rules.max_payload_bytes) {
            return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
        }

        bool has_previous_frame = false;
        std::uint16_t previous_frame = 0;
        for (const RoundActionFrame& frame : team.frames) {
            if (frame.frame_index >= team.frame_count) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (has_previous_frame && frame.frame_index <= previous_frame) {
                return std::unexpected(RoundError::NOT_SORTED);
            }

            has_previous_frame = true;
            previous_frame = frame.frame_index;

            if (frame.elapsed < 0 || frame.elapsed > ROUND_MAX_FRAME_ELAPSED) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (const auto error = validate_action_bits(frame, rules.action_count)) {
                return std::unexpected(*error);
            }

            const std::uint8_t mask = presence_mask(frame);
            if (mask == 0) {
                return std::unexpected(RoundError::NON_CANONICAL);
            }

            append_u16(out, frame.frame_index);
            append_u8(out, mask);

            if ((mask & HAS_HELD_0) != 0) {
                append_u64(out, frame.held[0]);
            }

            if ((mask & HAS_HELD_1) != 0) {
                append_u64(out, frame.held[1]);
            }

            if ((mask & HAS_REPEATED_0) != 0) {
                append_u64(out, frame.repeated[0]);
            }

            if ((mask & HAS_REPEATED_1) != 0) {
                append_u64(out, frame.repeated[1]);
            }

            if ((mask & HAS_MOTION) != 0) {
                append_s32(out, frame.motion_dx);
                append_s32(out, frame.motion_dy);
            }

            if ((mask & HAS_ELAPSED) != 0) {
                append_s32(out, frame.elapsed);
            }

            if ((mask & HAS_ENGINE_FLAGS) != 0) {
                append_s32(out, frame.step_state);
                append_u8(out, frame_flags(frame));
            }

            if ((mask & HAS_CAMERA) != 0) {
                append_s32(out, frame.pan_threshold);
                append_s32(out, frame.camera_rest);
                append_s32(out, frame.phase);
            }

            if (out.size() > rules.max_payload_bytes) {
                return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
            }
        }
    }

    return out;
}

std::expected<RoundPayload, RoundError> decode_round_payload(std::span<const std::uint8_t> bytes,
                                                             const RoundValidation& rules) {
    if (bytes.size() > rules.max_payload_bytes) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    ByteReader reader(bytes);
    if (!reader.has(6)) {
        return std::unexpected(RoundError::BAD_LENGTH);
    }

    if (reader.u8() != ROUND_WIRE_VERSION) {
        return std::unexpected(RoundError::BAD_VERSION);
    }

    RoundPayload payload{.round = reader.u32(), .teams = {}};
    if (payload.round != rules.expected_round) {
        return std::unexpected(RoundError::WRONG_ROUND);
    }

    const std::uint8_t team_count = reader.u8();
    if (team_count > ROUND_MAX_TEAMS) {
        return std::unexpected(RoundError::OUT_OF_RANGE);
    }

    payload.teams.reserve(team_count);
    std::uint8_t previous_team = 0;
    for (std::uint8_t index = 0; index < team_count; ++index) {
        if (!reader.has(5)) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        const std::uint8_t team_number = reader.u8();
        const std::uint16_t frame_count = reader.u16();
        const std::uint16_t entry_count = reader.u16();

        if (const auto error = validate_team_header(team_number, previous_team, frame_count, rules)) {
            return std::unexpected(*error);
        }

        previous_team = team_number;
        if (entry_count > frame_count) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        RoundTeamInput team{.team = team_number, .frame_count = frame_count, .frames = {}};
        team.frames.reserve(entry_count);

        bool has_previous_frame = false;
        std::uint16_t previous_frame = 0;
        for (std::uint16_t entry = 0; entry < entry_count; ++entry) {
            if (!reader.has(3)) {
                return std::unexpected(RoundError::BAD_LENGTH);
            }

            RoundActionFrame frame;
            frame.frame_index = reader.u16();
            const std::uint8_t mask = reader.u8();
            if (frame.frame_index >= frame_count) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (has_previous_frame && frame.frame_index <= previous_frame) {
                return std::unexpected(RoundError::NOT_SORTED);
            }

            has_previous_frame = true;
            previous_frame = frame.frame_index;

            if (mask == 0) {
                return std::unexpected(RoundError::NON_CANONICAL);
            }

            if ((mask & HAS_HELD_0) != 0) {
                if (!reader.has(8)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.held[0] = read_u64(reader);
            }

            if ((mask & HAS_HELD_1) != 0) {
                if (!reader.has(8)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.held[1] = read_u64(reader);
            }

            if ((mask & HAS_REPEATED_0) != 0) {
                if (!reader.has(8)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.repeated[0] = read_u64(reader);
            }

            if ((mask & HAS_REPEATED_1) != 0) {
                if (!reader.has(8)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.repeated[1] = read_u64(reader);
            }

            if ((mask & HAS_MOTION) != 0) {
                if (!reader.has(8)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.motion_dx = reader.s32();
                frame.motion_dy = reader.s32();
            }

            if ((mask & HAS_ELAPSED) != 0) {
                if (!reader.has(4)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.elapsed = reader.s32();
                if (frame.elapsed < 0 || frame.elapsed > ROUND_MAX_FRAME_ELAPSED) {
                    return std::unexpected(RoundError::OUT_OF_RANGE);
                }
            }

            if ((mask & HAS_ENGINE_FLAGS) != 0) {
                if (!reader.has(5)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.step_state = reader.s32();
                const std::uint8_t flags = reader.u8();
                if ((flags & ~VALID_FLAGS_MASK) != 0) {
                    return std::unexpected(RoundError::OUT_OF_RANGE);
                }

                frame.plays_back = (flags & FLAG_PLAYS_BACK) != 0;
                frame.records = (flags & FLAG_RECORDS) != 0;
                frame.online = (flags & FLAG_ONLINE) != 0;
                frame.replay_again = (flags & FLAG_REPLAY_AGAIN) != 0;
            }

            if ((mask & HAS_CAMERA) != 0) {
                if (!reader.has(12)) {
                    return std::unexpected(RoundError::BAD_LENGTH);
                }

                frame.pan_threshold = reader.s32();
                frame.camera_rest = reader.s32();
                frame.phase = reader.s32();
            }

            if (presence_mask(frame) != mask) {
                return std::unexpected(RoundError::NON_CANONICAL);
            }

            if (const auto error = validate_action_bits(frame, rules.action_count)) {
                return std::unexpected(*error);
            }

            team.frames.push_back(frame);
        }

        payload.teams.push_back(std::move(team));
    }

    if (reader.remaining() != 0) {
        return std::unexpected(RoundError::TRAILING_BYTES);
    }

    return payload;
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_reveal_envelope(const RoundNonce& nonce,
                                                                            std::span<const std::uint8_t> payload) {
    if (payload.size() > ROUND_MAX_PAYLOAD_SIZE) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    return build_reveal_envelope(nonce, payload);
}

std::expected<RevealEnvelope, RoundError> decode_reveal_envelope(std::span<const std::uint8_t> bytes,
                                                                 std::size_t max_payload_bytes) {
    if (bytes.size() < ROUND_ENVELOPE_HEADER_SIZE) {
        return std::unexpected(RoundError::BAD_LENGTH);
    }

    if (bytes.size() > ROUND_ENVELOPE_HEADER_SIZE + clamp_max_payload(max_payload_bytes)) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    ByteReader reader(bytes);
    RevealEnvelope envelope;
    const auto nonce_bytes = reader.take(ROUND_NONCE_SIZE);
    std::ranges::copy(nonce_bytes, envelope.nonce.begin());
    const std::uint32_t payload_size = reader.u32();
    if (payload_size != reader.remaining()) {
        return std::unexpected(RoundError::BAD_LENGTH);
    }

    const auto payload = reader.take(payload_size);
    envelope.payload.assign(payload.begin(), payload.end());
    return envelope;
}

std::vector<std::uint8_t> encode_commit(const CommitMessage& message) {
    std::vector<std::uint8_t> out;
    out.reserve(COMMIT_MESSAGE_SIZE);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::COMMIT));
    append_u32(out, message.round);
    out.insert(out.end(), message.hash.begin(), message.hash.end());
    return out;
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_close_list(const CloseListMessage& message,
                                                                       std::size_t max_peers) {
    if (message.entries.size() > max_peers) {
        return std::unexpected(RoundError::OUT_OF_RANGE);
    }

    std::vector<std::uint8_t> out;
    out.reserve(CLOSE_HEADER_SIZE + message.entries.size() * CLOSE_ENTRY_SIZE);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::CLOSE_LIST));
    append_u32(out, message.round);
    append_u8(out, static_cast<std::uint8_t>(message.entries.size()));

    bool has_previous = false;
    std::uint8_t previous = 0;
    for (const CloseEntry& entry : message.entries) {
        if (entry.peer >= max_peers) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (has_previous && entry.peer <= previous) {
            return std::unexpected(RoundError::NOT_SORTED);
        }

        has_previous = true;
        previous = entry.peer;
        append_u8(out, entry.peer);
        out.insert(out.end(), entry.hash.begin(), entry.hash.end());
    }

    return out;
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_reveal_chunk(const RevealChunkMessage& message,
                                                                         std::size_t max_payload_bytes) {
    if (const auto error = validate_chunk_header(message.total_size, message.chunk_index, message.chunk_count,
                                                 message.data.size(), max_payload_bytes)) {
        return std::unexpected(*error);
    }

    std::vector<std::uint8_t> out;
    out.reserve(CHUNK_HEADER_SIZE + message.data.size());
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::REVEAL_CHUNK));
    append_u32(out, message.round);
    append_u32(out, message.total_size);
    append_u16(out, message.chunk_index);
    append_u16(out, message.chunk_count);
    append_u16(out, static_cast<std::uint16_t>(message.data.size()));
    out.insert(out.end(), message.data.begin(), message.data.end());
    return out;
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_peer_left(const PeerLeftMessage& message,
                                                                      std::size_t max_peers) {
    if (message.peer >= max_peers || !valid_fault(std::to_underlying(message.fault))) {
        return std::unexpected(RoundError::OUT_OF_RANGE);
    }

    std::vector<std::uint8_t> out;
    out.reserve(PEER_LEFT_SIZE);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::PEER_LEFT));
    append_u32(out, message.round);
    append_u8(out, message.peer);
    append_u8(out, std::to_underlying(message.fault));
    return out;
}

std::expected<std::vector<std::uint8_t>, RoundError> encode_round_final(const RoundFinalMessage& message,
                                                                        std::size_t max_peers) {
    if (max_peers == 0 || max_peers > MAX_PEERS || message.verified.size() > max_peers ||
        message.left.size() > max_peers) {
        return std::unexpected(RoundError::OUT_OF_RANGE);
    }

    std::vector<std::uint8_t> out;
    out.reserve(2 + 4 + 1 + message.verified.size() + 1 + message.left.size() * 2);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::ROUND_FINAL));
    append_u32(out, message.round);
    append_u8(out, static_cast<std::uint8_t>(message.verified.size()));

    std::uint32_t seen = 0;
    bool has_previous = false;
    std::uint8_t previous = 0;
    for (const std::uint8_t peer : message.verified) {
        if (peer >= max_peers) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (has_previous && peer <= previous) {
            return std::unexpected(RoundError::NOT_SORTED);
        }

        has_previous = true;
        previous = peer;
        seen |= std::uint32_t{1} << peer;
        append_u8(out, peer);
    }

    append_u8(out, static_cast<std::uint8_t>(message.left.size()));
    has_previous = false;
    previous = 0;
    for (const RoundFinalFault& entry : message.left) {
        if (entry.peer >= max_peers || !valid_fault(std::to_underlying(entry.fault)) ||
            (seen & (std::uint32_t{1} << entry.peer)) != 0) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (has_previous && entry.peer <= previous) {
            return std::unexpected(RoundError::NOT_SORTED);
        }

        has_previous = true;
        previous = entry.peer;
        append_u8(out, entry.peer);
        append_u8(out, std::to_underlying(entry.fault));
    }

    return out;
}

std::expected<RoundMessage, RoundError> decode_round_message(std::span<const std::uint8_t> bytes, std::size_t max_peers,
                                                             std::size_t max_payload_bytes) {
    if (bytes.size() < 2 || bytes.size() > FRAME_CAPACITY) {
        return std::unexpected(RoundError::BAD_LENGTH);
    }

    ByteReader reader(bytes);
    if (reader.u8() != ROUND_WIRE_VERSION) {
        return std::unexpected(RoundError::BAD_VERSION);
    }

    switch (static_cast<RoundMessageKind>(reader.u8())) {
    case RoundMessageKind::COMMIT: {
        if (bytes.size() != COMMIT_MESSAGE_SIZE) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        CommitMessage message{.round = reader.u32(), .hash = {}};
        std::ranges::copy(reader.take(sha256::DIGEST_SIZE), message.hash.begin());
        return message;
    }
    case RoundMessageKind::CLOSE_LIST: {
        if (!reader.has(5)) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        CloseListMessage message{.round = reader.u32(), .entries = {}};
        const std::uint8_t count = reader.u8();
        if (count > max_peers) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (reader.remaining() != std::size_t{count} * CLOSE_ENTRY_SIZE) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        message.entries.reserve(count);
        bool has_previous = false;
        std::uint8_t previous = 0;
        for (std::uint8_t index = 0; index < count; ++index) {
            CloseEntry entry{.peer = reader.u8(), .hash = {}};
            std::ranges::copy(reader.take(sha256::DIGEST_SIZE), entry.hash.begin());
            if (entry.peer >= max_peers) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (has_previous && entry.peer <= previous) {
                return std::unexpected(RoundError::NOT_SORTED);
            }

            has_previous = true;
            previous = entry.peer;
            message.entries.push_back(entry);
        }

        return message;
    }
    case RoundMessageKind::REVEAL_CHUNK: {
        if (!reader.has(14)) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        RevealChunkMessage message{.round = reader.u32(),
                                   .total_size = reader.u32(),
                                   .chunk_index = reader.u16(),
                                   .chunk_count = reader.u16(),
                                   .data = {}};
        const std::uint16_t chunk_len = reader.u16();
        if (reader.remaining() != chunk_len) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        if (const auto error = validate_chunk_header(message.total_size, message.chunk_index, message.chunk_count,
                                                     chunk_len, max_payload_bytes)) {
            return std::unexpected(*error);
        }

        const auto chunk = reader.take(chunk_len);
        message.data.assign(chunk.begin(), chunk.end());
        return message;
    }
    case RoundMessageKind::PEER_LEFT: {
        if (bytes.size() != PEER_LEFT_SIZE) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        const std::uint32_t round = reader.u32();
        const std::uint8_t peer = reader.u8();
        const std::uint8_t raw_fault = reader.u8();
        if (peer >= max_peers || !valid_fault(raw_fault)) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        return PeerLeftMessage{.round = round, .peer = peer, .fault = static_cast<RoundPeerFault>(raw_fault)};
    }
    case RoundMessageKind::ROUND_FINAL: {
        if (max_peers == 0 || max_peers > MAX_PEERS) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (!reader.has(6)) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        RoundFinalMessage message{.round = reader.u32(), .verified = {}, .left = {}};
        const std::uint8_t verified_count = reader.u8();
        if (verified_count > max_peers || !reader.has(std::size_t{verified_count} + 1)) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        message.verified.reserve(verified_count);
        std::uint32_t seen = 0;
        bool has_previous = false;
        std::uint8_t previous = 0;
        for (std::uint8_t index = 0; index < verified_count; ++index) {
            const std::uint8_t peer = reader.u8();
            if (peer >= max_peers) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (has_previous && peer <= previous) {
                return std::unexpected(RoundError::NOT_SORTED);
            }

            has_previous = true;
            previous = peer;
            seen |= std::uint32_t{1} << peer;
            message.verified.push_back(peer);
        }

        const std::uint8_t left_count = reader.u8();
        if (left_count > max_peers || reader.remaining() != std::size_t{left_count} * 2) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        message.left.reserve(left_count);
        has_previous = false;
        previous = 0;
        for (std::uint8_t index = 0; index < left_count; ++index) {
            const std::uint8_t peer = reader.u8();
            const std::uint8_t raw_fault = reader.u8();
            if (peer >= max_peers || !valid_fault(raw_fault) || (seen & (std::uint32_t{1} << peer)) != 0) {
                return std::unexpected(RoundError::OUT_OF_RANGE);
            }

            if (has_previous && peer <= previous) {
                return std::unexpected(RoundError::NOT_SORTED);
            }

            has_previous = true;
            previous = peer;
            message.left.push_back({.peer = peer, .fault = static_cast<RoundPeerFault>(raw_fault)});
        }

        return message;
    }
    default:
        return std::unexpected(RoundError::BAD_KIND);
    }
}

std::expected<std::vector<std::vector<std::uint8_t>>, RoundError> chunk_round_reveal(
    std::uint32_t round, const RoundNonce& nonce, std::span<const std::uint8_t> payload,
    std::size_t max_payload_bytes) {
    const std::size_t limit = clamp_max_payload(max_payload_bytes);
    if (payload.size() > limit) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    const std::vector<std::uint8_t> envelope = build_reveal_envelope(nonce, payload);
    const auto total_size = static_cast<std::uint32_t>(envelope.size());
    const std::uint16_t chunk_count = expected_chunk_count(total_size);
    std::vector<std::vector<std::uint8_t>> chunks;
    chunks.reserve(chunk_count);

    for (std::uint16_t index = 0; index < chunk_count; ++index) {
        const std::size_t offset = std::size_t{index} * ROUND_MAX_CHUNK_DATA_SIZE;
        const std::size_t length = expected_chunk_len(total_size, index, chunk_count);
        const RevealChunkMessage message{
            .round = round,
            .total_size = total_size,
            .chunk_index = index,
            .chunk_count = chunk_count,
            .data = {envelope.begin() + static_cast<std::ptrdiff_t>(offset),
                     envelope.begin() + static_cast<std::ptrdiff_t>(offset + length)},
        };
        chunks.push_back(encode_reveal_chunk(message, limit).value());
    }

    return chunks;
}

RevealReassembler::RevealReassembler(std::uint32_t round, std::size_t max_payload_bytes)
    : round_(round)
    , max_payload_bytes_(clamp_max_payload(max_payload_bytes)) {}

void RevealReassembler::reset(std::uint32_t round, std::size_t max_payload_bytes) {
    round_ = round;
    max_payload_bytes_ = clamp_max_payload(max_payload_bytes);
    total_size_ = 0;
    chunk_count_ = 0;
    received_count_ = 0;
    buffer_.clear();
    received_.clear();
}

std::expected<std::optional<RevealEnvelope>, RoundError> RevealReassembler::push(const RevealChunkMessage& chunk) {
    if (chunk.round != round_) {
        return std::unexpected(RoundError::WRONG_ROUND);
    }

    if (const auto error = validate_chunk_header(chunk.total_size, chunk.chunk_index, chunk.chunk_count,
                                                 chunk.data.size(), max_payload_bytes_)) {
        return std::unexpected(*error);
    }

    if (chunk_count_ == 0) {
        total_size_ = chunk.total_size;
        chunk_count_ = chunk.chunk_count;
        buffer_.assign(total_size_, 0);
        received_.assign(chunk_count_, false);
    } else if (chunk.total_size != total_size_) {
        return std::unexpected(RoundError::BAD_CHUNK);
    }

    if (received_.at(chunk.chunk_index)) {
        return std::unexpected(RoundError::DUPLICATE_CHUNK);
    }

    const std::size_t offset = std::size_t{chunk.chunk_index} * ROUND_MAX_CHUNK_DATA_SIZE;
    std::ranges::copy(chunk.data, buffer_.begin() + static_cast<std::ptrdiff_t>(offset));
    received_.at(chunk.chunk_index) = true;
    ++received_count_;

    if (received_count_ < chunk_count_) {
        return std::nullopt;
    }

    return decode_reveal_envelope(buffer_, max_payload_bytes_);
}

}  // namespace wh::protocol::session
