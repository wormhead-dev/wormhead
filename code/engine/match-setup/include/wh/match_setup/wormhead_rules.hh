// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::wormhead_rules -- a game's WORMHEAD rules block
// (wh/assets/game_files/wormhead_rules.hh) as the simulation's rules, and how
// a match set up from it takes them on. WA's setup takes no part in them: the
// match plays them once it has run.
#pragma once

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/zone.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_setup {

// The rules the simulation knows so far, from a game's block.
struct WormheadRules {
    std::optional<sim::RealtimeRule> realtime{};
    std::optional<sim::ZoneRule> zone{};

    friend bool operator==(const WormheadRules&, const WormheadRules&) = default;
};

// Whether the game has any rule the simulation turns on.
[[nodiscard]] bool any_rule(const WormheadRules& rules);

// The block of `rules`, as wh::assets::write_wormhead_rules writes it.
[[nodiscard]] std::vector<std::uint8_t> write_wormhead_rules(const WormheadRules& rules);

// The simulation's rules a block gives. A rule the simulation does not know
// yet reads as no rule; a block the reader refuses is refused as it is.
[[nodiscard]] std::expected<WormheadRules, assets::RulesProblem> read_wormhead_rules(
    std::span<const std::uint8_t> block);

// Turns `rules` on for the match `set_up` set up, and takes its start checksum
// again: the match now plays at WORMHEAD's logic version with its rules in
// the checksum.
void apply_wormhead_rules(SetUpMatch& set_up, const WormheadRules& rules);

}  // namespace wh::match_setup
