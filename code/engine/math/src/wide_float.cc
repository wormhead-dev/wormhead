// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/math/wide_float.hh>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace wh::math {

namespace {

// The digits a 53-bit result is worked out to.
constexpr int RESULT_BITS = 53;

// A square root's digits, two bits of the radicand at a time: the root so
// far, and the radicand less its square.
struct RootDigits {
    std::uint64_t root = 0;
    std::uint64_t rest = 0;

    void take(std::uint64_t pair) {
        rest = (rest << 2) | pair;
        const std::uint64_t trial = (root << 2) | 1;
        root <<= 1;

        if (rest >= trial) {
            rest -= trial;
            root |= 1;
        }
    }
};

// A long division's digits, one bit of the dividend at a time.
struct QuotientDigits {
    std::uint64_t divisor = 0;
    std::uint64_t quotient = 0;
    std::uint64_t rest = 0;

    void take(std::uint64_t bit) {
        rest = (rest << 1) | bit;
        quotient <<= 1;

        if (rest >= divisor) {
            rest -= divisor;
            quotient |= 1;
        }
    }
};

// `value` times 2^shift divided by `divisor`, to the last whole digit.
QuotientDigits divide_shifted(std::uint64_t value, int shift, std::uint64_t divisor) {
    QuotientDigits digits{.divisor = divisor};

    for (int bit = std::bit_width(value) - 1; bit >= 0; --bit) {
        digits.take((value >> bit) & 1);
    }

    for (int bit = 0; bit < shift; ++bit) {
        digits.take(0);
    }

    return digits;
}

}  // namespace

std::optional<double> wide_sqrt(std::int64_t value) {
    if (value < 0) {
        return std::nullopt;
    }

    const auto radicand = static_cast<std::uint64_t>(value);
    const int width = std::bit_width(radicand);
    // Scaled by 4^shift the radicand has 105 or 106 bits, so its root has
    // 53. The remainder decides the rounding: the root is never halfway.
    const int shift = ((2 * RESULT_BITS) - width) / 2;
    RootDigits digits;

    for (int pair = ((width + 1) / 2) - 1; pair >= 0; --pair) {
        digits.take((radicand >> (2 * pair)) & 3);
    }

    for (int pair = 0; pair < shift; ++pair) {
        digits.take(0);
    }

    const std::uint64_t rounded = digits.root + (digits.rest > digits.root ? 1 : 0);
    return std::ldexp(static_cast<double>(rounded), -shift);
}

double wide_divide(std::int64_t numerator, double denominator) {
    if (std::isnan(denominator)) {
        return denominator;
    }

    if (numerator == 0) {
        return 0.0;
    }

    const bool negative = numerator < 0;
    const auto bits = static_cast<std::uint64_t>(numerator);
    const std::uint64_t magnitude = negative ? 0 - bits : bits;
    int exponent = 0;
    const double fraction = std::frexp(denominator, &exponent);
    // The denominator is divisor * 2^(exponent - 53), the divisor 53 bits.
    const auto divisor = static_cast<std::uint64_t>(std::ldexp(fraction, RESULT_BITS));
    // Scaled to 106 bits the dividend's quotient has 53 or 54; a 54-bit one
    // is worked out again from one bit less.
    int shift = (2 * RESULT_BITS) - std::bit_width(magnitude);
    QuotientDigits digits = divide_shifted(magnitude, shift, divisor);
    if ((digits.quotient >> RESULT_BITS) != 0) {
        --shift;
        digits = divide_shifted(magnitude, shift, divisor);
    }

    // To nearest, a tie to the even quotient.
    const std::uint64_t twice = digits.rest << 1;
    const bool up = twice > divisor || (twice == divisor && (digits.quotient & 1) != 0);
    const double quotient =
        std::ldexp(static_cast<double>(digits.quotient + (up ? 1 : 0)), RESULT_BITS - shift - exponent);
    return negative ? -quotient : quotient;
}

std::int64_t wide_truncate(double value) {
    constexpr double LIMIT = 9223372036854775808.0;  // 2^63
    if (!(std::fabs(value) < LIMIT)) {
        return std::numeric_limits<std::int64_t>::min();
    }

    return static_cast<std::int64_t>(value);
}

}  // namespace wh::math
