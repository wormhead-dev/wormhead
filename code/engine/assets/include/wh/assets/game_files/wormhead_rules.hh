// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wormhead_rules -- the WORMHEAD rules a game plays with, as its
// host carries them to the players who join it: the game and turn modes, the
// turn end, ghost worms, the map's spawn and finish zones, the community
// rules, fog of war and the rising water. WORMHEAD's own: no WA.exe writes or
// reads them (docs/roadmap/wormhead-rules.md).
//
// The block is its version, then a record for each rule the game has, in any
// order: the record's kind, the length of its bytes, and its bytes, the
// numbers little-endian:
//
//     GAME        1, 4 bytes: the game mode (0 standard, 1 race, 2 battle
//                 royale), the turn mode (0 sequential, 1 simultaneous), the
//                 turn end (0 immediate, 1 settle), ghost worms (0 or 1)
//     MAP         2, 1, 17 or 33 bytes: flags with bit 0 for a spawn zone and
//                 bit 1 for a finish zone, the other bits zero, then the
//                 left, top, right and bottom (int32 each) of each zone
//                 present, spawn before finish; the length must fit the flags
//     COMMUNITY   3, 3 bytes: the crate before attack rule (0-3), require an
//                 attack from the rope (0 or 1), the attack target rule (0-2)
//     FOG         4, 9 bytes: the radius and the cell size (int32 each),
//                 line of sight (0 or 1)
//     WATER       5, 12 bytes: the first turn, the interval and the rise in
//                 pixels (int32 each)
//
// The codec checks the version, record kinds, uniqueness, lengths, enum and
// flag ranges, the fog and water ranges, and each map zone's non-negative
// coordinates and order. A readable block is not necessarily playable: match
// setup checks which rules it can combine and apply, such as whether a race
// has a finish zone or whether simultaneous turns can use ghost worms.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::assets {

// The block's version this build writes and reads.
inline constexpr std::uint8_t WORMHEAD_RULES_VERSION = 1;

enum class WormheadGameMode : std::uint8_t {
    STANDARD,       // the original game's victory condition
    RACE,           // reach the finish zone first, with a leaderboard
    BATTLE_ROYALE,  // the last survivor or surviving alliance wins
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
    OFF,     // no crate-before-attack requirement
    ANY,     // any crate
    WEAPON,  // a weapon crate; a utility crate and a donor card count
    HEALTH,  // a health crate
};

enum class WormheadAttackTargetRule : std::uint8_t {
    OFF,       // no extra attack-target restriction
    LEADER,    // hurt the leading team (KTL)
    NOT_LAST,  // attack the best, not the last (ABL)
};

// The community rules.
struct WormheadCommunityRules {
    WormheadCrateBeforeAttack crate_before_attack = WormheadCrateBeforeAttack::OFF;
    bool require_attack_from_rope = false;
    WormheadAttackTargetRule attack_target = WormheadAttackTargetRule::OFF;

    friend bool operator==(const WormheadCommunityRules&, const WormheadCommunityRules&) = default;
};

// Whether the community rules block has any rule on.
[[nodiscard]] constexpr bool any_rule(const WormheadCommunityRules& rules) {
    return rules.crate_before_attack != WormheadCrateBeforeAttack::OFF || rules.require_attack_from_rope ||
           rules.attack_target != WormheadAttackTargetRule::OFF;
}

// A rectangle of the map, in pixels: its left and top are inside, its right
// and bottom outside.
struct WormheadMapRegion {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend bool operator==(const WormheadMapRegion&, const WormheadMapRegion&) = default;
};

// The map's optional spawn and finish zones. A race's setup requires a finish
// zone; a battle royale may use a spawn zone. The codec only requires each
// present rectangle to be non-negative and left < right, top < bottom.
struct WormheadMapRules {
    std::optional<WormheadMapRegion> spawn_zone{};
    std::optional<WormheadMapRegion> finish_zone{};

    friend bool operator==(const WormheadMapRules&, const WormheadMapRules&) = default;
};

// The fog of war's options.
struct WormheadFogOfWarRule {
    // How far a worm sees, and the cell size, in pixels; both are positive.
    std::int32_t radius = 960;
    std::int32_t cell_size = 8;
    // Whether the land blocks the sight.
    bool line_of_sight = true;

    friend bool operator==(const WormheadFogOfWarRule&, const WormheadFogOfWarRule&) = default;
};

// The rising water's schedule.
struct WormheadRisingWaterRule {
    // The number of completed turns before the water first rises, from 0; the
    // turns between later rises, at least 1; and the pixels each rise adds, at
    // least 1.
    std::int32_t first_turn = 16;
    std::int32_t interval = 1;
    std::int32_t rise_pixels = 20;

    friend bool operator==(const WormheadRisingWaterRule&, const WormheadRisingWaterRule&) = default;
};

// The rules, all defaults for a game WA.exe could play.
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

// Whether the game has any WORMHEAD rule: a game without one plays as
// WA.exe's, and its lobby carries no block.
[[nodiscard]] bool any_rule(const WormheadRules& rules);

enum class RulesProblem : std::uint8_t {
    EMPTY,          // no bytes at all
    OTHER_VERSION,  // a version this build does not read
    UNKNOWN_RULE,   // a kind of record this build does not know
    TWICE,          // a second record of a kind
    CUT_SHORT,      // a record past the block's end
    WRONG_LENGTH,   // a record whose length is not its kind's
    OUT_OF_RANGE,   // an enum, flag, value or zone out of its range
};

// The block of `rules`: its version and a record for each rule on, the game
// options, map zones, community rules, fog of war and rising water in that
// order. A value the reader would refuse gives the same problem.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RulesProblem> write_wormhead_rules(const WormheadRules& rules);

// The rules a block gives.
[[nodiscard]] std::expected<WormheadRules, RulesProblem> read_wormhead_rules(std::span<const std::uint8_t> block);

}  // namespace wh::assets
