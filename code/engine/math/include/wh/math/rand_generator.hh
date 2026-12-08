// SPDX-License-Identifier: GPL-3.0-or-later
// The game's rand(), for the draws it takes outside a match's own
// generators: state = 214013 * state + 2531011 modulo 2^32, and a draw is the
// state's bits 16..30. Every draw the match setup takes follows its own
// srand, so one generator per use is enough. Like the match generators in
// random.hh it is a value, passed to whatever draws.
#pragma once

#include <cstdint>

namespace wh::math {

inline constexpr std::uint32_t RAND_MULTIPLIER = 214013;
inline constexpr std::uint32_t RAND_INCREMENT = 2531011;

class RandGenerator {
public:
    // srand(seed): the seed is the whole state.
    constexpr explicit RandGenerator(std::uint32_t seed = 1) : state_(seed) {}

    // rand(): one step, then the state's bits 16..30 (shifted down 16 and
    // masked with 0x7FFF), so 0..0x7FFF.
    constexpr std::int32_t next() {
        state_ = RAND_MULTIPLIER * state_ + RAND_INCREMENT;
        return static_cast<std::int32_t>((state_ >> 16) & 0x7FFFu);
    }

    [[nodiscard]] constexpr std::uint32_t state() const { return state_; }

    friend constexpr bool operator==(RandGenerator, RandGenerator) = default;

private:
    std::uint32_t state_;
};

}  // namespace wh::math
