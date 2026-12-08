// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a sync stream back with the alignment its writers used
// (sync_stream.hh): blocks and dwords from the next multiple of 4, words from
// the next multiple of 2, single bytes where the stream is. WA.exe reads the
// stream this way when it reloads the match for an instant replay, which is
// how wh-sim takes over a match from WA.exe's own state. A read past the end
// returns zeros and marks the reader failed; the caller checks failed once
// when it is done, instead of after every read.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

class SyncStreamReader {
public:
    explicit SyncStreamReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    // `size` bytes from the next multiple of 4; empty when they are not there.
    [[nodiscard]] std::span<const std::uint8_t> block(std::size_t size);
    // A little-endian dword from the next multiple of 4.
    [[nodiscard]] std::uint32_t dword();
    // A little-endian word from the next multiple of 2.
    [[nodiscard]] std::uint16_t word();
    // One byte where the stream is.
    [[nodiscard]] std::uint8_t byte();

    [[nodiscard]] std::size_t position() const { return position_; }

    [[nodiscard]] bool at_end() const { return position_ == bytes_.size(); }

    [[nodiscard]] bool failed() const { return failed_; }

private:
    // Moves to the next multiple of `boundary` and takes `size` bytes from
    // there, or fails.
    std::span<const std::uint8_t> take(std::size_t boundary, std::size_t size);

    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;
    bool failed_ = false;
};

}  // namespace wh::sim
