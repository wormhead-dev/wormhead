// SPDX-License-Identifier: GPL-3.0-or-later
// Sine, cosine and arctangent of WA.exe. Each was checked against the
// original game on every angle and on a spread of slopes and vectors.
#include <wh/math/angle.hh>

#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::math {

namespace {

constexpr Fixed ONE = Fixed::from_raw(Fixed::ONE_RAW);

// The interpolation both lookups share: the top ten bits of the angle pick a
// table step, the low six bits are the fraction across it.
Fixed interpolate(std::size_t index, Angle angle) {
    const auto& table = sine_table();
    const std::int32_t low = table[index];
    const std::int32_t step = table[index + 1] - low;
    const std::int32_t fraction = (angle.units & 0x3F) << 10;
    return Fixed::from_raw(low + static_cast<std::int32_t>((static_cast<std::int64_t>(step) * fraction) >> 16));
}

std::size_t step_of(Angle angle) { return static_cast<std::size_t>(angle.units >> 6); }

// atan(x) for x in [-1, 1] in angle units: an odd polynomial in x^2, divided
// down by 0x6487E.
std::int32_t atan_polynomial(Fixed x) {
    const Fixed x2 = x * x;
    Fixed sum = Fixed::from_raw(0x555) * x2;
    sum = (sum - Fixed::from_raw(0x15CB)) * x2;
    sum = (sum + Fixed::from_raw(0x2E1D)) * x2;
    sum = (sum - Fixed::from_raw(0x548E)) * x2;
    sum = (sum + Fixed::from_raw(0xFFF7)) * x;
    return (sum / Fixed::from_raw(0x6487E)).raw();
}

Angle wrapped(std::int32_t units) { return Angle{static_cast<std::uint16_t>(units)}; }

// The absolute value as WA.exe computes it: 0x80000000 stays negative.
std::int32_t magnitude(Fixed value) { return wrapping_abs(value.raw()); }

}  // namespace

Fixed sine(Angle angle) { return interpolate(step_of(angle), angle); }

Fixed cosine(Angle angle) { return interpolate(step_of(angle) + 256, angle); }

Angle atan(Fixed slope) {
    // Beyond 45 degrees the polynomial runs on the reciprocal slope.
    if (slope > ONE) {
        return wrapped(QUARTER_TURN.units - atan_polynomial(ONE / slope));
    }

    if (slope < -ONE) {
        return wrapped(-QUARTER_TURN.units - atan_polynomial(ONE / slope));
    }

    return wrapped(atan_polynomial(slope));
}

Angle atan2(Fixed y, Fixed x) {
    const std::int32_t size_x = magnitude(x);
    const std::int32_t size_y = magnitude(y);
    const auto sum = static_cast<std::int32_t>(static_cast<std::uint32_t>(size_x) + static_cast<std::uint32_t>(size_y));
    if (sum < 6) {
        return Angle{};
    }

    if (size_x < size_y) {
        // Steeper than 45 degrees: measure from the y axis.
        const std::int32_t axis = y.raw() >= 0 ? QUARTER_TURN.units : -QUARTER_TURN.units;
        return wrapped(axis - atan(x / y).units);
    }

    if (x.raw() >= 0) {
        return atan(y / x);
    }

    return wrapped(atan(y / x).units + HALF_TURN.units);
}

}  // namespace wh::math
