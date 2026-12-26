// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session -- WA.exe 3.8.1's block queue, the byte ring the
// in-game session keeps its outbound frames and every peer's inbound commands
// in.
//
// A block of `size` bytes takes `(size + 11) & ~3` of the ring: an 8-byte
// header (its size and its link) and the bytes rounded up to dwords. The
// ring has a write offset, a read offset (the oldest block's) and a count.
// A push that finds no room drops the block; every comparison is strict, so
// the ring never fills exactly. Where a block lands decides the queue's fill,
// which the session's flow control reads, so the library keeps WA.exe's
// offsets exactly; it does not keep the ring's bytes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

namespace wh::protocol::session {

class BlockQueue {
public:
    explicit BlockQueue(std::size_t capacity) : capacity_(capacity) {}

    // A block holding `bytes` at the write offset, or at the ring's start when
    // the end has no room. False when neither has room; WA.exe drops the block
    // then.
    bool push(std::span<const std::uint8_t> bytes);

    // Whether a block of `size` bytes currently fits without dropping.
    [[nodiscard]] bool fits(std::size_t size) const;

    // The oldest block leaves. With none left, both offsets go back to 0.
    void pop();

    [[nodiscard]] bool empty() const { return blocks_.empty(); }

    [[nodiscard]] std::size_t count() const { return blocks_.size(); }

    [[nodiscard]] std::size_t capacity() const { return capacity_; }

    // The `index`th block, oldest first.
    [[nodiscard]] std::span<const std::uint8_t> block(std::size_t index) const { return blocks_[index].bytes; }

    [[nodiscard]] std::span<const std::uint8_t> front() const { return block(0); }

    // The write offset and the read offset.
    [[nodiscard]] std::size_t write_offset() const { return write_; }

    [[nodiscard]] std::size_t read_offset() const { return read_; }

    // The bytes between the read and write offsets, wrapped round the ring.
    [[nodiscard]] std::size_t used() const;
    // `used() * 100 / capacity()`, truncated, as every fill check computes it.
    [[nodiscard]] std::int32_t fill() const;

    // The ring a block of `size` bytes takes.
    [[nodiscard]] static constexpr std::size_t stride(std::size_t size) { return (size + 11) & ~std::size_t{3}; }

private:
    struct Block {
        std::size_t offset = 0;
        std::vector<std::uint8_t> bytes;
    };

    std::size_t capacity_;
    std::size_t write_ = 0;
    std::size_t read_ = 0;
    std::deque<Block> blocks_;
};

}  // namespace wh::protocol::session
