// SPDX-License-Identifier: GPL-3.0-or-later
// Match commands on the wire, as WA.exe encodes and decodes them; both sides
// were checked against WA.exe.
#include <wh/protocol/commands.hh>

#include <wh/protocol/bytes.hh>
#include <wh/protocol/wagame.hh>

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

namespace wh::protocol::commands {

std::int32_t Payload::word(std::size_t index) const {
    ByteReader reader{std::span(bytes_).subspan(index * 4, 4)};
    return reader.s32();
}

void Payload::set_word(std::size_t index, std::int32_t value) {
    ByteWriter writer{std::span(bytes_).subspan(index * 4, 4)};
    writer.u32(static_cast<std::uint32_t>(value));
}

namespace {

constexpr std::uint8_t opcode_of(Id id) { return static_cast<std::uint8_t>(id); }

// The longest chat text a decoded command keeps, where the text sits in the
// payload, and the largest blob the payload holds after its two leading words.
constexpr std::size_t MAX_CHAT_LENGTH = 0x118;
constexpr std::size_t TEXT_OFFSET = 0x0C;
constexpr std::size_t MAX_BLOB_LENGTH = Payload::CAPACITY - 8;

// The opcode tables below list several case labels per line, which
// clang-format would split one per line.
// clang-format off

// The worm actions and other commands that carry a single byte.
constexpr bool is_single_byte_command(std::uint8_t opcode) {
    switch (opcode) {
    case 30: case 31: case 32: case 33: case 36: case 37: case 38: case 39:
    case 43: case 44: case 45: case 46: case 67:
        return true;
    default:
        return false;
    }
}

// WORMHEAD's own commands, which its own replay files carry alone.
constexpr bool is_wormhead_command(std::uint8_t opcode) {
    return opcode == opcode_of(Id::OPEN_ROUND) || opcode == opcode_of(Id::TURN_TIME_UP);
}

bool carries_wormhead_commands(const Stream& stream) {
    return stream.file() && stream.format_version >= wagame::WORMHEAD_FORMAT;
}

// Which commands WA.exe writes to a stream, and WORMHEAD to its own files.
bool encoder_writes(std::uint8_t opcode, const Stream& stream) {
    if (is_single_byte_command(opcode)) {
        return true;
    }
    if (is_wormhead_command(opcode)) {
        return carries_wormhead_commands(stream);
    }
    switch (opcode) {
    case 2: case 6: case 8: case 9: case 12: case 13: case 15: case 17: case 18: case 19: case 23:
    case 47: case 48: case 49: case 50: case 51:
        return true;
    case 0:
        return stream.mode < REPLAY_FILE_MODE;
    case 10:
        return stream.network() || stream.mode == ROUTED_REPLAY_MODE;
    case 14: case 96: case 97:
        return stream.protocol_version < -1;
    case 22: case 58:
        return stream.file() || stream.protocol_version < -1;
    case 26: case 27:
        return stream.protocol_version >= -1;
    case 98:
        return stream.protocol_version >= 0x1D;
    case 103: case 107: case 108: case 109: case 110: case 111: case 116:
        return stream.file();
    case 104:
        return stream.mode == ROUTED_REPLAY_MODE;
    case 112:
        return stream.file() || stream.protocol_version >= 0x79;
    default:
        return false;
    }
}

// Which opcodes WA.exe accepts from a stream, and WORMHEAD from its own files.
bool decoder_accepts(std::uint8_t opcode, const Stream& stream) {
    if (is_single_byte_command(opcode)) {
        return true;
    }
    if (is_wormhead_command(opcode)) {
        return carries_wormhead_commands(stream);
    }
    const std::int32_t format = stream.format_version;
    switch (opcode) {
    case 2: case 6: case 8: case 9: case 12: case 15: case 17: case 18: case 19: case 23:
    case 47: case 48: case 49: case 50: case 51:
        return true;
    case 0:
        return stream.mode < REPLAY_FILE_MODE;
    case 10:
        return stream.network() || (stream.mode == ROUTED_REPLAY_MODE && format >= 0x0D);
    case 13:
        return stream.network() || format >= 5;
    case 14: case 96: case 97:
        return stream.protocol_version < -1;
    case 22: case 58:
        return stream.file() || stream.protocol_version < -1;
    case 26: case 27:
        return stream.protocol_version >= -1;
    case 98:
        return stream.protocol_version >= 0x1D;
    case 99:
        return stream.file() && format >= 12 && format <= 16;
    case 102:
        return stream.file() && format == 0x0B;
    case 103:
        return stream.file() && format >= 0x0C;
    case 104:
        return stream.mode == ROUTED_REPLAY_MODE && format >= 0x0D;
    case 107:
        return stream.file() && format >= 0x0F;
    case 108: case 109: case 110: case 111:
        return stream.file() && format >= 0x11;
    case 112: case 113: case 114: case 115:
        return stream.network() ? stream.protocol_version >= 0x79 : format >= 0x11;
    case 116:
        return stream.file() && format >= 0x13;
    default:
        return false;
    }
}

// clang-format on

// Team status (13) carries its status byte on the network from protocol 0x11
// and in replays (decoding replays: from format 0x11).
bool team_status_has_status(const Stream& stream, bool decoding) {
    if (stream.protocol_version >= 0x11) {
        return true;
    }

    return stream.file() && (!decoding || stream.format_version >= 0x11);
}

// Team control (6) and team status (13) carry the team in replays from
// format 6; on the network the receiver takes the sender's slot.
bool replay_names_team(const Stream& stream) { return stream.file() && stream.format_version >= 6; }

// The bytes after the opcode, for a command the stream carries.
std::expected<std::vector<std::uint8_t>, EncodeError> encode_body(std::uint8_t opcode, const Payload& payload,
                                                                  const Stream& stream) {
    std::vector<std::uint8_t> body;
    const auto byte = [&body](std::uint8_t value) { body.push_back(value); };
    const auto word = [&body](std::int32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            body.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> shift));
        }
    };
    const auto copy = [&body](std::span<const std::uint8_t> values) {
        body.insert(body.end(), values.begin(), values.end());
    };
    const auto bytes = payload.bytes();
    // Some commands pack their first two words into the nibbles of one byte.
    const auto nibbles = [&bytes] { return static_cast<std::uint8_t>((bytes[0] << 4) + bytes[4]); };
    const auto blob_length = [&payload] -> std::optional<std::size_t> {
        const auto length = static_cast<std::uint32_t>(payload.word(1));
        if (length > MAX_BLOB_LENGTH) {
            return std::nullopt;
        }

        return length;
    };

    // clang-format off
    switch (opcode) {
    case 0: case 2: case 23: case 58: case 96: case 97: case 108:
        break;
    case 6:
        if (stream.file()) {
            byte(bytes[0]);
        }
        break;
    case 8:
        word(payload.word(0));
        word(payload.word(1));
        break;
    case 9:
        word(payload.word(0));
        break;
    case 10: case 14: case 22: case 26: case 27: case 98:
        byte(bytes[0]);
        break;
    case 12:
        byte(bytes[4]);
        word(payload.word(0));
        break;
    case 13:
        if (stream.file()) {
            byte(bytes[0]);
        }
        if (team_status_has_status(stream, false)) {
            byte(bytes[4]);
        }
        break;
    case 15: {
        const auto text = bytes.subspan(TEXT_OFFSET);
        const auto end = std::ranges::find(text, std::uint8_t{0});
        if (end == text.end()) {
            return std::unexpected(EncodeError::INVALID_PAYLOAD);
        }
        if (stream.file()) {
            byte(bytes[0]);
        }
        byte(bytes[4]);
        byte(bytes[8]);
        copy(text.first(static_cast<std::size_t>(end - text.begin()) + 1));
        break;
    }
    case 17:
        byte(bytes[0]);
        copy(bytes.subspan(4, 2));
        copy(bytes.subspan(8, 2));
        break;
    case 18: case 19: case 109:
        byte(bytes[0]);
        byte(bytes[4]);
        break;
    case 47: case 48: case 49:
        byte(nibbles());
        byte(bytes[8]);
        break;
    case 50:
        byte(nibbles());
        byte(bytes[0x0C]);
        byte(bytes[0x10]);
        copy(bytes.subspan(8, 4));
        break;
    case 51:
        byte(nibbles());
        byte(bytes[8]);
        byte(bytes[0x0C]);
        break;
    case 103: case 110: case 111: {
        const auto length = blob_length();
        if (!length) {
            return std::unexpected(EncodeError::INVALID_PAYLOAD);
        }
        byte(bytes[0]);
        byte(static_cast<std::uint8_t>(*length));
        byte(static_cast<std::uint8_t>(*length >> 8));
        copy(bytes.subspan(8, *length));
        break;
    }
    case 104:
        byte(bytes[0]);
        word(payload.word(1));
        break;
    case 107:
        byte(bytes[4]);
        word(payload.word(0));
        break;
    case 112: {
        const auto length = blob_length();
        if (!length) {
            return std::unexpected(EncodeError::INVALID_PAYLOAD);
        }
        if (stream.file()) {
            byte(bytes[0]);
        }
        byte(static_cast<std::uint8_t>(bytes[4] - 1u));  // length - 1; bits 8-9 are in the opcode
        copy(bytes.subspan(8, *length));
        break;
    }
    case 116:
        byte(bytes[0]);
        copy(bytes.subspan(4, 3));
        break;
    default:  // the single-byte commands, WORMHEAD's too
        byte(bytes[0]);
        break;
    }
    // clang-format on
    return body;
}

