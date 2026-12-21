// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sim::WormheadRules: whether a game has any WORMHEAD rule, the gate that
// keeps a WA match on WA's path.
#include <wh/sim/state/wormhead_rules.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::sim;

namespace {

constexpr WormheadMapRegion SPAWN{.left = 10, .top = 20, .right = 30, .bottom = 40};
constexpr WormheadMapRegion FINISH{.left = 100, .top = 200, .right = 300, .bottom = 400};
constexpr WormheadFogOfWarRule FOG{.radius = 320, .cell_size = 4, .line_of_sight = false};
constexpr WormheadRisingWaterRule WATER{.first_turn = 8, .interval = 2, .rise_pixels = 12};

}  // namespace

TEST_CASE("whether a sim WORMHEAD game has any rule", "[wormhead rules]") {
    CHECK_FALSE(any_rule(WormheadRules{}));
    CHECK_FALSE(any_rule(WormheadCommunityRules{}));
    CHECK(any_rule(WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::HEALTH}));
    CHECK(any_rule(WormheadCommunityRules{.require_attack_from_rope = true}));
    CHECK(any_rule(WormheadCommunityRules{.attack_target = WormheadAttackTargetRule::NOT_LAST}));
    CHECK(any_rule(WormheadRules{.game_mode = WormheadGameMode::RACE}));
    CHECK(any_rule(WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS}));
    CHECK(any_rule(WormheadRules{.turn_end = WormheadTurnEndPolicy::IMMEDIATE}));
    CHECK(any_rule(WormheadRules{.ghost_worms = true}));
    CHECK(any_rule(
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::ANY}}));
    CHECK(any_rule(WormheadRules{.community = WormheadCommunityRules{.require_attack_from_rope = true}}));
    CHECK(any_rule(
        WormheadRules{.community = WormheadCommunityRules{.attack_target = WormheadAttackTargetRule::LEADER}}));
    CHECK(any_rule(WormheadRules{.map = WormheadMapRules{.spawn_zone = SPAWN}}));
    CHECK(any_rule(WormheadRules{.map = WormheadMapRules{.finish_zone = FINISH}}));
    CHECK(any_rule(WormheadRules{.fog_of_war = FOG}));
    CHECK(any_rule(WormheadRules{.rising_water = WATER}));
    // The rule structs compare by value, as the checksum's gate reads them.
    CHECK(WormheadRules{.ghost_worms = true} == WormheadRules{.ghost_worms = true});
    CHECK_FALSE(WormheadRules{.ghost_worms = true} == WormheadRules{});
}

TEST_CASE("the sim's WORMHEAD rule parts compare by every field", "[wormhead rules]") {
    CHECK(SPAWN == SPAWN);
    CHECK_FALSE(SPAWN == FINISH);
    CHECK(WormheadCommunityRules{} == WormheadCommunityRules{});
    CHECK_FALSE(WormheadCommunityRules{.require_attack_from_rope = true} == WormheadCommunityRules{});
    CHECK(WormheadMapRules{.spawn_zone = SPAWN} == WormheadMapRules{.spawn_zone = SPAWN});
    CHECK_FALSE(WormheadMapRules{.spawn_zone = SPAWN} == WormheadMapRules{});
    CHECK(FOG == FOG);
    CHECK_FALSE(FOG == WormheadFogOfWarRule{});
    CHECK(WATER == WATER);
    CHECK_FALSE(WATER == WormheadRisingWaterRule{});

    const WormheadRules full{.game_mode = WormheadGameMode::RACE,
                             .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                             .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                             .ghost_worms = true,
                             .community = {.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                                           .require_attack_from_rope = true,
                                           .attack_target = WormheadAttackTargetRule::NOT_LAST},
                             .map = {.spawn_zone = SPAWN, .finish_zone = FINISH},
                             .fog_of_war = FOG,
                             .rising_water = WATER};
    CHECK(full == WormheadRules{full});
    CHECK_FALSE(full == WormheadRules{});
}
