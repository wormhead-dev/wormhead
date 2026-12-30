// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::wormhead_rules -- the WORMHEAD rules block turned into the
// simulation's own rule structs. The block is read by wh-assets; this library
// checks that its rules make a playable game and that this build supports them,
// and carries them into the match request and the match itself.
#pragma once

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_setup {

// The simulation's copy of the rules a block gives.
[[nodiscard]] sim::WormheadRules wormhead_rules_of(const assets::WormheadRules& rules);

// The block those rules come from: wormhead_rules_of the other way. None for
// rules no block can hold, which unplayable_wormhead_rules refuses too.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> wormhead_rules_block(const sim::WormheadRules& rules);

// Why `rules` cannot make a playable game, or none: the schema's enum, map
// zone, fog and water ranges, which wh-assets checks on bytes and this checks
// on sim rules constructed directly, and combinations such as a race with or
// without a finish zone.
[[nodiscard]] std::optional<sim::setup::SetupStop> unplayable_wormhead_rules(const sim::WormheadRules& rules);

// The rules a raw block gives: none for no block or a block with no active
// rule (including the default version byte alone). A block of a later version,
// or with a rule this build doesn't know, stops as NEWER_RULES, any other that
// doesn't read as UNREADABLE_RULES, and an unplayable combination as
// UNPLAYABLE_RULES.
[[nodiscard]] std::expected<std::optional<sim::WormheadRules>, sim::setup::SetupStop> parse_wormhead_rules(
    std::span<const std::uint8_t> block);

// Whether this build plays every rule `rules` asks for. Supported now is a
// game with no active rule (WA's own path) and WORMHEAD's STANDARD game mode
// with SEQUENTIAL or SIMULTANEOUS turns and the SETTLE or IMMEDIATE turn-end
// policy, and no ghost worms, community rules, map zones, fog of war or rising
// water. Anything else active is refused rather than silently played as WA's
// or with rules this build lacks.
[[nodiscard]] bool supported_wormhead_rules(const sim::WormheadRules& rules);

// Why `rules` cannot enter playable setup in this build, or none:
// unplayable_wormhead_rules and then the build-support gate (the same
// UNPLAYABLE_RULES stop wormhead_rules_for_match gives).
[[nodiscard]] std::optional<sim::setup::SetupStop> playable_wormhead_rules(const sim::WormheadRules& rules);

// The rules a match request starts from: parsed and playable, and one this
// build supports. None for no active rule.
[[nodiscard]] std::expected<std::optional<sim::WormheadRules>, sim::setup::SetupStop> wormhead_rules_for_match(
    std::span<const std::uint8_t> block);

// Whether a lobby greeting's block can be played here: no block or no active
// rule is accepted, and an unreadable, unplayable or unsupported one is not.
[[nodiscard]] bool plays_wormhead_rules(std::span<const std::uint8_t> block);

// Whether a block asks for simultaneous turns, where a round plays one team
// of each player. False for no block, a block with no active rule and one
// that doesn't read.
[[nodiscard]] bool asks_simultaneous_turns(std::span<const std::uint8_t> block);

}  // namespace wh::match_setup
