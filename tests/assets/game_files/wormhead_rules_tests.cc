// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wormhead_rules: the block a host carries its game's WORMHEAD
// rules in, written and read back, and the blocks a reader refuses.
#include <wh/assets/game_files/wormhead_rules.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <expected>
#include <initializer_list>
#include <vector>

namespace assets = wh::assets;
using assets::RulesProblem;
using assets::WormheadAttackTargetRule;
using assets::WormheadCommunityRules;
using assets::WormheadCrateBeforeAttack;
using assets::WormheadFogOfWarRule;
using assets::WormheadGameMode;
using assets::WormheadMapRegion;
using assets::WormheadMapRules;
using assets::WormheadRisingWaterRule;
using assets::WormheadRules;
using assets::WormheadTurnEndPolicy;
using assets::WormheadTurnMode;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr WormheadFogOfWarRule FOG{.radius = 960, .cell_size = 8, .line_of_sight = true};
constexpr WormheadMapRegion SPAWN{.left = 10, .top = 20, .right = 30, .bottom = 40};
constexpr WormheadMapRegion FINISH{.left = 100, .top = 200, .right = 300, .bottom = 400};
constexpr WormheadRisingWaterRule WATER{.first_turn = 8, .interval = 2, .rise_pixels = 25};

Bytes bytes_of(std::initializer_list<std::int32_t> values) {
    Bytes bytes;
    for (const std::int32_t value : values) {
        const auto bits = static_cast<std::uint32_t>(value);
        for (std::size_t at = 0; at < 4; ++at) {
            bytes.push_back(static_cast<std::uint8_t>(bits >> (at * 8)));
        }
    }

    return bytes;
}

Bytes map_payload(std::uint8_t flags, std::initializer_list<WormheadMapRegion> zones) {
    Bytes bytes{flags};
    for (const WormheadMapRegion& zone : zones) {
        const Bytes region = bytes_of({zone.left, zone.top, zone.right, zone.bottom});
        bytes.insert(bytes.end(), region.begin(), region.end());
    }

    return bytes;
}

Bytes fog_payload(std::int32_t radius, std::int32_t cell_size, std::uint8_t line_of_sight) {
    Bytes bytes = bytes_of({radius, cell_size});
    bytes.push_back(line_of_sight);
    return bytes;
}

void append_record(Bytes& block, std::uint8_t kind, const Bytes& bytes) {
    block.push_back(kind);
    block.push_back(static_cast<std::uint8_t>(bytes.size()));
    block.insert(block.end(), bytes.begin(), bytes.end());
}

// A block of one record, after the version.
Bytes block_of(std::uint8_t kind, const Bytes& bytes) {
    Bytes block{assets::WORMHEAD_RULES_VERSION};
    append_record(block, kind, bytes);
    return block;
}

}  // namespace

TEST_CASE("a game's WORMHEAD rules go through their block and back", "[assets][wormhead_rules]") {
    const WormheadRules rules = GENERATE(
        WormheadRules{}, WormheadRules{.game_mode = WormheadGameMode::RACE},
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS},
        WormheadRules{.turn_end = WormheadTurnEndPolicy::IMMEDIATE}, WormheadRules{.ghost_worms = true},
        WormheadRules{.game_mode = WormheadGameMode::RACE,
                      .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                      .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                      .ghost_worms = true},
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::ANY,
                                                          .require_attack_from_rope = true,
                                                          .attack_target = WormheadAttackTargetRule::LEADER}},
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                                                          .require_attack_from_rope = true}},
        WormheadRules{.community = WormheadCommunityRules{.attack_target = WormheadAttackTargetRule::NOT_LAST}},
        WormheadRules{.map = WormheadMapRules{.spawn_zone = SPAWN}},
        WormheadRules{.map = WormheadMapRules{.finish_zone = FINISH}},
        WormheadRules{.map = WormheadMapRules{.spawn_zone = SPAWN, .finish_zone = FINISH}},
        WormheadRules{
            .map = WormheadMapRules{.spawn_zone = WormheadMapRegion{.left = 0, .top = 0, .right = 1, .bottom = 1}}},
        WormheadRules{.fog_of_war = FOG},
        WormheadRules{.fog_of_war = WormheadFogOfWarRule{.radius = 1, .cell_size = 1, .line_of_sight = false}},
        WormheadRules{.rising_water = WATER},
        WormheadRules{.rising_water = WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 1}},
        WormheadRules{.game_mode = WormheadGameMode::STANDARD,
                      .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                      .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                      .ghost_worms = true,
                      .community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::ANY,
                                                          .require_attack_from_rope = true,
                                                          .attack_target = WormheadAttackTargetRule::LEADER},
                      .map = WormheadMapRules{.spawn_zone = SPAWN, .finish_zone = FINISH},
                      .fog_of_war = FOG,
                      .rising_water = WATER});

    const auto written = assets::write_wormhead_rules(rules);
    REQUIRE(written.has_value());
    const auto read = assets::read_wormhead_rules(*written);
    REQUIRE(read.has_value());
    CHECK(*read == rules);
}

