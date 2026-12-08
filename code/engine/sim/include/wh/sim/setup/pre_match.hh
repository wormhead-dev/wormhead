// SPDX-License-Identifier: GPL-3.0-or-later
// The pre-match code's working globals: the settings block, the active
// scheme (the scheme's expansion edits it, and the weapon rows read it
// after), the rolling seed, the count of earlier games and the alliances'
// stocked weapons. Each pre-match function works on them in place, as the
// game's steps do.
#pragma once

#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

inline constexpr std::size_t STOCKED_WEAPONS_SIZE = 0x8E;

struct PreMatch {
    SettingsBlock settings{};
    std::array<std::uint8_t, 402> scheme{};
    std::uint32_t rolling_seed = 0;
    // How many games of the match came before this one (a dword);
    // the alliances' weapon rows counts this one in.
    std::uint32_t earlier_games = 0;
    // Per alliance, the weapons stockpiling carries over (zero in a
    // fresh process, the header's when it has them).
    std::array<std::array<std::uint8_t, STOCKED_WEAPONS_SIZE>, 6> stocked_weapons{};

    friend bool operator==(const PreMatch&, const PreMatch&) = default;
};

}  // namespace wh::sim::setup
