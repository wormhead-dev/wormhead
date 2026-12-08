// SPDX-License-Identifier: GPL-3.0-or-later
// One worm of a roster record (0x28 bytes per worm, 8 of them). The match's
// teams and scheme setup writes its starting health, name and the zeroed
// fields after it; the match reads whether its alliance loses with it.
#pragma once

#include <wh/sim/checksum/stream_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct RosterWorm {
    std::uint16_t health = 0;  // the starting health
    // The alliance loses when this worm dies (a byte).
    std::uint8_t must_survive = 0;
    // The name, 16 bytes and a terminator; the roster builder copies 16
    // (strncpy).
    std::array<std::uint8_t, 17> name{};
    std::array<std::uint8_t, 6> unused_1{};
    std::uint8_t artillery = 0;  // the scheme's artillery mode
    std::uint8_t unused_2 = 0;
    std::uint16_t poison = 0;  // the poison the worm starts with
    // The worm starts at (start_x, start_y) instead of being placed.
    std::uint8_t has_start = 0;
    std::uint8_t unused_3 = 0;
    std::int32_t start_x = 0;  // in pixels
    std::int32_t start_y = 0;

    friend bool operator==(const RosterWorm&, const RosterWorm&) = default;
};

static_assert(sizeof(RosterWorm) == 0x28);
static_assert(StreamBlock<RosterWorm>);
static_assert(offsetof(RosterWorm, must_survive) == 0x02 && offsetof(RosterWorm, name) == 0x03 &&
              offsetof(RosterWorm, artillery) == 0x1A && offsetof(RosterWorm, poison) == 0x1C &&
              offsetof(RosterWorm, has_start) == 0x1E && offsetof(RosterWorm, start_x) == 0x20 &&
              offsetof(RosterWorm, start_y) == 0x24);

}  // namespace wh::sim
