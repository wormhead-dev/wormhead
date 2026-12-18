// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session -- the packets of WA.exe 3.8.1's in-game session
// (docs/formats/protocol/session.md, "The packet") and the frame a machine sends
// in them.
//
// Every packet starts with one little-endian dword: the sender's slot in bits
// 0-3, the type in bits 4-7 and the type's value in bits 8-31. A data packet
// (type 0, its value the sender's sequence number) carries one
// LZSS-compressed run of frames; the others are the host's mask of the peers
// still in the match (1), the barrier's acknowledgement (2) and request (3),
// and WORMHEAD's own word from the host that a peer is back in the match (4),
// which no WA.exe session sends and every WA.exe session ignores.
#pragma once

#include <wh/protocol/commands.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <vector>

namespace wh::protocol::session {

inline constexpr std::size_t HEADER_SIZE = 4;

enum class PacketType : std::uint8_t {
    DATA = 0,
    MASK = 1,
    BARRIER_ACK = 2,
    BARRIER_REQUEST = 3,
    // WORMHEAD's own: from the host, the slot of a peer back in the match
    // (Session::take_back).
    BACK = 4,
};

// A packet's first dword. The type is any four bits: WA.exe ignores the
// control packets it has no case for.
struct PacketHeader {
    std::uint8_t slot = 0;
    PacketType type = PacketType::DATA;
    std::uint32_t value = 0;

    [[nodiscard]] bool data() const { return type == PacketType::DATA; }

    friend bool operator==(const PacketHeader&, const PacketHeader&) = default;
};

// `slot | type << 4 | value << 8`, the value's bits past 24 lost as WA.exe
// loses them.
[[nodiscard]] std::uint32_t header_word(const PacketHeader& header);
// The header of a packet of 4 bytes or more; nothing for a shorter one, which
// WA.exe ignores.
[[nodiscard]] std::optional<PacketHeader> read_header(std::span<const std::uint8_t> packet);
// The header's dword, then `body`.
[[nodiscard]] std::vector<std::uint8_t> packet(const PacketHeader& header, std::span<const std::uint8_t> body);

// The commands a frame flush takes out (at stream mode 0): in order, each
// encoded into the room left of `capacity` bytes at `logic_version`, and
// popped. A command whose block would be over 0x40C bytes (its id and payload)
// stops the flush and stays queued with everything after it. A command the
// stream does not carry adds nothing. One that does not fit, or any command
// once the room is exactly 0, takes one byte off the length instead (WA.exe
// adds its 0xFFFFFFFF), so the next command overwrites the last byte written;
// at the frame's start the game may crash, and the library stays at 0.
[[nodiscard]] std::vector<std::uint8_t> serialize_frame(std::deque<commands::Command>& queue, std::size_t capacity,
                                                        std::int32_t logic_version);

}  // namespace wh::protocol::session
