// SPDX-License-Identifier: GPL-3.0-or-later
// Angles, sine, cosine and arctangent as WA.exe computes them. A full turn is
// 0x10000 units and every angle is taken modulo a turn. Sine and cosine
// interpolate a 1024-step table; the arctangent is an odd polynomial extended
// to any slope and to any direction.
#pragma once

#include <wh/math/fixed.hh>

#include <array>
#include <cstdint>

namespace wh::math {

struct Angle {
    std::uint16_t units = 0;  // 0x10000 to a turn

    friend constexpr bool operator==(Angle, Angle) = default;
};

inline constexpr Angle QUARTER_TURN{0x4000};
inline constexpr Angle HALF_TURN{0x8000};

// The table both lookups read: trunc(sin(2 pi i / 1024) * 65536) for i in
// 0..1280, a turn plus a quarter so that cosine can read it a quarter ahead.
inline constexpr std::size_t SINE_TABLE_SIZE = 1024 + 256 + 1;
[[nodiscard]] const std::array<std::int32_t, SINE_TABLE_SIZE>& sine_table();

[[nodiscard]] Fixed sine(Angle angle);
[[nodiscard]] Fixed cosine(Angle angle);

// The direction of a slope: atan(slope) as an angle in (-quarter, quarter),
// wrapped to 16 bits.
[[nodiscard]] Angle atan(Fixed slope);

// The direction of the vector (x, y), or 0 when |x| + |y| is below 6 raw
// units.
[[nodiscard]] Angle atan2(Fixed y, Fixed x);

}  // namespace wh::math
