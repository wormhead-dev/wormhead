// SPDX-License-Identifier: GPL-3.0-or-later
// The settings block and the active scheme read and written a byte, a word or
// a dword at a time, as the scheme expansion and its compatibility overrides
// store into them: the low bytes of a value whatever the field's own type,
// and a few hundred weapon parameters, which the weapon table reads later
// (setup/weapon_defaults.hh).
#pragma once

#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim::setup {

// Where the weapon parameter `index` is in the block.
[[nodiscard]] constexpr std::size_t weapon_parameter(std::size_t index) {
    return offsetof(SettingsBlock, weapon_parameters) + index;
}

class BlockBytes {
public:
    explicit BlockBytes(SettingsBlock& settings) : bytes_(std::as_writable_bytes(std::span(&settings, 1))) {}

    [[nodiscard]] std::uint8_t u8(std::size_t offset) const { return std::to_integer<std::uint8_t>(bytes_[offset]); }

    [[nodiscard]] std::int8_t s8(std::size_t offset) const { return static_cast<std::int8_t>(u8(offset)); }

    [[nodiscard]] std::uint32_t u32(std::size_t offset) const {
        return static_cast<std::uint32_t>(u8(offset)) | static_cast<std::uint32_t>(u8(offset + 1)) << 8 |
               static_cast<std::uint32_t>(u8(offset + 2)) << 16 | static_cast<std::uint32_t>(u8(offset + 3)) << 24;
    }

    [[nodiscard]] std::int32_t s32(std::size_t offset) const { return static_cast<std::int32_t>(u32(offset)); }

    // The low `width` bytes of `value`.
    void put(std::size_t offset, std::uint32_t value, std::size_t width) {
        for (std::size_t byte = 0; byte < width; ++byte) {
            bytes_[offset + byte] = static_cast<std::byte>(value >> (8 * byte));
        }
    }

    void put8(std::size_t offset, std::uint32_t value) { put(offset, value, 1); }

    void put16(std::size_t offset, std::uint32_t value) { put(offset, value, 2); }

    void put32(std::size_t offset, std::uint32_t value) { put(offset, value, 4); }

private:
    std::span<std::byte> bytes_;
};

// The active scheme, read at a width.
using SchemeBytes = std::array<std::uint8_t, 402>;

[[nodiscard]] inline std::uint16_t scheme_u16(const SchemeBytes& scheme, std::size_t offset) {
    return static_cast<std::uint16_t>(scheme[offset] | scheme[offset + 1] << 8);
}

[[nodiscard]] inline std::uint32_t scheme_u32(const SchemeBytes& scheme, std::size_t offset) {
    return static_cast<std::uint32_t>(scheme_u16(scheme, offset)) |
           static_cast<std::uint32_t>(scheme_u16(scheme, offset + 2)) << 16;
}

}  // namespace wh::sim::setup
