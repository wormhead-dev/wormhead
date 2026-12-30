// SPDX-License-Identifier: GPL-3.0-or-later
// Random numbers for what WORMHEAD makes itself and the game never did, its
// own maps so far: SplitMix64, a value passed to whatever draws from it. Only
// whole numbers come out, so that a seed gives the same with every compiler.
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace wh::math {

class RandomSource {
public:
    constexpr explicit RandomSource(std::uint64_t seed) : state_(seed) {}

    // A seed of its own for each purpose and each number, from one seed.
    [[nodiscard]] static constexpr std::uint64_t derive(std::uint64_t seed, std::uint64_t purpose,
                                                        std::uint64_t number = 0) {
        return mix(seed ^ (purpose * STEP) ^ (number * NUMBER_STEP));
    }

    constexpr std::uint64_t next() {
        state_ += STEP;
        return mix(state_);
    }

    // From low to high, both included; low when there is nothing between them.
    constexpr std::int32_t between(std::int32_t low, std::int32_t high) {
        const std::uint64_t drawn = next();

        if (high <= low) {
            return low;
        }

        const auto count = static_cast<std::uint64_t>(std::int64_t{high} - low + 1);
        return static_cast<std::int32_t>(low + static_cast<std::int64_t>(drawn % count));
    }

    constexpr bool chance(std::uint32_t percent) { return next() % PERCENT < percent; }

    // -1 or 1.
    constexpr std::int32_t side() { return pick({-1, 1}); }

    template <typename Value>
    constexpr Value pick(std::initializer_list<Value> values) {
        return values.begin()[next() % values.size()];
    }

    template <typename Value>
    void shuffle(std::vector<Value>& values) {
        for (std::size_t left = values.size(); left > 1; --left) {
            const std::int32_t other = between(0, static_cast<std::int32_t>(left) - 1);
            std::swap(values[left - 1], values[static_cast<std::size_t>(other)]);
        }
    }

private:
    static constexpr std::uint64_t STEP = 0x9E3779B97F4A7C15;
    static constexpr std::uint64_t NUMBER_STEP = 0xD1B54A32D192ED03;
    static constexpr std::uint64_t PERCENT = 100;

    [[nodiscard]] static constexpr std::uint64_t mix(std::uint64_t value) {
        value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9;
        value = (value ^ (value >> 27U)) * 0x94D049BB133111EB;
        return value ^ (value >> 31U);
    }

    std::uint64_t state_;
};

}  // namespace wh::math
