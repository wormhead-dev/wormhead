// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/program/program_version.hh>

#include <byte_stream.hh>

#include <wh/assets/program/program_resource.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace wh::assets {

namespace {

// VS_VERSION_INFO: its length, its value's length and its type, then its
// key in UTF-16 with its terminator, then the value, the fixed file info, on
// a four-byte boundary.
constexpr std::size_t VALUE_SIZE_AT = 2;
constexpr std::size_t KEY_AT = 6;
constexpr std::string_view KEY = "VS_VERSION_INFO";
constexpr std::size_t FIXED_INFO_AT = 40;
// VS_FIXEDFILEINFO: its signature, its own version, then the file version's
// high and low words.
constexpr std::size_t FIXED_INFO_SIZE = 52;
constexpr std::uint32_t FIXED_INFO_SIGNATURE = 0xFEEF04BDU;
constexpr std::size_t FILE_VERSION_HIGH_AT = 8;
constexpr std::size_t FILE_VERSION_LOW_AT = 12;
constexpr unsigned HALF_BITS = 16;
constexpr std::uint32_t HALF_MASK = 0xFFFFU;

// Whether the block's key is "VS_VERSION_INFO", terminated.
bool has_key(std::span<const std::uint8_t> info) {
    for (std::size_t index = 0; index < KEY.size(); ++index) {
        if (u16_at(info, KEY_AT + (index * 2)) != static_cast<std::uint16_t>(KEY[index])) {
            return false;
        }
    }

    return u16_at(info, KEY_AT + (KEY.size() * 2)) == 0;
}

}  // namespace

std::expected<ProgramVersion, ProgramError> program_version(std::span<const std::uint8_t> program) {
    const auto found = program_resource(program, RT_VERSION_TYPE, VERSION_RESOURCE_ID);
    if (!found) {
        return std::unexpected(found.error());
    }

    const std::span<const std::uint8_t> info = *found;
    if (info.size() < FIXED_INFO_AT + FIXED_INFO_SIZE || u16_at(info, VALUE_SIZE_AT).value_or(0) < FIXED_INFO_SIZE ||
        !has_key(info) || u32_at(info, FIXED_INFO_AT) != FIXED_INFO_SIGNATURE) {
        return std::unexpected(ProgramError::BAD_VERSION_INFO);
    }

    const std::uint32_t high = u32_at(info, FIXED_INFO_AT + FILE_VERSION_HIGH_AT).value_or(0);
    const std::uint32_t low = u32_at(info, FIXED_INFO_AT + FILE_VERSION_LOW_AT).value_or(0);
    return ProgramVersion{.major = static_cast<std::uint16_t>(high >> HALF_BITS),
                          .minor = static_cast<std::uint16_t>(high & HALF_MASK),
                          .build = static_cast<std::uint16_t>(low >> HALF_BITS),
                          .revision = static_cast<std::uint16_t>(low & HALF_MASK)};
}

}  // namespace wh::assets
