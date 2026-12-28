// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_messages.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>

namespace wh::protocol::session {

namespace {

constexpr std::string_view COMMIT_DOMAIN = "WORMHEAD-BR-COMMIT-V3";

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

constexpr std::size_t COMMIT_MESSAGE_SIZE = 2 + 4 + 4 + sha256::DIGEST_SIZE;
constexpr std::size_t CLOSE_HEADER_SIZE = 2 + 4 + 1;
constexpr std::size_t CLOSE_ENTRY_SIZE = 1 + 4 + sha256::DIGEST_SIZE;
constexpr std::size_t CHUNK_HEADER_SIZE = 2 + 4 + 4 + 2 + 2 + 2;
constexpr std::size_t PEER_LEFT_SIZE = 2 + 4 + 1 + 1;
constexpr std::size_t PROGRESS_MESSAGE_SIZE = 2 + 4;
constexpr std::size_t CLOSING_MESSAGE_SIZE = 2 + 4 + 1;
constexpr int VARINT_BITS = 7;
constexpr std::uint8_t VARINT_MORE = 0x80;

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) { out.push_back(value); }

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value));
    append_u8(out, static_cast<std::uint8_t>(value >> 8));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u16(out, static_cast<std::uint16_t>(value));
    append_u16(out, static_cast<std::uint16_t>(value >> 16));
}

// Seven bits a byte, the lowest first, each byte but the last marked.
void append_varint(std::vector<std::uint8_t>& out, std::uint32_t value) {
    while (value >= VARINT_MORE) {
        append_u8(out, static_cast<std::uint8_t>(value | VARINT_MORE));
        value >>= VARINT_BITS;
    }

    append_u8(out, static_cast<std::uint8_t>(value));
}

// A signed value with its sign in the lowest bit, so that small ones are short.
void append_signed(std::vector<std::uint8_t>& out, std::int32_t value) {
    const auto bits = static_cast<std::uint32_t>(value);
    append_varint(out, value < 0 ? ~(bits << 1U) : bits << 1U);
}

// Reads a varint into `value`: whether it is there and in its shortest form.
std::optional<RoundError> read_varint(ByteReader& reader, std::uint32_t& value) {
    std::uint64_t read = 0;
    for (int shift = 0; shift < 32; shift += VARINT_BITS) {
        if (!reader.has(1)) {
            return RoundError::BAD_LENGTH;
        }

        const std::uint8_t byte = reader.u8();
        read |= std::uint64_t{static_cast<std::uint8_t>(byte & ~VARINT_MORE)} << shift;
        if ((byte & VARINT_MORE) == 0) {
            if ((byte == 0 && shift != 0) || read > std::numeric_limits<std::uint32_t>::max()) {
                return RoundError::NON_CANONICAL;
            }

            value = static_cast<std::uint32_t>(read);
            return std::nullopt;
        }
    }

    return RoundError::NON_CANONICAL;
}

std::optional<RoundError> read_signed(ByteReader& reader, std::int32_t& value) {
    std::uint32_t bits = 0;
    if (const auto error = read_varint(reader, bits)) {
        return error;
    }

    value = static_cast<std::int32_t>((bits & 1U) != 0 ? ~(bits >> 1U) : bits >> 1U);
    return std::nullopt;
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

// What of `frame` its entry says after `before`, the frame before it.
std::uint8_t entry_mask(const RoundActionFrame& frame, const RoundActionFrame& before) {
    const auto bit = [](bool said, std::uint8_t value) { return said ? value : std::uint8_t{0}; };
    std::uint8_t mask = 0;
    mask |= bit(frame.held[0] != before.held[0], HAS_HELD_0);
    mask |= bit(frame.held[1] != before.held[1], HAS_HELD_1);
    mask |= bit(frame.repeated[0] != 0, HAS_REPEATED_0);
    mask |= bit(frame.repeated[1] != 0, HAS_REPEATED_1);
    mask |= bit(frame.motion_dx != 0 || frame.motion_dy != 0, HAS_MOTION);
    mask |= bit(frame.elapsed != before.elapsed, HAS_ELAPSED);
    mask |= bit(frame.step_state != before.step_state || frame_flags(frame) != frame_flags(before), HAS_ENGINE_FLAGS);
    mask |= bit(frame.pan_threshold != before.pan_threshold || frame.camera_rest != before.camera_rest ||
                    frame.phase != before.phase,
                HAS_CAMERA);
    return mask;
}

// A frame in which nothing is held, pressed or moved, which a team's input
// leaves out.
bool idle_frame(const RoundActionFrame& frame) {
    RoundActionFrame idle;
    idle.frame_index = frame.frame_index;
    return frame == idle;
}

// The frame after `before` if no entry says otherwise.
RoundActionFrame following(const RoundActionFrame& before) {
    RoundActionFrame next = before;
    next.motion_dx = 0;
    next.motion_dy = 0;
    next.repeated = {};
    return next;
}

void append_entry(std::vector<std::uint8_t>& out, std::uint32_t gap, std::uint8_t mask, const RoundActionFrame& frame) {
    append_varint(out, gap);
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
        append_signed(out, frame.motion_dx);
        append_signed(out, frame.motion_dy);
    }

    if ((mask & HAS_ELAPSED) != 0) {
        append_varint(out, static_cast<std::uint32_t>(frame.elapsed));
    }

    if ((mask & HAS_ENGINE_FLAGS) != 0) {
        append_signed(out, frame.step_state);
        append_u8(out, frame_flags(frame));
    }

    if ((mask & HAS_CAMERA) != 0) {
        append_signed(out, frame.pan_threshold);
        append_signed(out, frame.camera_rest);
        append_signed(out, frame.phase);
    }
}

