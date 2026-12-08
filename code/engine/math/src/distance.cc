// SPDX-License-Identifier: GPL-3.0-or-later
// The square root and vector length of WA.exe; both were checked against
// the original game.
#include <wh/math/distance.hh>

#include <wh/math/wrapping.hh>

#include <bit>
#include <cassert>
#include <cstdint>
#include <limits>

namespace wh::math {

namespace {

constexpr std::uint32_t MANTISSA_BITS = 14;
constexpr std::uint32_t MANTISSA_MASK = (1u << MANTISSA_BITS) - 1;

// floor(sqrt(value)) for value below 2^16, bit by bit.
constexpr std::uint32_t integer_root(std::uint32_t value) {
    std::uint32_t root = 0;

    for (std::uint32_t bit = 1u << 7; bit != 0; bit >>= 1) {
        const std::uint32_t candidate = root | bit;
        if (candidate * candidate <= value) {
            root = candidate;
        }
    }

    return root;
}

// WA.exe's two byte tables hold exactly these roots.
constexpr std::uint32_t root_of(std::uint32_t mantissa, bool doubled) {
    return integer_root((doubled ? 2u : 1u) * ((1u << MANTISSA_BITS) + mantissa));
}

// The root of a value whose highest set bit is `top`, given the 14 bits below
// that bit. An even distance from bit 14 takes the plain root, an odd one the
// doubled root, and what is left of the power of two becomes a shift.
std::uint32_t scaled_root(std::uint32_t mantissa, int top, std::uint32_t scale) {
    const int distance = top - static_cast<int>(MANTISSA_BITS);
    if (distance >= 0) {
        const bool odd = (distance & 1) != 0;
        return root_of(mantissa, odd) * scale << (distance >> 1);
    }

    const int below = 1 - distance;  // the left shift plus one, as WA.exe counts it
    const bool odd = (below & 1) != 0;
    return root_of(mantissa, !odd) * scale >> (below >> 1);
}

int top_bit(std::uint32_t value) { return std::bit_width(value) - 1; }

}  // namespace

std::uint32_t square_root(std::uint64_t value) {
    const auto high = static_cast<std::uint32_t>(value >> 32);
    if (high != 0) {
        // The root of the high word is worth 2^16 of the result.
        const int top = top_bit(high);
        const int distance = top - static_cast<int>(MANTISSA_BITS);
        const auto window = distance >= 0 ? high >> distance : static_cast<std::uint32_t>((value << -distance) >> 32);
        return scaled_root(window & MANTISSA_MASK, top, 1u << 16);
    }

    const auto low = static_cast<std::uint32_t>(value);
    if (low == 0) {
        return 0;
    }

    const int top = top_bit(low);
    const int distance = top - static_cast<int>(MANTISSA_BITS);
    const std::uint32_t window = distance >= 0 ? low >> distance : low << -distance;
    return scaled_root(window & MANTISSA_MASK, top, 1);
}

Fixed distance(Fixed dx, Fixed dy) {
    const auto square = [](Fixed value) {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(value.raw()) * value.raw());
    };
    return Fixed::from_raw(static_cast<std::int32_t>(square_root(square(dx) + square(dy))));
}

Fixed normalize(Fixed& dx, Fixed& dy, std::int32_t logic_version) {
    const std::int32_t length = distance(dx, dy).raw();
    if (length == 0) {
        return Fixed{};
    }

    const bool halved = logic_version >= 153 && length < 0;
    const std::int32_t divisor = halved ? static_cast<std::int32_t>(static_cast<std::uint32_t>(length) >> 1) : length;
    const auto x = fixed_divide(dx.raw(), divisor);
    const auto y = fixed_divide(dy.raw(), divisor);
    assert(x.has_value() && y.has_value());
    dx = Fixed::from_raw(halved ? x.value() / 2 : x.value());
    dy = Fixed::from_raw(halved ? y.value() / 2 : y.value());
    return Fixed::from_raw(halved ? std::numeric_limits<std::int32_t>::max() : length);
}

}  // namespace wh::math
