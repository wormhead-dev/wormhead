// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::sound {

// The frames a second the app's sound is mixed for: the menu's and a
// match's, which one stream plays.
inline constexpr std::uint32_t SOUND_RATE = 44100;

}  // namespace wh::sound