// Reads into `frame`, which holds what lasts from the frame before it, the
// fields its entry's mask names.
std::optional<RoundError> read_entry(ByteReader& reader, std::uint8_t mask, RoundActionFrame& frame) {
    constexpr std::array WORDS{HAS_HELD_0, HAS_HELD_1, HAS_REPEATED_0, HAS_REPEATED_1};
    for (std::size_t word = 0; word < WORDS.size(); ++word) {
        if ((mask & WORDS.at(word)) == 0) {
            continue;
        }

        if (!reader.has(sizeof(std::uint64_t))) {
            return RoundError::BAD_LENGTH;
        }

        auto& words = word < ROUND_ACTION_WORDS ? frame.held : frame.repeated;
        words.at(word % ROUND_ACTION_WORDS) = read_u64(reader);
    }

    std::optional<RoundError> error;
    const auto read = [&](std::int32_t& value) {
        if (!error) {
            error = read_signed(reader, value);
        }
    };
    if ((mask & HAS_MOTION) != 0) {
        read(frame.motion_dx);
        read(frame.motion_dy);
    }

    if (!error && (mask & HAS_ELAPSED) != 0) {
        std::uint32_t elapsed = 0;
        error = read_varint(reader, elapsed);
        if (!error && elapsed > static_cast<std::uint32_t>(ROUND_MAX_FRAME_ELAPSED)) {
            error = RoundError::OUT_OF_RANGE;
        }

        frame.elapsed = static_cast<std::int32_t>(elapsed);
    }

    if ((mask & HAS_ENGINE_FLAGS) != 0) {
        read(frame.step_state);
        if (error) {
            return error;
        }

        if (!reader.has(1)) {
            return RoundError::BAD_LENGTH;
        }

        const std::uint8_t flags = reader.u8();
        if ((flags & ~VALID_FLAGS_MASK) != 0) {
            return RoundError::OUT_OF_RANGE;
        }

        frame.plays_back = (flags & FLAG_PLAYS_BACK) != 0;
        frame.records = (flags & FLAG_RECORDS) != 0;
        frame.online = (flags & FLAG_ONLINE) != 0;
        frame.replay_again = (flags & FLAG_REPLAY_AGAIN) != 0;
    }

    if ((mask & HAS_CAMERA) != 0) {
        read(frame.pan_threshold);
        read(frame.camera_rest);
        read(frame.phase);
    }

    return error;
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
           raw <= std::to_underlying(RoundPeerFault::OTHER_VERSION);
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

// One team's entries; `count` is how many there are.
std::expected<std::vector<std::uint8_t>, RoundError> encode_entries(const RoundTeamInput& team,
                                                                    const RoundValidation& rules,
                                                                    std::uint16_t& count) {
    std::vector<std::uint8_t> out;
    RoundActionFrame before;
    std::uint32_t next_index = 0;   // the first frame no entry has passed
    std::uint32_t entry_index = 0;  // the frame the next entry's gap counts from
    const auto say = [&](const RoundActionFrame& frame, std::uint32_t index) {
        if (const std::uint8_t mask = entry_mask(frame, before); mask != 0) {
            append_entry(out, index - entry_index, mask, frame);
            entry_index = index + 1;
            ++count;
        }

        before = frame;
        next_index = index + 1;
    };
    for (const RoundActionFrame& frame : team.frames) {
        if (frame.frame_index >= team.frame_count || frame.elapsed < 0 || frame.elapsed > ROUND_MAX_FRAME_ELAPSED) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        if (frame.frame_index < next_index) {
            return std::unexpected(RoundError::NOT_SORTED);
        }

        if (const auto error = validate_action_bits(frame, rules.action_count)) {
            return std::unexpected(*error);
        }

        if (idle_frame(frame)) {
            return std::unexpected(RoundError::NON_CANONICAL);
        }

        // The frames left out since the last one are idle.
        if (frame.frame_index != next_index) {
            say(RoundActionFrame{}, next_index);
        }

        say(frame, frame.frame_index);
        if (out.size() > rules.max_payload_bytes) {
            return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
        }
    }

    if (next_index < team.frame_count) {
        say(RoundActionFrame{}, next_index);
    }

    return out;
}

// Reads one team's `count` entries into its frames.
std::optional<RoundError> read_entries(ByteReader& reader, std::uint16_t count, const RoundValidation& rules,
                                       RoundTeamInput& team) {
    RoundActionFrame current;
    std::uint32_t next_index = 0;
    const auto keep = [&] {
        current.frame_index = static_cast<std::uint16_t>(next_index);
        if (!idle_frame(current)) {
            team.frames.push_back(current);
        }

        ++next_index;
    };
    for (std::uint16_t entry = 0; entry < count; ++entry) {
        std::uint32_t gap = 0;
        if (const auto error = read_varint(reader, gap)) {
            return error;
        }

        if (gap >= std::uint32_t{team.frame_count} - next_index) {
            return RoundError::OUT_OF_RANGE;
        }

        for (; gap != 0; --gap) {
            current = following(current);
            keep();
        }

        if (!reader.has(1)) {
            return RoundError::BAD_LENGTH;
        }

        const std::uint8_t mask = reader.u8();
        const RoundActionFrame before = current;
        current = following(current);
        if (const auto error = read_entry(reader, mask, current)) {
            return error;
        }

        if (mask == 0 || entry_mask(current, before) != mask) {
            return RoundError::NON_CANONICAL;
        }

        if (const auto error = validate_action_bits(current, rules.action_count)) {
            return error;
        }

        keep();
    }

    while (next_index < team.frame_count) {
        current = following(current);
        keep();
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
        std::uint16_t entries = 0;
        const auto encoded = encode_entries(team, rules, entries);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }

        append_u8(out, team.team);
        append_u16(out, team.frame_count);
        append_u16(out, entries);
        out.insert(out.end(), encoded->begin(), encoded->end());
        if (out.size() > rules.max_payload_bytes) {
            return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
        }
    }

    return out;
}

