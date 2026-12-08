// SPDX-License-Identifier: GPL-3.0-or-later
// The session's packet header, as the senders write it and the poll reads it,
// and the frame flush's serializer.
#include <wh/protocol/session/packet.hh>

#include <wh/protocol/bytes.hh>

#include <cstdint>
#include <utility>

namespace wh::protocol::session {

namespace {

constexpr std::uint32_t SLOT_MASK = 0x0F;
constexpr std::uint32_t TYPE_SHIFT = 4;
constexpr std::uint32_t VALUE_SHIFT = 8;
// The largest block the serializer takes: the id's dword and the payload.
constexpr std::size_t MAX_BLOCK_SIZE = 0x40C;

}  // namespace

std::uint32_t header_word(const PacketHeader& header) {
    return (header.slot & SLOT_MASK) | ((std::to_underlying(header.type) & SLOT_MASK) << TYPE_SHIFT) |
           (header.value << VALUE_SHIFT);
}

// The header's first dword, as the session's poll reads it
std::optional<PacketHeader> read_header(std::span<const std::uint8_t> packet) {
    if (packet.size() < HEADER_SIZE) {
        return std::nullopt;
    }

    const std::uint32_t word = ByteReader(packet).u32();
    return PacketHeader{.slot = static_cast<std::uint8_t>(word & SLOT_MASK),
                        .type = static_cast<PacketType>((word >> TYPE_SHIFT) & SLOT_MASK),
                        .value = word >> VALUE_SHIFT};
}

std::vector<std::uint8_t> packet(const PacketHeader& header, std::span<const std::uint8_t> body) {
    std::vector<std::uint8_t> bytes(HEADER_SIZE + body.size());
    ByteWriter out(bytes);
    out.u32(header_word(header));
    out.bytes(body);
    return bytes;
}

// The frame flush's serializer, at stream mode 0
std::vector<std::uint8_t> serialize_frame(std::deque<commands::Command>& queue, std::size_t capacity,
                                          std::int32_t logic_version) {
    const commands::Stream stream{.mode = 0, .protocol_version = logic_version};
    std::vector<std::uint8_t> buffer(capacity);
    std::size_t length = 0;

    while (!queue.empty()) {
        const commands::Command& command = queue.front();
        if (command.payload_size + std::size_t{4} > MAX_BLOCK_SIZE) {
            break;
        }

        std::uint32_t added = 0xFFFFFFFF;

        if (length != capacity) {
            added = commands::original_result(
                commands::encode(command, stream, std::span(buffer).subspan(length, capacity - length)));
        }

        if (added == 0xFFFFFFFF) {
            // WA.exe writes the next command one byte earlier, and before its
            // buffer when nothing is written yet.
            if (length != 0) {
                --length;
            }
        } else {
            length += added;
        }

        queue.pop_front();
    }

    buffer.resize(length);
    return buffer;
}

}  // namespace wh::protocol::session