TEST_CASE("the block's bytes", "[assets][wormhead_rules]") {
    CHECK(assets::write_wormhead_rules({}) == Bytes{1});
    CHECK(assets::write_wormhead_rules({.game_mode = WormheadGameMode::RACE}) == Bytes{1, 1, 4, 1, 0, 1, 0});
    CHECK(assets::write_wormhead_rules({.game_mode = WormheadGameMode::STANDARD,
                                        .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                                        .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                                        .ghost_worms = true}) == Bytes{1, 1, 4, 0, 1, 0, 1});
    CHECK(assets::write_wormhead_rules({.ghost_worms = true}) == Bytes{1, 1, 4, 0, 0, 1, 1});
    CHECK(assets::write_wormhead_rules({.map = WormheadMapRules{.spawn_zone = SPAWN}}) ==
          Bytes{1, 2, 17, 1, 10, 0, 0, 0, 20, 0, 0, 0, 30, 0, 0, 0, 40, 0, 0, 0});
    CHECK(assets::write_wormhead_rules({.map = WormheadMapRules{.finish_zone = FINISH}}) ==
          Bytes{1, 2, 17, 2, 100, 0, 0, 0, 200, 0, 0, 0, 0x2C, 1, 0, 0, 0x90, 1, 0, 0});
    CHECK(assets::write_wormhead_rules(
              {.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::ANY,
                                                   .require_attack_from_rope = true,
                                                   .attack_target = WormheadAttackTargetRule::LEADER}}) ==
          Bytes{1, 3, 3, 1, 1, 1});
    CHECK(assets::write_wormhead_rules({.fog_of_war = FOG}) == Bytes{1, 4, 9, 0xC0, 0x03, 0, 0, 8, 0, 0, 0, 1});
    CHECK(assets::write_wormhead_rules({.rising_water = WATER}) ==
          Bytes{1, 5, 12, 8, 0, 0, 0, 2, 0, 0, 0, 25, 0, 0, 0});

    // The records go in the game options, map, community, fog, water order.
    Bytes all{assets::WORMHEAD_RULES_VERSION};
    append_record(all, 1, {0, 1, 0, 1});
    append_record(all, 2, map_payload(3, {SPAWN, FINISH}));
    append_record(all, 3, {3, 1, 2});
    append_record(all, 4, fog_payload(1, 2, 0));
    append_record(all, 5, bytes_of({0, 1, 1}));
    CHECK(assets::write_wormhead_rules(
              {.game_mode = WormheadGameMode::STANDARD,
               .turn_mode = WormheadTurnMode::SIMULTANEOUS,
               .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
               .ghost_worms = true,
               .community = WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                                                   .require_attack_from_rope = true,
                                                   .attack_target = WormheadAttackTargetRule::NOT_LAST},
               .map = WormheadMapRules{.spawn_zone = SPAWN, .finish_zone = FINISH},
               .fog_of_war = WormheadFogOfWarRule{.radius = 1, .cell_size = 2, .line_of_sight = false},
               .rising_water = WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 1}}) == all);

    // The records in any order; records holding only the defaults are no
    // rules.
    Bytes order{assets::WORMHEAD_RULES_VERSION};
    append_record(order, 5, bytes_of({8, 2, 25}));
    append_record(order, 3, {0, 0, 0});
    append_record(order, 2, {0});
    append_record(order, 1, {0, 0, 1, 0});
    append_record(order, 4, fog_payload(960, 8, 1));
    const auto read = assets::read_wormhead_rules(order);
    REQUIRE(read.has_value());
    CHECK(*read == WormheadRules{.fog_of_war = FOG, .rising_water = WATER});
}

