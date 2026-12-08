// SPDX-License-Identifier: GPL-3.0-or-later
// The generator's integer arithmetic: the 16.16 divide, a vector's length
// and the root under it.
#include <landgen/fixed_math.hh>

#include <bit>
#include <cstdint>

namespace wh::assets::landgen {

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

// WA.exe's two byte tables of roots hold exactly these.
constexpr std::uint32_t root_of(std::uint32_t mantissa, bool doubled) {
    return integer_root((doubled ? 2u : 1u) * ((1u << MANTISSA_BITS) + mantissa));
}

// The root of a value whose highest set bit is `top`, given the 14 bits below
// that bit: an even distance from bit 14 takes the plain root, an odd one the
// doubled root, and the rest of the power of two becomes a shift.
std::uint32_t scaled_root(std::uint32_t mantissa, int top, std::uint32_t scale) {
    const int from_mantissa = top - static_cast<int>(MANTISSA_BITS);
    if (from_mantissa >= 0) {
        return root_of(mantissa, (from_mantissa & 1) != 0) * scale << (from_mantissa >> 1);
    }

    const int below = 1 - from_mantissa;  // the left shift plus one, as WA.exe counts it
    return root_of(mantissa, (below & 1) == 0) * scale >> (below >> 1);
}

int top_bit(std::uint32_t value) { return std::bit_width(value) - 1; }

// The table-driven root, eight significant bits, rounded down (a high word
// of 0 included).
std::uint32_t square_root(std::uint64_t value) {
    const auto high = static_cast<std::uint32_t>(value >> 32);
    if (high != 0) {
        const int top = top_bit(high);
        const int from_mantissa = top - static_cast<int>(MANTISSA_BITS);
        const auto window =
            from_mantissa >= 0 ? high >> from_mantissa : static_cast<std::uint32_t>((value << -from_mantissa) >> 32);
        return scaled_root(window & MANTISSA_MASK, top, 1u << 16);
    }

    const auto low = static_cast<std::uint32_t>(value);
    if (low == 0) {
        return 0;
    }

    const int top = top_bit(low);
    const int from_mantissa = top - static_cast<int>(MANTISSA_BITS);
    const std::uint32_t window = from_mantissa >= 0 ? low >> from_mantissa : low << -from_mantissa;
    return scaled_root(window & MANTISSA_MASK, top, 1);
}

}  // namespace

std::int32_t divide(std::int64_t dividend, std::int32_t divisor) {
    if (divisor == 0) {
        return 0;  // the callers never divide by 0 (WA.exe would fault)
    }

    return static_cast<std::int32_t>(static_cast<std::uint64_t>(dividend / divisor));
}

std::int32_t fixed_divide(std::int32_t a, std::int32_t b) { return divide(std::int64_t{a} * 0x10000, b); }

std::int32_t distance(std::int32_t dx, std::int32_t dy) {
    const auto square = [](std::int32_t value) {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(value) * value);
    };
    return static_cast<std::int32_t>(square_root(square(dx) + square(dy)));
}

}  // namespace wh::assets::landgen
