// SPDX-License-Identifier: GPL-3.0-or-later
// The match's clock: WA.exe steps a match 50 frames a second, so each
// frame moves the match's clocks, fuses and countdowns on by 20 ms.
#pragma once

#include <cstdint>

namespace wh::sim {

inline constexpr std::int32_t FRAMES_A_SECOND = 50;
inline constexpr std::int32_t FRAME_MS = 1000 / FRAMES_A_SECOND;

}  // namespace wh::sim
