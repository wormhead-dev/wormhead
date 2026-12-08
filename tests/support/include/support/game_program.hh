// SPDX-License-Identifier: GPL-3.0-or-later
// A made-up WA.exe holding what the app reads from the game's: the weapons'
// icons and the 17 made-up built-in schemes.
#pragma once

#include <support/builtin_schemes_program.hh>
#include <support/bytes_builder.hh>
#include <support/program_file.hh>
#include <support/weapon_icons_program.hh>

#include <array>

namespace wh::assets::test {

inline Bytes game_program() {
    const std::array types{
        ProgramResources{.resources = weapon_icon_resources()},
        ProgramResources{.type_name = "SCHEMES", .resources = builtin_scheme_resources()},
    };
    return program_of_types(types);
}

}  // namespace wh::assets::test
