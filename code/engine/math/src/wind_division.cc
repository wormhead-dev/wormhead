// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/math/wind_division.hh>

#include <bit>
#include <cstdint>

namespace wh::math {

namespace {

constexpr std::uint32_t THIRD_RECIPROCAL = 0x55555555U;

constexpr std::uint32_t low_word(std::uint64_t value) { return static_cast<std::uint32_t>(value); }

// The carry a sum leaves in the next word, of which the game keeps the low
// byte; these sums carry at most two.
constexpr std::uint32_t carry(std::uint64_t value) { return static_cast<std::uint8_t>(value >> 32); }

}  // namespace

std::int32_t wind_divide(const Product96& product) {
    const std::int32_t signed_high = product.high;
    const std::uint32_t middle = product.middle;
    const std::uint32_t low = product.low;
    const auto high_bits = std::bit_cast<std::uint32_t>(signed_high);
    const std::uint32_t sign_mask = signed_high < 0 ? UINT32_MAX : 0U;

    // The three limbs times the reciprocal.
    const std::uint64_t low_product = static_cast<std::uint64_t>(low) * THIRD_RECIPROCAL;
    const std::uint64_t middle_product = static_cast<std::uint64_t>(middle) * THIRD_RECIPROCAL;
    const auto high_product = static_cast<std::uint64_t>(static_cast<std::int64_t>(signed_high) *
                                                         static_cast<std::int64_t>(THIRD_RECIPROCAL));
    const std::uint64_t product_middle_sum = (low_product >> 32) + low_word(middle_product);
    const std::uint32_t product_middle = low_word(product_middle_sum);
    const std::uint64_t product_high_sum =
        static_cast<std::uint64_t>(low_word(high_product)) + carry(product_middle_sum) + (middle_product >> 32);
    const std::uint32_t product_high = low_word(product_high_sum);
    const std::uint32_t product_top = static_cast<std::uint32_t>(high_product >> 32) + carry(product_high_sum);

    // The first fold; the sign mask doubled as a
    // zero-extended 32-bit value.
    const std::uint64_t first_low = static_cast<std::uint64_t>(low) + low_word(low_product);
    const std::uint64_t first_middle = static_cast<std::uint64_t>(carry(first_low)) + middle + product_middle;
    const std::uint64_t first_high = static_cast<std::uint64_t>(carry(first_middle)) + high_bits + product_high;
    const std::uint64_t first_top = static_cast<std::uint64_t>(carry(first_high)) + sign_mask + product_top;
    const std::uint32_t doubled_sign = carry(first_top) + sign_mask * 2U;

    // The second fold.
    const std::uint64_t second_low = static_cast<std::uint64_t>(low_word(first_middle)) + low_word(low_product);
    const std::uint64_t second_middle =
        static_cast<std::uint64_t>(carry(second_low)) + low_word(first_high) + product_middle;
    const std::uint64_t second_high =
        static_cast<std::uint64_t>(carry(second_middle)) + low_word(first_top) + product_high;
    const std::uint64_t second_top =
        static_cast<std::uint64_t>(carry(second_high)) + low_word(doubled_sign) + product_top;

    // The third fold.
    const std::uint64_t third_low = static_cast<std::uint64_t>(low_word(second_middle)) + low_word(low_product);
    const std::uint64_t third_middle =
        static_cast<std::uint64_t>(carry(third_low)) + low_word(second_high) + product_middle;
    const std::uint64_t third_high =
        static_cast<std::uint64_t>(carry(third_middle)) + low_word(second_top) + product_high;

    // Rounding a negative value toward zero, then the shifts by 30. Only the
    // low word is returned, so the top limb's sums are left out.
    const std::uint64_t corrected_low = static_cast<std::uint64_t>(low_word(third_middle)) + (sign_mask & 0x40000000U);
    const std::uint64_t corrected_middle = static_cast<std::uint64_t>(low_word(third_high)) + carry(corrected_low);
    return std::bit_cast<std::int32_t>((low_word(corrected_low) >> 30) | (low_word(corrected_middle) << 2));
}

std::int32_t wind_divide(std::int64_t value) {
    const auto input = std::bit_cast<std::uint64_t>(value);
    const std::uint32_t low = low_word(input);
    const auto high_bits = static_cast<std::uint32_t>(input >> 32);
    const auto signed_high = std::bit_cast<std::int32_t>(high_bits);
    const std::uint32_t sign_mask = signed_high < 0 ? UINT32_MAX : 0U;

    // The 64-bit multiply's partial products.
    const std::uint64_t low_product = static_cast<std::uint64_t>(low) * THIRD_RECIPROCAL;
    const auto high_product = static_cast<std::uint64_t>(static_cast<std::int64_t>(signed_high) *
                                                         static_cast<std::int64_t>(THIRD_RECIPROCAL));
    const std::uint64_t product_middle_sum = (low_product >> 32) + low_word(high_product);
    const std::uint32_t product_middle = low_word(product_middle_sum);
    const std::uint32_t product_top = static_cast<std::uint32_t>(high_product >> 32) + carry(product_middle_sum);

    // The first fold.
    const std::uint64_t first_low = static_cast<std::uint64_t>(low_word(low_product)) + low;
    const std::uint64_t first_middle = static_cast<std::uint64_t>(carry(first_low)) + high_bits + product_middle;
    const std::uint64_t first_top = static_cast<std::uint64_t>(carry(first_middle)) + product_top + sign_mask;
    std::uint32_t top = carry(first_top) + sign_mask * 2U;

    // The second fold.
    const std::uint64_t second_low = static_cast<std::uint64_t>(low_word(first_middle)) + low_word(low_product);
    const std::uint64_t second_middle =
        static_cast<std::uint64_t>(carry(second_low)) + low_word(first_top) + product_middle;
    top += carry(second_middle) + product_top;

    // Rounding toward zero and the shift by 14.
    const std::uint64_t corrected_low = static_cast<std::uint64_t>(low_word(second_middle)) + (sign_mask & 0x4000U);
    top += carry(corrected_low);
    return std::bit_cast<std::int32_t>((low_word(corrected_low) >> 14) | (top << 18));
}

Product96 wind_product(std::int64_t value, std::int32_t factor) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    const std::uint64_t low_product = static_cast<std::uint64_t>(low_word(bits)) * std::bit_cast<std::uint32_t>(factor);
    const std::int64_t high_product =
        static_cast<std::int64_t>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits >> 32))) * factor;
    const std::uint64_t middle =
        static_cast<std::uint64_t>(low_word(std::bit_cast<std::uint64_t>(high_product))) + (low_product >> 32);
    const std::uint32_t high =
        static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(high_product) >> 32) + carry(middle);
    return Product96{
        .low = low_word(low_product), .middle = low_word(middle), .high = std::bit_cast<std::int32_t>(high)};
}

}  // namespace wh::math
