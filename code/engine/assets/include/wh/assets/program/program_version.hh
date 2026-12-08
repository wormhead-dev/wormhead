// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_version -- a Windows program's file version, from its
// version resource (RT_VERSION, id 1): the VS_VERSION_INFO block's key, and
// the fixed file info after it, whose signature is checked. Its four
// numbers are what the program's properties show as its file version, such
// as WA.exe's.
#pragma once

#include <wh/assets/program/program_resource.hh>

#include <cstdint>
#include <expected>
#include <span>

namespace wh::assets {

// A resource's type id for a version, and the id a program's own has.
inline constexpr std::uint32_t RT_VERSION_TYPE = 16;
inline constexpr std::uint32_t VERSION_RESOURCE_ID = 1;

// The four numbers of a file version, highest first: 3.8.1.0 has major 3.
struct ProgramVersion {
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint16_t build = 0;
    std::uint16_t revision = 0;

    friend bool operator==(const ProgramVersion&, const ProgramVersion&) = default;
};

// The file version of `program`: dwFileVersionMS and dwFileVersionLS of its
// version resource's fixed file info.
[[nodiscard]] std::expected<ProgramVersion, ProgramError> program_version(std::span<const std::uint8_t> program);

}  // namespace wh::assets