// Records which payload bytes a decoded command sets; their extent is the
// payload size WA.exe's decoder reports.
class PayloadBuilder {
public:
    explicit PayloadBuilder(Payload& payload) : payload_(payload) {}

    void word(std::size_t index, std::int32_t value) {
        payload_.set_word(index, value);
        extend(index * 4 + 4);
    }

    void bytes(std::size_t offset, std::span<const std::uint8_t> values) {
        std::ranges::copy(values, payload_.bytes().begin() + static_cast<std::ptrdiff_t>(offset));
        extend(offset + values.size());
    }

    [[nodiscard]] std::uint32_t size() const { return size_; }

private:
    void extend(std::size_t end) { size_ = std::max(size_, static_cast<std::uint32_t>(end)); }

    Payload& payload_;
    std::uint32_t size_ = 0;
};

// The bytes after the opcode, for an opcode the stream accepts. Each length
// check sits where WA.exe makes it, so a short input fails the same way.
std::optional<DecodeError> decode_body(std::uint8_t opcode, ByteReader& in, PayloadBuilder& out, const Stream& stream) {
    using enum DecodeError;
    const auto split_nibbles = [&out](std::uint8_t value) {
        out.word(0, value >> 4);
        out.word(1, value & 0x0F);
    };

    // clang-format off
    switch (opcode) {
    case 0: case 2: case 23: case 58: case 96: case 97: case 108:
        return std::nullopt;
    case 6: {
        if (!replay_names_team(stream)) {
            out.word(0, stream.mode);
            return std::nullopt;
        }
        if (!in.has(1)) {
            return NEED_MORE_BYTES;
        }
        const std::uint8_t team = in.u8();
        out.word(0, stream.format_version == 6 ? stream.mode : team);  // format 6 stores the mode instead
        return std::nullopt;
    }
    case 8: case 99: case 102:
        if (!in.has(8)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.s32());
        out.word(1, in.s32());
        return std::nullopt;
    case 9:
        if (!in.has(4)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.s32());
        return std::nullopt;
    case 10: case 14: case 26: case 27: case 98:
        if (!in.has(1)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        return std::nullopt;
    case 12:
    case 107: {
        if (!in.has(5)) {
            return NEED_MORE_BYTES;
        }
        const std::uint8_t first = in.u8();
        out.word(1, first);
        out.word(0, in.s32());
        return std::nullopt;
    }
    case 13: {
        const bool names_team = replay_names_team(stream);
        const bool has_status = team_status_has_status(stream, true);
        if (!in.has((names_team ? 1u : 0u) + (has_status ? 1u : 0u))) {
            return NEED_MORE_BYTES;
        }
        std::int32_t team = stream.mode;
        if (names_team) {
            const std::uint8_t named = in.u8();
            if (stream.format_version != 6) {  // format 6 stores the mode instead
                team = named;
            }
        }
        out.word(0, team);
        out.word(1, has_status ? in.s8() : 0x80);
        return std::nullopt;
    }
    case 15: {
        // Replays from format 5 name the team; older replays read the
        // recipient byte as the team too; the network takes the sender's slot.
        const bool names_team = stream.file() && stream.format_version >= 5;
        if (!in.has(names_team ? 3 : 2)) {
            return NEED_MORE_BYTES;
        }
        if (stream.network()) {
            out.word(0, stream.mode);
        } else if (names_team) {
            out.word(0, in.s8());
        } else {
            out.word(0, in.rest()[0]);
        }
        out.word(1, in.s8());
        out.word(2, in.s8());
        const auto text = in.rest();
        const auto end = std::ranges::find(text, std::uint8_t{0});
        if (end == text.end()) {
            return NEED_MORE_BYTES;
        }
        const auto length = static_cast<std::size_t>(end - text.begin());
        if (length > MAX_CHAT_LENGTH && stream.network() && stream.protocol_version < 3) {
            return CHAT_TOO_LONG;
        }
        const auto kept = text.first(std::min(length, MAX_CHAT_LENGTH));
        static constexpr std::array<std::uint8_t, 1> TERMINATOR{0};
        out.bytes(TEXT_OFFSET, kept);
        out.bytes(TEXT_OFFSET + kept.size(), TERMINATOR);
        in.take(length + 1);  // the whole text is consumed, however much is kept
        return std::nullopt;
    }
    case 17:
        if (!in.has(5)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, in.s16());
        out.word(2, in.s16());
        return std::nullopt;
    case 18: case 19:
        if (!in.has(2)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, in.s8());
        return std::nullopt;
    case 22:
        if (!in.has(1)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, 1);
        return std::nullopt;
    case 47: case 48: case 49: {
        if (!in.has(2)) {
            return NEED_MORE_BYTES;
        }
        split_nibbles(in.u8());
        const std::uint8_t value = in.u8();
        out.word(2, opcode == 47 && value == 0xFF ? -1 : value);  // 47 reads 0xFF through an 8-bit increment
        return std::nullopt;
    }
    case 50:
        if (!in.has(7)) {
            return NEED_MORE_BYTES;
        }
        split_nibbles(in.u8());
        out.word(3, in.s8());
        out.word(4, in.s8());
        out.bytes(8, in.take(4));
        return std::nullopt;
    case 51:
        if (!in.has(3)) {
            return NEED_MORE_BYTES;
        }
        split_nibbles(in.u8());
        out.word(2, in.u8());
        out.word(3, in.u8());
        return std::nullopt;
    case 103: case 110: case 111: {
        if (!in.has(3)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        const std::uint16_t length = in.u16();
        out.word(1, length);
        if (length > 0x400) {
            return NOT_A_COMMAND;
        }
        if (!in.has(length)) {
            return NEED_MORE_BYTES;
        }
        out.bytes(8, in.take(length));
        return std::nullopt;
    }
    case 104:
        if (!in.has(5)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, in.s32());
        return std::nullopt;
    case 109:
        if (!in.has(2)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, in.u8());
        return std::nullopt;
    case 112: case 113: case 114: case 115: {
        if (!in.has(stream.network() ? 1 : 2)) {
            return NEED_MORE_BYTES;
        }
        const std::int32_t sender = stream.network() ? stream.mode : in.s8();
        const std::size_t length = (static_cast<std::size_t>(opcode & 3) << 8) + in.u8() + 1;
        if (!in.has(length)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, sender);
        out.word(1, static_cast<std::int32_t>(length));
        out.bytes(8, in.take(length));
        return std::nullopt;
    }
    case 116:
        if (!in.has(4)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        out.word(1, in.s24());
        return std::nullopt;
    default:  // the single-byte commands, WORMHEAD's too
        if (!in.has(1)) {
            return NEED_MORE_BYTES;
        }
        out.word(0, in.u8());
        return std::nullopt;
    }
    // clang-format on
}

}  // namespace

std::expected<std::size_t, EncodeError> encode(const Command& command, const Stream& stream,
                                               std::span<std::uint8_t> out) {
    const std::uint8_t opcode = opcode_of(command.id);
    const bool carried = encoder_writes(opcode, stream);

    // WA.exe writes the opcode first, whether the stream carries the command
    // or not; a carried blob's opcode also holds bits 8-9 of (length - 1),
    // shifted as a 32-bit value.
    if (!out.empty()) {
        const auto blob_length = static_cast<std::uint32_t>(command.payload.word(1));
        out[0] =
            carried && command.id == Id::BLOB ? static_cast<std::uint8_t>(0x70u + ((blob_length - 1u) >> 8)) : opcode;
    }

    if (!carried) {
        return std::unexpected(EncodeError::NOT_CARRIED);
    }

    const auto body = encode_body(opcode, command.payload, stream);
    if (!body) {
        return std::unexpected(body.error());
    }

    if (out.size() < 1 + body->size()) {
        return std::unexpected(EncodeError::NO_ROOM);
    }

    std::ranges::copy(*body, out.begin() + 1);
    return 1 + body->size();
}

std::expected<Decoded, DecodeError> decode(std::span<const std::uint8_t> bytes, const Stream& stream) {
    if (bytes.empty()) {
        return std::unexpected(DecodeError::NEED_MORE_BYTES);
    }

    ByteReader in(bytes);
    const std::uint8_t opcode = in.u8();
    if (!decoder_accepts(opcode, stream)) {
        return std::unexpected(DecodeError::NOT_A_COMMAND);
    }

    Decoded decoded;
    const bool blob = opcode >= 112 && opcode <= 115;
    decoded.command.id = blob ? Id::BLOB : static_cast<Id>(opcode);
    PayloadBuilder out(decoded.command.payload);
    if (const auto error = decode_body(opcode, in, out, stream)) {
        return std::unexpected(*error);
    }

    decoded.command.payload_size = out.size();
    decoded.size = in.position();
    return decoded;
}

std::int32_t original_result(const std::expected<Decoded, DecodeError>& decoded) {
    if (decoded) {
        return static_cast<std::int32_t>(decoded->size);
    }

    // NeedMoreBytes, NotACommand, ChatTooLong
    static constexpr std::array<std::int32_t, 3> VALUES{-1, 0, -2};
    return VALUES[static_cast<std::size_t>(decoded.error())];
}

std::uint32_t original_result(const std::expected<std::size_t, EncodeError>& encoded) {
    if (encoded) {
        return static_cast<std::uint32_t>(*encoded);
    }

    return encoded.error() == EncodeError::NOT_CARRIED ? 0u : 0xFFFFFFFFu;
}

}  // namespace wh::protocol::commands
