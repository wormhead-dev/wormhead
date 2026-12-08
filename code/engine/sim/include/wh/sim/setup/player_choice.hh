// SPDX-License-Identifier: GPL-3.0-or-later
// One of the 13 player slots a match request
// fills: a machine in the match, as the recording's reader reads it from a
// replay's header or the host screen fills it for a live match.
// the match's teams and scheme setup copies an active slot into a participant
// record of the settings block.
#pragma once

#include <cstdint>
#include <vector>

namespace wh::sim::setup {

struct PlayerChoice {
    std::vector<std::uint8_t> name;  // up to 16 bytes, as counted in the header
    // Up to 48 bytes: the version record the scheme reader parses.
    std::vector<std::uint8_t> info;
    std::vector<std::uint8_t> league;  // up to 40 bytes
    std::int16_t machine = 0;
    std::uint8_t team_count = 0;
    std::uint32_t speech_country = 0;
    // Copied into the roster record when HostSwitches::from_wormnet is
    // set.
    std::int8_t flames = 0;

    friend bool operator==(const PlayerChoice&, const PlayerChoice&) = default;
};

}  // namespace wh::sim::setup
