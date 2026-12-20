// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wormhead_rules -- the WORMHEAD rules a game plays with, as its
// host carries them to the players who join it: the fog, the community rules,
// the realtime rule, the zone and the generated land's size. WORMHEAD's own:
// no WA.exe writes or reads them (docs/roadmap/wormhead-rules.md).
//
// The block is its version, then a record for each rule the game has, in any
// order: the record's kind, the length of its bytes, and its bytes, the
// numbers little-endian:
//
//     FOG        1, 9 bytes: the radius and the cell (int32 each), line of
//                sight (0 or 1)
//     COMMUNITY  2, 3 bytes: the crate rule (0-3), attack from rope (0 or 1),
//                the target rule (0-2), as their enums count
//     REALTIME   3, 1 or 17 bytes: the mode (0 the race, 1 the hidden move,
//                2 the move, aim and fire, 3 the move and shoot), then the
//                finish's left, top, right and bottom (int32 each) when it
//                has one
//     ZONE       4, 24 bytes: the first turn, every, the steps, the final
//                percentage, the water's turn and its pixels (int32 each)
//     LAND       5, 4 bytes: reserved width and height for generated land
//                (uint16 each); the current generator uses 1920 × 696
//
// The codec checks the version, record kinds, uniqueness, lengths, enum and
// flag ranges, and the land size's range and alignment. A readable block is
// not necessarily playable: match setup checks which rules it can apply and
// whether their settings make sense together.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::assets {

// The block's version this build writes and reads.
inline constexpr std::uint8_t WORMHEAD_RULES_VERSION = 1;

// The fog rule's options.
struct WormheadFogRule {
    // How far a worm sees, in pixels, and the cell size, in pixels.
    std::int32_t radius = 960;
    std::int32_t cell = 8;
    // Whether the land blocks the sight.
    bool line_of_sight = true;

    friend bool operator==(const WormheadFogRule&, const WormheadFogRule&) = default;
};

enum class WormheadCrateRule : std::uint8_t {
    OFF,
    ANY,     // any crate
    WEAPON,  // a weapon crate; a utility crate and a donor card count
    HEALTH,  // a health crate
};

enum class WormheadTargetRule : std::uint8_t {
    OFF,
    LEADER,    // kill the leader (KTL)
    NOT_LAST,  // attack the best, not the last (ABL)
};

// The community rules.
struct WormheadCommunityRules {
    WormheadCrateRule crate_before_attack = WormheadCrateRule::OFF;
    bool attack_from_rope = false;
    WormheadTargetRule target = WormheadTargetRule::OFF;

    friend bool operator==(const WormheadCommunityRules&, const WormheadCommunityRules&) = default;
};

// Whether the community rules block has any rule on.
[[nodiscard]] constexpr bool any_rule(const WormheadCommunityRules& rules) {
    return rules.crate_before_attack != WormheadCrateRule::OFF || rules.attack_from_rope ||
           rules.target != WormheadTargetRule::OFF;
}

enum class WormheadRealtimeMode : std::uint8_t {
    RACE,           // every team moves at once, with no clock and no turn's end
    HIDDEN_MOVE,    // every team moves at once, apart, until the turn's time runs out
    MOVE_AIM_FIRE,  // the hidden move, a look, a hidden aim, and every held shot fired at once
    MOVE_AND_SHOOT, // the hidden move with the weapons, every team's shots reaching the others
};

// A race's finish: a rectangle of the map, in pixels, its left and top
// inside, its right and bottom outside.
struct WormheadFinishZone {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend bool operator==(const WormheadFinishZone&, const WormheadFinishZone&) = default;
};

// The realtime rule's options.
struct WormheadRealtimeRule {
    WormheadRealtimeMode mode = WormheadRealtimeMode::RACE;
    std::optional<WormheadFinishZone> finish{};

    friend bool operator==(const WormheadRealtimeRule&, const WormheadRealtimeRule&) = default;
};

// The zone rule's options.
struct WormheadZoneRule {
    // The turns played before the zone first closes, and between its steps
    // after.
    std::int32_t first_turn = 10;
    std::int32_t every = 3;
    // How many steps it closes in, and the final zone's width, a percentage
    // of the clip's.
    std::int32_t steps = 5;
    std::int32_t final_percent = 25;
    // The turn from which the water rises after every turn, and by how many
    // pixels.
    std::int32_t water_turn = 16;
    std::int32_t water_pixels = 20;

    friend bool operator==(const WormheadZoneRule&, const WormheadZoneRule&) = default;
};

// The size a generated map's land is built at.
struct WormheadLandSize {
    std::uint16_t width = 1920;
    std::uint16_t height = 696;

    friend bool operator==(const WormheadLandSize&, const WormheadLandSize&) = default;
};

// The rules, none for a game WA.exe could play.
struct WormheadRules {
    std::optional<WormheadFogRule> fog{};
    WormheadCommunityRules community{};
    std::optional<WormheadRealtimeRule> realtime{};
    std::optional<WormheadZoneRule> zone{};
    std::optional<WormheadLandSize> land{};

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
    OUT_OF_RANGE,   // an enum, a flag or the land's size out of its range
};

// The block of `rules`: its version and a record for each rule on, the fog,
// the community rules, the realtime rule, the zone and the land's size in
// that order. A value the reader would refuse gives the same problem.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RulesProblem> write_wormhead_rules(const WormheadRules& rules);

// The rules a block gives.
[[nodiscard]] std::expected<WormheadRules, RulesProblem> read_wormhead_rules(std::span<const std::uint8_t> block);

}  // namespace wh::assets
