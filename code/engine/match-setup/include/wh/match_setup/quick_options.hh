// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::step_quick_option -- the lobby's six quick options (the
// offline lobby's icons) and how a press steps each one's scheme byte, as
// WA.exe 3.8.1's controls do.
//
// Turn time, round time and worm energy are number controls, and wins, worm
// select and placing worms picture controls; the library's
// src/control_steps.hh says how the two kinds step, and what of it isn't
// traced in WA.exe yet. A loaded wins byte shows as the picture at or below
// it.
//
// WA also steps a number control by 1 with Shift. WORMHEAD offers only the
// presets for now.
#pragma once

#include <wh/assets/game_files/scheme.hh>

#include <array>
#include <cstdint>

namespace wh::match_setup {

enum class QuickOption : std::uint8_t {
    TURN_TIME,
    ROUND_TIME,
    WINS,
    WORM_SELECT,
    WORM_ENERGY,
    PLACING_WORMS,
};

// In the order the Match setup page lists them.
inline constexpr std::array QUICK_OPTIONS{QuickOption::TURN_TIME,   QuickOption::ROUND_TIME,
                                          QuickOption::WINS,        QuickOption::WORM_SELECT,
                                          QuickOption::WORM_ENERGY, QuickOption::PLACING_WORMS};

// Which way a press steps: up as a left click does, or down as a right
// click does.
enum class StepWay : std::uint8_t {
    UP,
    DOWN,
};

// What a step does past the last value or before the first: a click goes
// round to the other end, a wheel notch stays.
enum class StepEnds : std::uint8_t {
    WRAP,
    STOP,
};

// The scheme byte the option sets.
[[nodiscard]] assets::SchemeOption scheme_option(QuickOption option);

// The option's byte after a step `way` from `byte`.
[[nodiscard]] std::uint8_t step_quick_option(QuickOption option, std::uint8_t byte, StepWay way, StepEnds ends);

// The value the option's control shows for `byte`: the number itself for
// a number control, signed for the times (turn time -1 is infinite; round
// time below 0 is seconds, else minutes); for a picture control, the index
// of the picture it shows (wins 0, 1, 2, 3, 5, 7 and 9 are pictures 0 to 6).
[[nodiscard]] std::int32_t shown_quick_option(QuickOption option, std::uint8_t byte);

}  // namespace wh::match_setup
