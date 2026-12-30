// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::commands -- match commands as WA.exe 3.8.1 puts them on the
// network and into .WAgame replays.
//
// A command is an id and a payload the engine reads as little-endian 32-bit
// words (some commands use 16-bit halves, text or raw bytes). On the wire the
// first byte is the opcode, which is the id except for blobs (id 112), whose
// opcode 0x70-0x73 also carries bits 8-9 of the blob length. Which commands a
// stream carries, and how, depends on the stream: network streams (the mode is
// the sender's slot), replay files (mode -1 or -3) and routed replays (mode -2),
// at the protocol (logic) version and, for replays, the file format version.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace wh::protocol::commands {

// The ids the protocol code refers to by name; every other id is just a number.
enum class Id : std::uint8_t {
    FRAME_END = 2,
    TEAM_CONTROL = 6,
    SYNC_CHECKSUM = 8,
    START_CHECKSUM = 9,
    // How far a peer's loading screen is, in percent, sent each 4% (the
    // loading screen).
    LOADING_PERCENT = 10,
    // A player's timing, or a player quitting.
    TIMING_REPORT = 12,
    TEAM_STATUS = 13,
    CHAT = 15,
    PATCHED_EXE_REPORT = 103,
    TEAM_ROUTING = 104,
    // A participant's checksum that differed from the recording machine's own:
    // {checksum, participant}.
    CHECKSUM_DISAGREED = 107,
    // The ones the session pushes itself: a peer left {peer, reason}, a
    // packet that would not unpack {sender, length, bytes}, the rest of a
    // packet that would not decode, and a packet index that jumped {sender,
    // gap}.
    PLAYER_LEFT = 109,
    BAD_PACKET = 110,
    BAD_COMMANDS = 111,
    BLOB = 112,
    PACKETS_SKIPPED = 116,
    // WORMHEAD's own, which only its own replay files carry
    // (Stream::wormhead_commands): a round of simultaneous turns opens {the teams that
    // play it, team k as bit k - 1}, and a team's time in it is up {team}.
    // Numbered from the byte's end, away from WA.exe's opcodes.
    OPEN_ROUND = 240,
    TURN_TIME_UP = 241,
};

class Payload {
public:
    static constexpr std::size_t CAPACITY = 0x408;

    [[nodiscard]] std::int32_t word(std::size_t index) const;
    void set_word(std::size_t index, std::int32_t value);

    [[nodiscard]] std::span<std::uint8_t> bytes() { return bytes_; }

    [[nodiscard]] std::span<const std::uint8_t> bytes() const { return bytes_; }

    friend bool operator==(const Payload&, const Payload&) = default;

private:
    std::array<std::uint8_t, CAPACITY> bytes_{};
};

struct Command {
    Id id{};
    Payload payload;
    std::uint32_t payload_size = 0;  // the bytes of `payload` the command uses
};

// The stream modes below 0: where a replay's commands come from. A mode of
// 0 and above is a network stream's sender slot.
inline constexpr std::int32_t REPLAY_FILE_MODE = -1;    // a replay file
inline constexpr std::int32_t ROUTED_REPLAY_MODE = -2;  // a replay with peers, routed
inline constexpr std::int32_t ONLINE_REPLAY_MODE = -3;  // a replay file recorded online

struct Stream {
    std::int32_t mode = REPLAY_FILE_MODE;  // >= 0 network (the sender's slot), else one of the modes above
    std::int32_t protocol_version = 500;  // the logic version the stream is written at
    std::int32_t format_version = 20;     // the replay file format (decoding only)
    // The stream is a replay file of WORMHEAD's own, which carries the commands
    // of its rounds too.
    bool wormhead_commands = false;

    [[nodiscard]] constexpr bool network() const { return mode >= 0; }

    [[nodiscard]] constexpr bool file() const { return mode < 0; }
};

enum class EncodeError : std::uint8_t {
    NOT_CARRIED,      // the stream does not carry this command (WA.exe returns 0)
    NO_ROOM,          // `out` is too small (WA.exe returns 0xFFFFFFFF)
    INVALID_PAYLOAD,  // a text without terminator or a blob longer than the payload (WA.exe reads past the payload)
};

// Writes `command` and returns its length. Like WA.exe, the opcode lands in
// the first byte of `out` whenever `out` has one, even if nothing else is
// written.
std::expected<std::size_t, EncodeError> encode(const Command& command, const Stream& stream,
                                               std::span<std::uint8_t> out);

enum class DecodeError : std::uint8_t {
    NEED_MORE_BYTES,  // the command runs past `bytes` (WA.exe returns -1)
    NOT_A_COMMAND,    // the stream does not carry this opcode (WA.exe returns 0 and stops)
    CHAT_TOO_LONG,    // a network chat text over 280 bytes below protocol 3 (WA.exe returns -2)
};

struct Decoded {
    Command command;
    std::size_t size = 0;  // the bytes the command took
};

// Reads the command at the start of `bytes`. When a chat text has no
// terminator inside `bytes`, WA.exe reads one byte past its input and crashes
// unless that byte is zero; the library asks for more bytes instead.
std::expected<Decoded, DecodeError> decode(std::span<const std::uint8_t> bytes, const Stream& stream);

// WA.exe's own return values, for comparisons with the original.
std::int32_t original_result(const std::expected<Decoded, DecodeError>& decoded);
std::uint32_t original_result(const std::expected<std::size_t, EncodeError>& encoded);

}  // namespace wh::protocol::commands