TEST_CASE("whether a game has any WORMHEAD rule", "[assets][wormhead_rules]") {
    CHECK_FALSE(assets::any_rule(WormheadRules{}));
    CHECK_FALSE(assets::any_rule(WormheadCommunityRules{}));
    CHECK(assets::any_rule(WormheadCommunityRules{.crate_before_attack = WormheadCrateBeforeAttack::HEALTH}));
    CHECK(assets::any_rule(WormheadCommunityRules{.require_attack_from_rope = true}));
    CHECK(assets::any_rule(WormheadCommunityRules{.attack_target = WormheadAttackTargetRule::NOT_LAST}));
    CHECK(assets::any_rule(WormheadRules{.game_mode = WormheadGameMode::RACE}));
    CHECK(assets::any_rule(WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS}));
    CHECK(assets::any_rule(WormheadRules{.turn_end = WormheadTurnEndPolicy::IMMEDIATE}));
    CHECK(assets::any_rule(WormheadRules{.ghost_worms = true}));
    CHECK(assets::any_rule(WormheadRules{.community = WormheadCommunityRules{.require_attack_from_rope = true}}));
    CHECK(assets::any_rule(WormheadRules{.map = WormheadMapRules{.spawn_zone = SPAWN}}));
    CHECK(assets::any_rule(WormheadRules{.map = WormheadMapRules{.finish_zone = FINISH}}));
    CHECK(assets::any_rule(WormheadRules{.fog_of_war = FOG}));
    CHECK(assets::any_rule(WormheadRules{.rising_water = WATER}));
}

