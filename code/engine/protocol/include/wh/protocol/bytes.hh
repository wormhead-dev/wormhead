// SPDX-License-Identifier: GPL-3.0-or-later
// Little-endian byte reading and writing over spans, shared by the wh-protocol
// codecs. Reads and writes are unchecked for speed; callers check has() or
// fits() first, and debug builds assert it.
#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::protocol {

class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] std::size_t position() const { return position_; }

    [[nodiscard]] std::size_t remaining() const { return bytes_.size() - position_; }

    [[nodiscard]] bool has(std::size_t count) const { return remaining() >= count; }

    std::uint8_t u8() {
        assert(has(1));
        return bytes_[position_++];
    }

    std::int8_t s8() { return static_cast<std::int8_t>(u8()); }

    std::uint16_t u16() {
        const std::uint16_t low = u8();
        return static_cast<std::uint16_t>(low | (u8() << 8));
    }

    std::int16_t s16() { return static_cast<std::int16_t>(u16()); }

    // A signed 24-bit value, sign-extended.
    std::int32_t s24() {
        const std::uint32_t value = u16() | (static_cast<std::uint32_t>(u8()) << 16);
        return static_cast<std::int32_t>(value << 8) >> 8;
    }

    std::uint32_t u32() {
        const std::uint32_t low = u16();
        return low | (static_cast<std::uint32_t>(u16()) << 16);
    }

    std::int32_t s32() { return static_cast<std::int32_t>(u32()); }

    std::span<const std::uint8_t> take(std::size_t count) {
        assert(has(count));
        const auto taken = bytes_.subspan(position_, count);
        position_ += count;
        return taken;
    }

    // The bytes not read yet.
    [[nodiscard]] std::span<const std::uint8_t> rest() const { return bytes_.subspan(position_); }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;
};

class ByteWriter {
public:
    explicit ByteWriter(std::span<std::uint8_t> out) : out_(out) {}

    [[nodiscard]] bool fits(std::size_t count) const { return out_.size() - written_ >= count; }

    void u8(std::uint8_t value) {
        assert(fits(1));
        out_[written_++] = value;
    }

    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value));
        u8(static_cast<std::uint8_t>(value >> 8));
    }

    void u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value));
        u16(static_cast<std::uint16_t>(value >> 16));
    }

    void bytes(std::span<const std::uint8_t> values) {
        assert(fits(values.size()));

        for (const std::uint8_t value : values) {
            out_[written_++] = value;
        }
    }

private:
    std::span<std::uint8_t> out_;
    std::size_t written_ = 0;
};

}  // namespace wh::protocol
