// SPDX-License-Identifier: GPL-3.0-or-later
// How WA.exe 3.8.1's two kinds of scheme control step their values, shared
// by the lobby's quick options and the game options window.
//
// A number control has presets: a left click goes to the first preset above
// the value, wrapping from the last preset to the first; a right click to the
// previous preset, wrapping from the first to the last; a wheel notch one
// preset, stopping at the ends
//. A picture control's clicks step one picture and wrap at both
// ends.
//
// Not traced in WA.exe, and WORMHEAD's own readings until they are:
// - a right click from a value between two presets goes to the lower one;
// - a wheel notch from a value past an end keeps the value;
// - a wheel notch on a picture control stops at the ends as on a number
//   control (WA's picture controls may not take the wheel at all);
// - a picture byte past the last picture shows as the last picture, and a
//   step that stops at an end writes that picture's value.
#pragma once

#include <wh/match_setup/quick_options.hh>

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::match_setup::steps {

// The index of the picture at or below `value` in `pictures`, which are in
// rising order and start at or below every value given.
[[nodiscard]] std::size_t picture_of(std::span<const std::int32_t> pictures, std::int32_t value);

// The picture `way` from `picture` of `count`, going round or stopping.
[[nodiscard]] std::size_t step_index(std::size_t picture, std::size_t count, StepWay way, StepEnds ends);

// The preset a step `way` from `value` goes to, or `value` at an end it
// stops at.
[[nodiscard]] std::int32_t step_number(std::span<const std::int32_t> presets, std::int32_t value, StepWay way,
                                       StepEnds ends);

// The picture's value a step `way` from the picture at or below `value`.
[[nodiscard]] std::int32_t step_picture(std::span<const std::int32_t> pictures, std::int32_t value, StepWay way,
                                        StepEnds ends);

}  // namespace wh::match_setup::steps
