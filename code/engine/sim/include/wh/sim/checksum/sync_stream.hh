// SPDX-License-Identifier: GPL-3.0-or-later
// The bytes WA.exe hashes for its sync checksum. At the start of a match and
// at every sync point, the start state's writer rewinds the
// match-state stream and writes the whole match into it; the checksum peers
// compare is the hash of what it wrote (sync_hash.hh). The writers align each
// value to its size, counted from the start of the stream, and fill the gap
// with 0xFF: blocks and dwords to 4 bytes, words to 2. The object headers and
// class tags are single bytes stored where the stream is, so they leave it
// unaligned, and the next block or dword pays for it in filler.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::sim {

class SyncStream {
public:
    // A block of bytes, aligned to 4 even when it is empty.
    void block(std::span<const std::uint8_t> bytes);
    // A little-endian dword, aligned to 4.
    void dword(std::uint32_t value);
    // A little-endian word, aligned to 2.
    void word(std::uint16_t value);
    // One byte where the stream is, without alignment: the stores the
    // serializers make themselves.
    void byte(std::uint8_t value);

    [[nodiscard]] std::span<const std::uint8_t> bytes() const { return bytes_; }

private:
    void align(std::size_t boundary);

    std::vector<std::uint8_t> bytes_;
};

}  // namespace wh::sim
