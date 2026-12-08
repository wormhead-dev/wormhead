// SPDX-License-Identifier: GPL-3.0-or-later
// A made-up WA.exe holding 17 built-in schemes as SCHEMES resources, for the
// tests that need built-ins without the game. Every value is made up: each
// built-in is an ordinary scheme whose quick options are on the quick
// options' lists and whose hot-seat delay is its index, so a test can tell
// them apart. Built-ins 4 and 5 are version 1 files, the rest version 2 with
// super weapons; built-in 17 alone has utilities, as the game keeps them only
// there.
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>

#include <support/bytes_builder.hh>
#include <support/program_file.hh>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::assets::test {

inline constexpr std::size_t MADE_SCHEME_HEADER = 5;  // "SCHM" and the version
inline constexpr std::uint8_t MADE_TURN_TIME = 45;
inline constexpr std::uint8_t MADE_ROUND_TIME = 20;
inline constexpr std::uint8_t MADE_WORM_ENERGY = 100;
inline constexpr std::uint8_t MADE_WINS = 2;

// Made-up built-in `index`'s scheme file.
inline Bytes made_builtin_scheme_file(std::int32_t index) {
    const bool v1 = index == 4 || index == 5;
    const std::size_t body = v1 ? SCHEME_SUPER_WEAPONS_OFFSET : SCHEME_EXTENDED_OFFSET;
    Bytes file(MADE_SCHEME_HEADER + body, 0);
    file[0] = 'S';
    file[1] = 'C';
    file[2] = 'H';
    file[3] = 'M';
    file[4] = v1 ? 1 : 2;
    const auto option = [&](SchemeOption which, std::int32_t value) {
        file[MADE_SCHEME_HEADER + std::to_underlying(which)] = static_cast<std::uint8_t>(value);
    };
    option(SchemeOption::HOT_SEAT_DELAY, index);
    option(SchemeOption::RETREAT_TIME, 3);
    option(SchemeOption::ROPE_RETREAT_TIME, 3);
    option(SchemeOption::DISPLAY_ROUND_TIME, 1);
    option(SchemeOption::AUTOMATIC_REPLAYS, 1);
    option(SchemeOption::FALL_DAMAGE, 1);
    option(SchemeOption::WORM_SELECT, 1);
    option(SchemeOption::SUDDEN_DEATH, 2);
    option(SchemeOption::WATER_RISE_RATE, 2);
    option(SchemeOption::WEAPON_CRATE_PROBABILITY, 40);
    option(SchemeOption::HEALTH_CRATE_PROBABILITY, 20);
    option(SchemeOption::HEALTH_CRATE_ENERGY, 25);
    option(SchemeOption::UTILITY_CRATE_PROBABILITY, 10);
    option(SchemeOption::HAZARDOUS_OBJECTS, 5);  // 8 mines and oil drums
    option(SchemeOption::MINE_DELAY, 4);
    option(SchemeOption::DUD_MINES, 1);
    option(SchemeOption::INITIAL_WORM_ENERGY, MADE_WORM_ENERGY);
    option(SchemeOption::TURN_TIME, MADE_TURN_TIME);
    option(SchemeOption::ROUND_TIME, MADE_ROUND_TIME);
    option(SchemeOption::NUMBER_OF_WINS, MADE_WINS);

    // Every weapon some ammunition and the middle strength (the game drops
    // the utilities of every built-in but the 17th as it loads them).
    for (std::size_t weapon = 0; weapon < SCHEME_WEAPON_COUNT; ++weapon) {
        const std::size_t at = MADE_SCHEME_HEADER + SCHEME_WEAPONS_OFFSET + (4 * weapon);
        file[at] = static_cast<std::uint8_t>(1 + (weapon % 9));
        file[at + 1] = 2;
        file[at + 2] = static_cast<std::uint8_t>(weapon % 3);
        file[at + 3] = static_cast<std::uint8_t>(weapon % 4);
    }

    // A version 2 file's super weapons: one of each.
    if (!v1) {
        for (std::size_t at = MADE_SCHEME_HEADER + SCHEME_SUPER_WEAPONS_OFFSET; at < file.size(); at += 4) {
            file[at] = 1;
        }
    }

    return file;
}

// The 17 made-up built-ins, as the program's SCHEMES resources.
inline std::vector<ProgramBitmap> builtin_scheme_resources() {
    std::vector<ProgramBitmap> resources;
    for (const BuiltinScheme& builtin : builtin_schemes()) {
        resources.push_back({.id = builtin.resource_id, .bytes = made_builtin_scheme_file(builtin.index)});
    }

    return resources;
}

// A made-up program holding the 17 made-up built-ins.
inline Bytes builtin_schemes_program() { return program_file(builtin_scheme_resources(), {.type_name = "SCHEMES"}); }

// The made-up built-ins, read as the app reads WA.exe's.
inline const BuiltinSchemes& made_builtin_schemes() {
    static const BuiltinSchemes SCHEMES = BuiltinSchemes::read(builtin_schemes_program()).value();
    return SCHEMES;
}

}  // namespace wh::assets::test
