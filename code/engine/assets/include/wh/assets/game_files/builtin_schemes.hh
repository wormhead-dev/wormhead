// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::BuiltinSchemes -- the game's 17 built-in schemes, read from
// the player's own WA.exe: each is a SCHEMES resource of the program, by the
// id builtin_schemes() names, and holds a version 1 or 2 scheme file.
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/program/program_resource.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets {

enum class BuiltinSchemesError : std::uint8_t {
    PROGRAM,     // the program's resources don't read (`program` says why)
    NOT_SCHEME,  // a resource is not a version 1 or 2 scheme file
    NO_PROGRAM,  // the game folder has no program: from match_setup::game_builtin_schemes, never from read()
};

struct BuiltinSchemesFailure {
    BuiltinSchemesError error = BuiltinSchemesError::PROGRAM;
    ProgramError program = ProgramError::NO_SUCH_RESOURCE;
    std::int32_t index = 0;  // the built-in whose resource failed

    friend bool operator==(const BuiltinSchemesFailure&, const BuiltinSchemesFailure&) = default;
};

class BuiltinSchemes {
public:
    // The built-ins of `program`, WA.exe's bytes.
    [[nodiscard]] static std::expected<BuiltinSchemes, BuiltinSchemesFailure> read(
        std::span<const std::uint8_t> program);

    // The scheme file of built-in `index`, Intermediate's outside 1-17. The
    // match setup reads it again for the utilities and super weapons a
    // built-in drops.
    [[nodiscard]] std::span<const std::uint8_t> file(std::int32_t index) const;
    // Built-in `index` as the game loads it (builtin_scheme_body).
    [[nodiscard]] SchemeBody load(std::int32_t index) const;

private:
    // Empty: only read() makes one, so every built-in has its file.
    BuiltinSchemes() = default;

    std::array<std::vector<std::uint8_t>, BUILTIN_SCHEME_COUNT> files_;
};

}  // namespace wh::assets
