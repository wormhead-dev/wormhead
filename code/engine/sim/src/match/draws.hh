// SPDX-License-Identifier: GPL-3.0-or-later
// Draws from the match's two checksummed random generators. Both live in
// the random block of the match data (RandomBlock::match_random and
// secondary_random), so every draw is part of the sync checksum.
#pragma once

#include <wh/math/random.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The frame number is mixed in, so the same draw on
// another frame gives another value.
inline std::uint32_t draw_match_random(MatchState& match) {
    math::MatchRandom random(match.data.random.match_random);
    const std::uint32_t value = random.next(match.data.frame.frame);
    match.data.random.match_random = random.state();
    return value;
}

// The plain step over secondary_random that effects draw from.
inline std::uint32_t draw_secondary_random(MatchState& match) {
    math::Lcg random(match.data.random.secondary_random);
    const std::uint32_t value = random.next();
    match.data.random.secondary_random = random.state();
    return value;
}

// The bag draw over a pair of bags: the roll picks a token from the first,
// which moves to the second; an emptied first bag takes the second's tokens
// back. The first bag must hold a token.
inline std::uint32_t draw_from_bag(MatchState& match, std::size_t pair, std::uint16_t roll) {
    ShuffleBag& current = match.data.random.bags[2 * pair];
    ShuffleBag& drawn = match.data.random.bags[2 * pair + 1];
    const auto index = static_cast<std::size_t>(roll % static_cast<std::uint32_t>(current.remaining));
    const std::uint32_t token = current.entries[index];
    drawn.entries[static_cast<std::size_t>(drawn.remaining)] = token;
    --current.remaining;
    ++drawn.remaining;
    current.entries[index] = current.entries[static_cast<std::size_t>(current.remaining)];

    if (current.remaining == 0) {
        for (std::int32_t at = 0; at < drawn.remaining; ++at) {
            current.entries[static_cast<std::size_t>(at)] = drawn.entries[static_cast<std::size_t>(at)];
        }

        current.remaining = drawn.remaining;
        drawn.remaining = 0;
    }

    return token;
}

}  // namespace wh::sim
