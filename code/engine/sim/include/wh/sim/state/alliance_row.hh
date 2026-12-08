// SPDX-License-Identifier: GPL-3.0-or-later
// One alliance's row in the match settings block (0x11E bytes per alliance, 6
// of them): which of its teams opens, then its weapon rows, which the
// simulation does not read yet.
#pragma once

#include <wh/sim/checksum/stream_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct AllianceRow {
    // Which of the alliance's teams, counted in roster order, takes
    // its first turn.
    std::int8_t opening_team = 0;
    std::uint8_t unused_1 = 0;
    // Per weapon kind the alliance's ammunition and the turns before it may
    // use it, read signed into the match's inventories.
    std::array<std::int16_t, 71> ammo{};
    std::array<std::int16_t, 71> delays{};

    friend bool operator==(const AllianceRow&, const AllianceRow&) = default;
};

static_assert(sizeof(AllianceRow) == 0x11E);
static_assert(StreamBlock<AllianceRow>);
static_assert(offsetof(AllianceRow, ammo) == 0x02 && offsetof(AllianceRow, delays) == 0x90);

}  // namespace wh::sim
