// SPDX-License-Identifier: GPL-3.0-or-later
// The 32-bit and 16.16 arithmetic the land generator does, as WA.exe's
// adds, multiplies, divides and its fixed-point helpers do it. wh-math has
// the same functions for the simulation; wh-assets does not depend on it,
// so the generator keeps this copy.
// Private to wh-assets.
#pragma once

#include <cstdint>

namespace wh::assets::landgen {

[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

// A 32-bit multiply: the low 32 bits of the product.
[[nodiscard]] constexpr std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

// A 16.16 product: bits 16..47 of the 64-bit product.
[[nodiscard]] constexpr std::int32_t fixed_mul(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(a) * b) >> 16);
}

// The magnitude, the most negative value staying itself.
[[nodiscard]] constexpr std::int32_t wrapping_abs(std::int32_t a) { return a < 0 ? wrapping_sub(0, a) : a; }

// An arithmetic shift right.
[[nodiscard]] constexpr std::int32_t shift_right(std::int32_t a, int bits) { return a >> bits; }

// A shift left that wraps.
[[nodiscard]] constexpr std::int32_t shift_left(std::int32_t a, int bits) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) << bits);
}

// A signed divide where the generator's operands keep it from faulting (the
// callers check the divisor); the quotient truncated toward zero, wrapped.
[[nodiscard]] std::int32_t divide(std::int64_t dividend, std::int32_t divisor);

// (a << 16) / b, the dividend widened to 64 bits.
[[nodiscard]] std::int32_t fixed_divide(std::int32_t a, std::int32_t b);

// sqrt(dx * dx + dy * dy) of a 16.16 vector (with the table-driven root,
// eight significant bits, rounded down).
[[nodiscard]] std::int32_t distance(std::int32_t dx, std::int32_t dy);

}  // namespace wh::assets::landgen