std::expected<RoundPayload, RoundError> longest_round_payload(const RoundPayload& payload,
                                                              const RoundValidation& rules) {
    const auto whole = encode_round_payload(payload, rules);
    if (whole) {
        return payload;
    }

    if (whole.error() != RoundError::PAYLOAD_TOO_LARGE || payload.teams.empty()) {
        return std::unexpected(whole.error());
    }

    // The first `count` frames of the last team's recording.
    const auto cut = [&payload](std::uint32_t count) {
        RoundPayload shorter = payload;
        RoundTeamInput& team = shorter.teams.back();
        team.frame_count = static_cast<std::uint16_t>(count);
        std::erase_if(team.frames, [count](const RoundActionFrame& frame) { return frame.frame_index >= count; });
        return shorter;
    };
    // A longer recording never takes fewer bytes.
    const auto counts = std::views::iota(std::uint32_t{0}, std::uint32_t{payload.teams.back().frame_count} + 1);
    const auto too_long = std::ranges::partition_point(
        counts, [&](std::uint32_t count) { return encode_round_payload(cut(count), rules).has_value(); });
    if (too_long == counts.begin()) {
        return std::unexpected(RoundError::PAYLOAD_TOO_LARGE);
    }

    return cut(*std::ranges::prev(too_long));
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
        if (const auto error = read_entries(reader, entry_count, rules, team)) {
            return std::unexpected(*error);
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
    append_u32(out, message.start_checksum);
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
        append_u32(out, entry.start_checksum);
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

namespace {

bool is_closing_reason(std::uint8_t raw) {
    return raw >= std::to_underlying(RoundClosing::STOOD_STILL) && raw <= std::to_underlying(RoundClosing::TIME_OVER);
}

}  // namespace

std::vector<std::uint8_t> encode_progress(const ProgressMessage& message) {
    std::vector<std::uint8_t> out;
    out.reserve(PROGRESS_MESSAGE_SIZE);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::PROGRESS));
    append_u32(out, message.round);
    return out;
}

std::vector<std::uint8_t> encode_closing(const ClosingMessage& message) {
    std::vector<std::uint8_t> out;
    out.reserve(CLOSING_MESSAGE_SIZE);
    append_u8(out, ROUND_WIRE_VERSION);
    append_u8(out, std::to_underlying(RoundMessageKind::CLOSING));
    append_u32(out, message.round);
    append_u8(out, std::to_underlying(message.reason));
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

        CommitMessage message{.round = reader.u32(), .start_checksum = reader.u32(), .hash = {}};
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
            CloseEntry entry{.peer = reader.u8(), .start_checksum = reader.u32(), .hash = {}};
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
    case RoundMessageKind::PROGRESS:
        if (bytes.size() != PROGRESS_MESSAGE_SIZE) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        return ProgressMessage{.round = reader.u32()};
    case RoundMessageKind::CLOSING: {
        if (bytes.size() != CLOSING_MESSAGE_SIZE) {
            return std::unexpected(RoundError::BAD_LENGTH);
        }

        const std::uint32_t round = reader.u32();
        const std::uint8_t reason = reader.u8();
        if (!is_closing_reason(reason)) {
            return std::unexpected(RoundError::OUT_OF_RANGE);
        }

        return ClosingMessage{.round = round, .reason = static_cast<RoundClosing>(reason)};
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
