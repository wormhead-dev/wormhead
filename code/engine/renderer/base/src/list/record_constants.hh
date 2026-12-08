// SPDX-License-Identifier: GPL-3.0-or-later
// The values WA.exe's pushers write as constants instead of taking them from
// the caller (record.hh leaves them out of the records).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/sort_key.hh>

#include <cstdint>

namespace wh::renderer {

// Both polyline pushers write it.
inline constexpr SortKey POLYLINE_KEY{0xE0000};

// The sky strips' key, and the world y they are projected from (0xFF000000,
// that is -256.0).
inline constexpr SortKey TILED_BACKGROUND_KEY{0x1B0000};
inline constexpr math::Fixed TILED_BACKGROUND_Y = math::Fixed::from_int(-256);

// The landscape's key and its draw mode (grid 1, colour-keyed).
inline constexpr SortKey LANDSCAPE_KEY{0x180000};
inline constexpr std::uint32_t LANDSCAPE_MODE = 1;

// The pushers round a position down to whole pixels by and-ing it with this.
inline constexpr std::uint32_t WHOLE_PIXELS_MASK = 0xFFFF0000;

}  // namespace wh::renderer