TEST_CASE("the blocks a reader refuses", "[assets][wormhead_rules]") {
    struct Case {
        Bytes block;
        RulesProblem problem;
    };

    const auto [block, problem] = GENERATE(values<Case>({
        {{}, RulesProblem::EMPTY},
        {{2}, RulesProblem::OTHER_VERSION},
        {{1, 6, 0}, RulesProblem::UNKNOWN_RULE},
        {{1, 0, 0}, RulesProblem::UNKNOWN_RULE},
        {{1, 1}, RulesProblem::CUT_SHORT},
        {{1, 1, 4, 0, 0}, RulesProblem::CUT_SHORT},
        {block_of(1, {0, 0, 1}), RulesProblem::WRONG_LENGTH},
        {block_of(1, {0, 0, 1, 0, 2}), RulesProblem::WRONG_LENGTH},
        {block_of(2, {}), RulesProblem::WRONG_LENGTH},
        {block_of(2, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}), RulesProblem::WRONG_LENGTH},
        {block_of(2, {1}), RulesProblem::WRONG_LENGTH},
        {block_of(2, {2}), RulesProblem::WRONG_LENGTH},
        {block_of(2, map_payload(3, {SPAWN})), RulesProblem::WRONG_LENGTH},
        {block_of(3, {0, 0}), RulesProblem::WRONG_LENGTH},
        {block_of(4, bytes_of({960, 8})), RulesProblem::WRONG_LENGTH},
        {block_of(5, bytes_of({8, 2})), RulesProblem::WRONG_LENGTH},
        {block_of(1, {2, 0, 1, 0}), RulesProblem::OUT_OF_RANGE},
        {block_of(1, {0, 2, 1, 0}), RulesProblem::OUT_OF_RANGE},
        {block_of(1, {0, 0, 2, 0}), RulesProblem::OUT_OF_RANGE},
        {block_of(1, {0, 0, 1, 2}), RulesProblem::OUT_OF_RANGE},
        {block_of(2, {4}), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{-1, 0, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{0, -1, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{10, 0, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{11, 0, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{0, 10, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(1, {{0, 11, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(2, {{0, 0, -1, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(2, map_payload(3, {SPAWN, {-1, 0, 10, 10}})), RulesProblem::OUT_OF_RANGE},
        {block_of(3, {4, 0, 0}), RulesProblem::OUT_OF_RANGE},
        {block_of(3, {0, 2, 0}), RulesProblem::OUT_OF_RANGE},
        {block_of(3, {0, 0, 3}), RulesProblem::OUT_OF_RANGE},
        {block_of(4, fog_payload(-1, 8, 1)), RulesProblem::OUT_OF_RANGE},
        {block_of(4, fog_payload(0, 8, 1)), RulesProblem::OUT_OF_RANGE},
        {block_of(4, fog_payload(960, 0, 1)), RulesProblem::OUT_OF_RANGE},
        {block_of(4, fog_payload(960, -1, 1)), RulesProblem::OUT_OF_RANGE},
        {block_of(4, fog_payload(960, 8, 2)), RulesProblem::OUT_OF_RANGE},
        {block_of(5, bytes_of({-1, 2, 25})), RulesProblem::OUT_OF_RANGE},
        {block_of(5, bytes_of({8, 0, 25})), RulesProblem::OUT_OF_RANGE},
        {block_of(5, bytes_of({8, 2, 0})), RulesProblem::OUT_OF_RANGE},
        {block_of(5, bytes_of({8, -1, 25})), RulesProblem::OUT_OF_RANGE},
        {block_of(5, bytes_of({8, 2, -1})), RulesProblem::OUT_OF_RANGE},
    }));

    CHECK(assets::read_wormhead_rules(block) == std::unexpected(problem));
}

TEST_CASE("the writer refuses the values the reader refuses", "[assets][wormhead_rules]") {
    struct Case {
        WormheadRules rules;
        RulesProblem problem;
    };

    const auto [rules, problem] = GENERATE(values<Case>({
        {.rules = {.game_mode = static_cast<WormheadGameMode>(2)}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.turn_mode = static_cast<WormheadTurnMode>(2)}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.turn_end = static_cast<WormheadTurnEndPolicy>(2)}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.community =
                       WormheadCommunityRules{.crate_before_attack = static_cast<WormheadCrateBeforeAttack>(4)}},
         .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.community = WormheadCommunityRules{.attack_target = static_cast<WormheadAttackTargetRule>(3)}},
         .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.map = WormheadMapRules{.spawn_zone = WormheadMapRegion{.left = -1, .right = 1, .bottom = 1}}},
         .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.map = WormheadMapRules{.finish_zone =
                                               WormheadMapRegion{.left = 1, .top = 0, .right = 1, .bottom = 1}}},
         .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.fog_of_war = WormheadFogOfWarRule{.radius = 0}}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.fog_of_war = WormheadFogOfWarRule{.cell_size = 0}}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.rising_water = WormheadRisingWaterRule{.first_turn = -1}}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.rising_water = WormheadRisingWaterRule{.interval = 0}}, .problem = RulesProblem::OUT_OF_RANGE},
        {.rules = {.rising_water = WormheadRisingWaterRule{.rise_pixels = 0}}, .problem = RulesProblem::OUT_OF_RANGE},
    }));

    CHECK(assets::write_wormhead_rules(rules) == std::unexpected(problem));
}

TEST_CASE("a rule's second record refuses the block", "[assets][wormhead_rules]") {
    const Bytes record =
        GENERATE(Bytes{1, 4, 0, 0, 1, 0}, Bytes{2, 1, 0}, Bytes{3, 3, 0, 0, 0},
                 Bytes{4, 9, 0xC0, 0x03, 0, 0, 8, 0, 0, 0, 1}, Bytes{5, 12, 8, 0, 0, 0, 2, 0, 0, 0, 25, 0, 0, 0});
    Bytes block{assets::WORMHEAD_RULES_VERSION};
    block.insert(block.end(), record.begin(), record.end());
    REQUIRE(assets::read_wormhead_rules(block).has_value());
    block.insert(block.end(), record.begin(), record.end());
    CHECK(assets::read_wormhead_rules(block) == std::unexpected(RulesProblem::TWICE));
}
