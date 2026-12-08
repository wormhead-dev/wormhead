// SPDX-License-Identifier: GPL-3.0-or-later
// The random generators of a WA.exe match: one linear congruential step,
// state = 1664525 * state + 1013904223 modulo 2^32, used three ways.
// The match generator adds the frame number to the state before each step,
// so the same draw on another frame gives another value; the other two are
// the plain step. The generators are values:
// they live in the match state and are passed to whatever draws from them.
#pragma once

#include <cstdint>

namespace wh::math {

inline constexpr std::uint32_t LCG_MULTIPLIER = 1664525;
inline constexpr std::uint32_t LCG_INCREMENT = 1013904223;

// The plain step.
class Lcg {
public:
    constexpr explicit Lcg(std::uint32_t state = 0) : state_(state) {}

    constexpr std::uint32_t next() {
        state_ = LCG_MULTIPLIER * state_ + LCG_INCREMENT;
        return state_;
    }

    [[nodiscard]] constexpr std::uint32_t state() const { return state_; }

    friend constexpr bool operator==(Lcg, Lcg) = default;

private:
    std::uint32_t state_;
};

// The match generator: the frame number is added before each step.
class MatchRandom {
public:
    constexpr explicit MatchRandom(std::uint32_t state = 0) : state_(state) {}

    constexpr std::uint32_t next(std::uint32_t frame) {
        state_ = LCG_MULTIPLIER * (frame + state_) + LCG_INCREMENT;
        return state_;
    }

    [[nodiscard]] constexpr std::uint32_t state() const { return state_; }

    friend constexpr bool operator==(MatchRandom, MatchRandom) = default;

private:
    std::uint32_t state_;
};

}  // namespace wh::math
