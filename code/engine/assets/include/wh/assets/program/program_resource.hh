// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_resource -- a resource of a Windows program, by its
// type and id, as WA.exe finds its own pictures and its version in its
// module. Only what the PE format says is read: the DOS stub's pointer to
// the PE header, the section table, and the resource tree's three levels
// (type, id, language), taking the first language. Every offset is checked
// against the file; what doesn't fit is a named error.
#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace wh::assets {

enum class ProgramError : std::uint8_t {
    NOT_PROGRAM,         // no "MZ", or no "PE\0\0" where the stub points
    TRUNCATED_HEADER,    // the headers or the section table run past the file
    UNSUPPORTED_FORMAT,  // an optional header that is neither PE32 nor PE32+
    NO_RESOURCES,        // no resource directory, or one in no section
    BAD_RESOURCE_TREE,   // a directory or entry past the resources, or a level that is the wrong kind
    NO_SUCH_RESOURCE,    // the program has no resource of that type and id
    DATA_OUTSIDE_FILE,   // the resource's bytes are not in the file
    BAD_VERSION_INFO,    // the version resource is not a VS_VERSION_INFO with its fixed file info
};

// The bytes of resource `id` of type `type` in `program`, a view into it.
[[nodiscard]] std::expected<std::span<const std::uint8_t>, ProgramError> program_resource(
    std::span<const std::uint8_t> program, std::uint32_t type, std::uint32_t id);
// The same for a type known by its name, such as "SCHEMES", matched with
// ASCII letters folded as Windows matches it.
[[nodiscard]] std::expected<std::span<const std::uint8_t>, ProgramError> program_resource(
    std::span<const std::uint8_t> program, std::string_view type, std::uint32_t id);

}  // namespace wh::assets
