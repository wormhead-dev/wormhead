// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound's volumes: a whole number from 0, silent, to FULL_VOLUME, as the
// front end's level table (wh-audio's frontend_level) reads it.
#pragma once

#include <cstdint>

namespace wh::sound {

// A volume goes from 0, silent, to this.
inline constexpr std::int32_t FULL_VOLUME = 100;
// A match's music at first, as a share of the match's volume: WA's.
inline constexpr std::int32_t MATCH_MUSIC_VOLUME = 75;

}  // namespace wh::sound
