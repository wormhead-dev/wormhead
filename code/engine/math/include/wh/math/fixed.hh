// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math::Fixed -- WA.exe's signed 16.16 fixed-point number, used for
// positions, speeds and scales. The arithmetic gives WA.exe's results: a
// product keeps bits 16..47 of the signed 64-bit product, and a quotient is
// (a << 16) / b truncated toward zero, the dividend widened to 64 bits. Sums
// and differences wrap at 32 bits.
#pragma once

#include <cassert>
#include <compare>
#include <cstdint>
#include <limits>

namespace wh::math {

class Fixed {
public:
    static constexpr std::int32_t WHOLE_SHIFT = 16;
    static constexpr std::int32_t ONE_RAW = 1 << WHOLE_SHIFT;

    constexpr Fixed() = default;

    [[nodiscard]] static constexpr Fixed from_raw(std::int32_t raw) {
        Fixed value;
        value.raw_ = raw;
        return value;
    }

    [[nodiscard]] static constexpr Fixed from_int(std::int32_t whole) {
        return from_raw(static_cast<std::int32_t>(static_cast<std::uint32_t>(whole) << WHOLE_SHIFT));
    }

    [[nodiscard]] constexpr std::int32_t raw() const { return raw_; }

    // The integer part as WA.exe reads it (shifted down 16): rounds toward negative infinity.
    [[nodiscard]] constexpr std::int32_t whole() const { return raw_ >> WHOLE_SHIFT; }

    friend constexpr bool operator==(Fixed, Fixed) = default;

    friend constexpr std::strong_ordering operator<=>(Fixed a, Fixed b) { return a.raw_ <=> b.raw_; }

    friend constexpr Fixed operator+(Fixed a, Fixed b) { return from_bits(bits(a) + bits(b)); }

    friend constexpr Fixed operator-(Fixed a, Fixed b) { return from_bits(bits(a) - bits(b)); }

    constexpr Fixed operator-() const { return from_bits(0u - bits(*this)); }

    constexpr Fixed& operator+=(Fixed other) { return *this = *this + other; }

    constexpr Fixed& operator-=(Fixed other) { return *this = *this - other; }

    // A 16.16 product: bits 16..47 of the signed 64-bit product.
    friend constexpr Fixed operator*(Fixed a, Fixed b) {
        return from_raw(static_cast<std::int32_t>((static_cast<std::int64_t>(a.raw_) * b.raw_) >> WHOLE_SHIFT));
    }

    // (a << 16) / b, truncated toward zero. WA.exe faults when b is zero or
    // the quotient does not fit in 32 bits; both are preconditions here.
    friend constexpr Fixed operator/(Fixed a, Fixed b) {
        assert(b.raw_ != 0);
        const std::int64_t quotient = static_cast<std::int64_t>(a.raw_) * ONE_RAW / b.raw_;
        assert(quotient >= std::numeric_limits<std::int32_t>::min() &&
               quotient <= std::numeric_limits<std::int32_t>::max());
        return from_raw(static_cast<std::int32_t>(quotient));
    }

private:
    static constexpr std::uint32_t bits(Fixed value) { return static_cast<std::uint32_t>(value.raw_); }

    static constexpr Fixed from_bits(std::uint32_t value) { return from_raw(static_cast<std::int32_t>(value)); }

    std::int32_t raw_ = 0;
};

}  // namespace wh::math
