// SPDX-License-Identifier: GPL-3.0-or-later
// A little-endian reader over a span, private to wh-assets. It reads the way
// WA.exe's record streams and fread do: a read that runs past the end
// delivers only the bytes that are there. The value readers report a short
// read as nothing; read_some() reports how much it delivered, for the pixel
// rows WA.exe reads without checking.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::assets {

class ByteStream {
public:
    explicit ByteStream(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] std::size_t position() const { return position_; }

    [[nodiscard]] std::size_t size() const { return bytes_.size(); }

    [[nodiscard]] std::size_t remaining() const { return bytes_.size() - position_; }

    // Moves to `position`, clamped to the end as the record streams' Seek does.
    void seek(std::size_t position) { position_ = std::min(position, bytes_.size()); }

    [[nodiscard]] std::optional<std::uint8_t> u8() {
        if (remaining() < 1) {
            return std::nullopt;
        }

        return bytes_[position_++];
    }

    [[nodiscard]] std::optional<std::uint16_t> u16() {
        if (remaining() < 2) {
            return std::nullopt;
        }

        const auto value = static_cast<std::uint16_t>(bytes_[position_] | (bytes_[position_ + 1] << 8));
        position_ += 2;
        return value;
    }

    [[nodiscard]] std::optional<std::uint32_t> u32() {
        if (remaining() < 4) {
            return std::nullopt;
        }

        const std::uint32_t value = static_cast<std::uint32_t>(bytes_[position_]) |
                                    (static_cast<std::uint32_t>(bytes_[position_ + 1]) << 8) |
                                    (static_cast<std::uint32_t>(bytes_[position_ + 2]) << 16) |
                                    (static_cast<std::uint32_t>(bytes_[position_ + 3]) << 24);
        position_ += 4;
        return value;
    }

    // `count` bytes, or nothing (and no move) when fewer are left.
    [[nodiscard]] std::optional<std::span<const std::uint8_t>> take(std::size_t count) {
        if (remaining() < count) {
            return std::nullopt;
        }

        const auto taken = bytes_.subspan(position_, count);
        position_ += count;
        return taken;
    }

    // Copies up to out.size() bytes and returns how many it copied.
    std::size_t read_some(std::span<std::uint8_t> out) {
        const std::size_t count = std::min(out.size(), remaining());
        std::ranges::copy(bytes_.subspan(position_, count), out.begin());
        position_ += count;
        return count;
    }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;
};

// The little-endian value at `offset` of a buffer, or nothing past its end.
[[nodiscard]] inline std::optional<std::uint16_t> u16_at(std::span<const std::uint8_t> bytes, std::size_t offset) {
    ByteStream stream(bytes);
    stream.seek(offset);
    return stream.u16();
}

[[nodiscard]] inline std::optional<std::uint32_t> u32_at(std::span<const std::uint8_t> bytes, std::size_t offset) {
    ByteStream stream(bytes);
    stream.seek(offset);
    return stream.u32();
}

}  // namespace wh::assets
