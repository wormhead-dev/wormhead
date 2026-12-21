// SPDX-License-Identifier: GPL-3.0-or-later
// The WORMHEAD rules a match plays by, as the simulation holds them: the game
// and turn modes, the turn end, ghost worms, the map's spawn and finish zones,
// the community rules, fog of war and the rising water. These mirror the rules
// block wh-assets reads, without wh-sim depending on wh-assets.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::sim {

enum class WormheadGameMode : std::uint8_t {
    STANDARD,  // the last team or alliance standing wins
    RACE,      // reach the finish zone first
};

enum class WormheadTurnMode : std::uint8_t {
    SEQUENTIAL,    // one team's turn after another
    SIMULTANEOUS,  // every team in play plays in the same turn window
};

enum class WormheadTurnEndPolicy : std::uint8_t {
    IMMEDIATE,  // the next turn starts after the last input frame; physics continues
    SETTLE,     // the next turn waits for physics and pending actions to resolve
};

enum class WormheadCrateBeforeAttack : std::uint8_t {
    OFF,
    ANY,
    WEAPON,
    HEALTH,
};

enum class WormheadAttackTargetRule : std::uint8_t {
    OFF,
    LEADER,
    NOT_LAST,
};

struct WormheadCommunityRules {
    WormheadCrateBeforeAttack crate_before_attack = WormheadCrateBeforeAttack::OFF;
    bool require_attack_from_rope = false;
    WormheadAttackTargetRule attack_target = WormheadAttackTargetRule::OFF;

    friend bool operator==(const WormheadCommunityRules&, const WormheadCommunityRules&) = default;
};

[[nodiscard]] constexpr bool any_rule(const WormheadCommunityRules& rules) {
    return rules.crate_before_attack != WormheadCrateBeforeAttack::OFF || rules.require_attack_from_rope ||
           rules.attack_target != WormheadAttackTargetRule::OFF;
}

// A rectangle of the map in pixels: its left and top are inside, its right
// and bottom outside.
struct WormheadMapRegion {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend bool operator==(const WormheadMapRegion&, const WormheadMapRegion&) = default;
};

struct WormheadMapRules {
    std::optional<WormheadMapRegion> spawn_zone{};
    std::optional<WormheadMapRegion> finish_zone{};

    friend bool operator==(const WormheadMapRules&, const WormheadMapRules&) = default;
};

struct WormheadFogOfWarRule {
    std::int32_t radius = 960;
    std::int32_t cell_size = 8;
    bool line_of_sight = true;

    friend bool operator==(const WormheadFogOfWarRule&, const WormheadFogOfWarRule&) = default;
};

struct WormheadRisingWaterRule {
    // The number of completed turns before the water first rises, from 0; the
    // turns between later rises, at least 1; and the pixels each rise adds.
    std::int32_t first_turn = 16;
    std::int32_t interval = 1;
    std::int32_t rise_pixels = 20;

    friend bool operator==(const WormheadRisingWaterRule&, const WormheadRisingWaterRule&) = default;
};

struct WormheadRules {
    WormheadGameMode game_mode = WormheadGameMode::STANDARD;
    WormheadTurnMode turn_mode = WormheadTurnMode::SEQUENTIAL;
    WormheadTurnEndPolicy turn_end = WormheadTurnEndPolicy::SETTLE;
    bool ghost_worms = false;
    WormheadCommunityRules community{};
    WormheadMapRules map{};
    std::optional<WormheadFogOfWarRule> fog_of_war{};
    std::optional<WormheadRisingWaterRule> rising_water{};

    friend bool operator==(const WormheadRules&, const WormheadRules&) = default;
};

// Whether a game has any WORMHEAD rule: a game without one plays as WA.exe's.
[[nodiscard]] constexpr bool any_rule(const WormheadRules& rules) {
    return rules.game_mode != WormheadGameMode::STANDARD || rules.turn_mode != WormheadTurnMode::SEQUENTIAL ||
           rules.turn_end != WormheadTurnEndPolicy::SETTLE || rules.ghost_worms || any_rule(rules.community) ||
           rules.map.spawn_zone.has_value() || rules.map.finish_zone.has_value() || rules.fog_of_war.has_value() ||
           rules.rising_water.has_value();
}

}  // namespace wh::sim
