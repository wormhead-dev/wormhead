// SPDX-License-Identifier: GPL-3.0-or-later
// The recorded turn order of a match request (a replay header's rows 18..23
// for kind 1): how the alliances' first teams are chosen, and each
// alliance's stocked weapons when the header has them.
#pragma once

#include <wh/sim/state/settings.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim::setup {

struct AllianceChoice {
    struct Entry {
        std::int8_t first_team = 0;
        // The front end's own, per alliance, outside the settings block.
        std::optional<std::array<std::uint8_t, 0x8E>> stocked_weapons;

        friend bool operator==(const Entry&, const Entry&) = default;
    };

    // 0: drawn; 0xFFFF: drawn, then read over; any other value: read.
    std::uint16_t mode = 0;
    std::int8_t lead = 0;
    std::vector<Entry> entries;
    std::optional<WormSelect> worm_select;  // header format 12 and up, logic -1..1

    friend bool operator==(const AllianceChoice&, const AllianceChoice&) = default;
};

}  // namespace wh::sim::setup
