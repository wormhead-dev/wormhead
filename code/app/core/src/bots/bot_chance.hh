// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/math/random.hh>

#include <cstdint>

namespace wh::app {

// What a bot leaves to chance, drawn from a seed: the same seed draws the
// same.
class BotChance {
public:
    explicit BotChance(std::uint32_t seed) : draws_(seed) {}

    // Sixteen random bits. The generator's low bits repeat soonest, so a draw
    // is its high ones.
    [[nodiscard]] std::uint32_t draw() { return draws_.next() >> HALF; }

    // A seed of all bits, for draws apart from these.
    [[nodiscard]] std::uint32_t seed() {
        const std::uint32_t high = draw() << HALF;
        return high | draw();
    }

    // A number from `least` to `most`, and true `percent` times in a hundred.
    [[nodiscard]] std::uint32_t pick(std::uint32_t least, std::uint32_t most) {
        return least + (draw() % (most - least + 1));
    }

    [[nodiscard]] bool likely(std::uint32_t percent) {
        constexpr std::uint32_t HUNDRED = 100;
        return pick(1, HUNDRED) <= percent;
    }

private:
    static constexpr std::uint32_t HALF = 16;

    math::Lcg draws_;
};

}  // namespace wh::app
