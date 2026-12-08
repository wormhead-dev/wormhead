// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's teams this machine sees: each player's alliance
// mask, the bits of the colours its teams wear, decides which teams the local
// player's machine shows: the message board's team-only lines, a hidden team's
// cursor and the crates' contents. It also lists the colours of the teams
// allied to the local player that another player owns (the weapon panel's
// markers).
#pragma once

#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::renderer::match_view {

// By team number, 1..6; entry 0 is no team.
inline constexpr std::size_t SEEN_SLOTS = 7;

struct TeamsSeen {
    std::array<bool, SEEN_SLOTS> seen{};
    // Each allied colour once, as its marker (colour + 0x10), in roster order.
    std::vector<std::int32_t> allied_markers;
    // The local player's mask: the chat groups it reads.
    std::uint32_t local_mask = 0;
};

// A team with no player is seen while a recording plays (plays_recording). A
// team with a player is seen unless the match has participants, no recording
// plays, and the local player's mask shares no bit with the team's colour (from
// logic version 131) or with its owner's whole mask (before it).
[[nodiscard]] TeamsSeen teams_seen(const sim::SettingsBlock& settings);

}  // namespace wh::renderer::match_view
