// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lan -- how WA.exe 3.8.1 finds the games hosted on the local
// network. The LAN list broadcasts a query to UDP 17012 every two seconds;
// every host answers the asking address and port with its game's record (the
// record made at hosting). A game found is joined over TCP like a WormNET game
// (lobby/client.hh), with the game id "extern" instead of a WormNET id (the
// host compares it with its own, set the same way).
//
// A datagram is a u32 (the query's length; a host's answer leaves it 0), a
// u16 opcode, two bytes WA.exe never sets, then the opcode's fields, little
// endian.
//
// The host's side: a UDP socket on 17012 with address reuse and broadcasts
// allowed, which reads every datagram into one buffer (HostDiscovery) and
// answers a query with the game's record while the game is open. The record is
// also broadcast to 255.255.255.255:17012 when the game is hosted, when it
// starts with its joinable byte 0 and when the lobby comes back with it 1.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::lan {

// Where the queries go, and the port a host takes players on unless its
// record names another.
inline constexpr std::uint16_t DISCOVERY_PORT = 17012;
inline constexpr std::uint16_t DEFAULT_GAME_PORT = 17011;
// How often the LAN list asks again.
inline constexpr std::int64_t QUERY_INTERVAL_MS = 2000;
// The game id a LAN join request names ("extern").
inline constexpr std::string_view GAME_ID = "extern";

enum class Opcode : std::uint16_t {
    GAME = 2000,   // a host's record
    QUERY = 2001,  // the LAN list's question
};

inline constexpr std::size_t QUERY_SIZE = 8;
inline constexpr std::size_t GAME_SIZE = 188;
inline constexpr std::size_t GAME_NAME_SIZE = 30;
inline constexpr std::size_t HOST_NAME_SIZE = 30;
using Guid = std::array<std::uint8_t, 16>;
// The record's last GUID: the game's own; a record with another is not a WA
// game and the list leaves it out.
inline constexpr Guid APPLICATION_GUID{0x22, 0xC2, 0x40, 0x25, 0xA8, 0x6D, 0xD2, 0x11,
                                       0xBB, 0x5E, 0x00, 0xA0, 0xC9, 0x44, 0x6D, 0x67};
// The GUID before it, which every 3.8.1 host writes too.
inline constexpr Guid SESSION_GUID{0x21, 0xC2, 0x40, 0x25, 0xA8, 0x6D, 0xD2, 0x11,
                                   0xBB, 0x5E, 0x00, 0xA0, 0xC9, 0x44, 0x6D, 0x67};

// The query: {u32 8, u16 2001, u16 0} (WA.exe leaves its last two bytes
// unset, 0 here).
[[nodiscard]] std::array<std::uint8_t, QUERY_SIZE> query();

// A host's game as its record gives it. The host's address is the answer's
// sender (WA.exe writes it over the record's address field as it reads it).
struct Game {
    std::string name;  // the game's name (Windows-1252)
    std::string host;  // the host's nick
    bool password = false;
    // False once the game has started: the list shows it and refuses to join
    // it (WA.exe joins only when this byte is 1).
    bool joinable = false;
    std::uint16_t port = DEFAULT_GAME_PORT;

    friend bool operator==(const Game&, const Game&) = default;
};

enum class GameError : std::uint8_t {
    TOO_SHORT,
    NOT_A_GAME,   // another opcode
    OTHER_GAME,   // another application's GUID
    BAD_TEXT,     // a name with no terminator in its field
};

// A host's answer: 188 bytes, opcode 2000, the name at +8 (30 bytes), the
// host's nick at +88 (30), the password byte at +118, the joinable byte at
// +119, the port at +120, the GUIDs at +124 and +140.
[[nodiscard]] std::expected<Game, GameError> read_game(std::span<const std::uint8_t> datagram);
// The record a 3.8.1 host answers and broadcasts for `game`: its texts cut to
// their fields' 29 bytes, every byte it does not set 0.
[[nodiscard]] std::vector<std::uint8_t> game_answer(const Game& game);

// What a host's discovery socket reads a datagram into, and the most a read
// takes.
inline constexpr std::size_t HOST_BUFFER_SIZE = 500;

// A host's discovery socket as WA.exe reads it: every datagram goes into one
// 500-byte buffer, and the host acts on the buffer's u16 at +4. A datagram
// under 6 bytes leaves the opcode an earlier one put there; one over 500 bytes
// fills the buffer and fails its read (WSAEMSGSIZE).
class HostDiscovery {
public:
    // Whether the datagram asks for the game's record (opcode 2001): the
    // host answers it to the datagram's sender while it hosts a game that
    // has not started (+12 set, +16 clear).
    [[nodiscard]] bool asks_for_record(std::span<const std::uint8_t> datagram);

private:
    std::array<std::uint8_t, HOST_BUFFER_SIZE> buffer_{};
};

// The name of a LAN game hosted without one: "nick HH:MM" at the local time,
// its first 20 bytes when it is longer.
[[nodiscard]] std::string default_game_name(std::string_view nick, std::int32_t hour, std::int32_t minute);

}  // namespace wh::protocol::lan
