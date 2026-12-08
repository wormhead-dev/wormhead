// SPDX-License-Identifier: GPL-3.0-or-later
// Structs laid out as the sync stream holds them, written to and read from
// the stream as one block each, so a struct with that layout and no padding
// is its stream image:
// std::bit_cast turns one into the other on a little-endian machine, which
// is every machine WA.exe runs on.
#pragma once

#include <wh/sim/checksum/sync_stream.hh>
#include <wh/sim/checksum/sync_stream_reader.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace wh::sim {

static_assert(std::endian::native == std::endian::little, "the stream images are WA.exe's little-endian layouts");

// A struct whose bytes are all its fields' bytes: no padding, no pointers.
template <typename T>
concept StreamBlock = std::is_trivially_copyable_v<T> && std::has_unique_object_representations_v<T>;

template <StreamBlock T>
void write_block(SyncStream& stream, const T& value) {
    stream.block(std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value));
}

// The block, or zeros when the stream ends first (the reader is failed then).
template <StreamBlock T>
[[nodiscard]] T read_block(SyncStreamReader& reader) {
    std::array<std::uint8_t, sizeof(T)> bytes{};
    std::ranges::copy(reader.block(sizeof(T)), bytes.begin());
    return std::bit_cast<T>(bytes);
}

// A part of a block an older layout writes: `size` bytes from `offset`.
struct ByteRange {
    std::size_t offset = 0;
    std::size_t size = 0;
};

// The block's parts in order, as WA.exe writes a struct whose older layout
// leaves fields out (each part one copy, of whole dwords).
template <StreamBlock T>
void write_block_parts(SyncStream& stream, const T& value, std::span<const ByteRange> parts) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);

    for (const ByteRange& part : parts) {
        stream.block(std::span(bytes).subspan(part.offset, part.size));
    }
}

// Reads the block's parts over `value`; what they leave out is kept.
template <StreamBlock T>
void read_block_parts(SyncStreamReader& reader, T& value, std::span<const ByteRange> parts) {
    auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);

    for (const ByteRange& part : parts) {
        const auto read = reader.block(part.size);
        std::ranges::copy(read, bytes.begin() + static_cast<std::ptrdiff_t>(part.offset));
    }

    value = std::bit_cast<T>(bytes);
}

}  // namespace wh::sim
