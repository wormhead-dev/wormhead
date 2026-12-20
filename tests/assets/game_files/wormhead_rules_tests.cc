// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wormhead_rules: the block a host carries its game's WORMHEAD
// rules in, written and read back, and the blocks a reader refuses.
#include <wh/assets/game_files/wormhead_rules.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <expected>
#include <ranges>
#include <vector>

namespace assets = wh::assets;
using assets::RulesProblem;
using assets::WormheadCommunityRules;
using assets::WormheadCrateRule;
using assets::WormheadFinishZone;
using assets::WormheadFogRule;
using assets::WormheadLandSize;
using assets::WormheadRealtimeMode;
using assets::WormheadRealtimeRule;
using assets::WormheadRules;
using assets::WormheadTargetRule;
using assets::WormheadZoneRule;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr WormheadFogRule FOG{.radius = 960, .cell = 8, .line_of_sight = true};
constexpr WormheadFinishZone FINISH{.left = 10, .top = 20, .right = -30, .bottom = 40};
constexpr WormheadZoneRule ZONE{
    .first_turn = 8, .every = 2, .steps = 4, .final_percent = 30, .water_turn = 0, .water_pixels = 25};
constexpr WormheadLandSize LAND{.width = 2880, .height = 1040};

// A block of one record, after the version.
Bytes block_of(std::uint8_t kind, const Bytes& bytes) {
    Bytes block{assets::WORMHEAD_RULES_VERSION, kind, static_cast<std::uint8_t>(bytes.size())};
    block.insert(block.end(), bytes.begin(), bytes.end());
    return block;
}

}  // namespace

TEST_CASE("a game's WORMHEAD rules go through their block and back", "[assets][wormhead_rules]") {
    const WormheadRules rules = GENERATE(
        WormheadRules{}, WormheadRules{.fog = FOG},
        WormheadRules{.fog = WormheadFogRule{.radius = -1, .cell = 1000, .line_of_sight = false}},
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateRule::ANY,
                                                          .attack_from_rope = true,
                                                          .target = WormheadTargetRule::LEADER}},
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateRule::HEALTH,
                                                          .attack_from_rope = true}},
        WormheadRules{.community = WormheadCommunityRules{.target = WormheadTargetRule::NOT_LAST}},
        WormheadRules{.realtime = WormheadRealtimeRule{}},
        WormheadRules{.realtime = WormheadRealtimeRule{.finish = FINISH}},
        WormheadRules{.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::HIDDEN_MOVE, .finish = {}}},
        WormheadRules{.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::MOVE_AIM_FIRE, .finish = {}}},
        WormheadRules{.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::MOVE_AND_SHOOT, .finish = {}}},
        WormheadRules{.zone = WormheadZoneRule{}}, WormheadRules{.zone = ZONE},
        WormheadRules{.zone = WormheadZoneRule{.first_turn = -5,
                                               .every = 1000,
                                               .steps = 0,
                                               .final_percent = 400,
                                               .water_turn = -1,
                                               .water_pixels = 1 << 20}},
        WormheadRules{.fog = FOG,
                      .community = WormheadCommunityRules{.crate_before_attack = WormheadCrateRule::ANY,
                                                          .attack_from_rope = true,
                                                          .target = WormheadTargetRule::LEADER},
                      .realtime = WormheadRealtimeRule{.finish = FINISH}},
        WormheadRules{.land = LAND}, WormheadRules{.land = WormheadLandSize{}},
        WormheadRules{.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateRule::HEALTH,
                                                          .attack_from_rope = true},
                      .realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::MOVE_AND_SHOOT, .finish = {}},
                      .zone = ZONE},
        WormheadRules{.fog = FOG, .zone = ZONE, .land = LAND});

    const auto written = assets::write_wormhead_rules(rules);
    REQUIRE(written.has_value());
    CHECK(assets::read_wormhead_rules(*written).value() == rules);
}

TEST_CASE("the block's bytes", "[assets][wormhead_rules]") {
    CHECK(assets::write_wormhead_rules({}) == Bytes{1});
    CHECK(assets::write_wormhead_rules({.fog = FOG}) == Bytes{1, 1, 9, 0xC0, 0x03, 0, 0, 8, 0, 0, 0, 1});
    CHECK(assets::write_wormhead_rules(
              {.community = WormheadCommunityRules{.crate_before_attack = WormheadCrateRule::ANY,
                                                   .attack_from_rope = true,
                                                   .target = WormheadTargetRule::LEADER}}) == Bytes{1, 2, 3, 1, 1, 1});
    CHECK(assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{}}) == Bytes{1, 3, 1, 0});
    CHECK(assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::HIDDEN_MOVE,
                                                                         .finish = {}}}) == Bytes{1, 3, 1, 1});
    CHECK(assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::MOVE_AIM_FIRE,
                                                                         .finish = {}}}) == Bytes{1, 3, 1, 2});
    CHECK(assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{.mode = WormheadRealtimeMode::MOVE_AND_SHOOT,
                                                                         .finish = {}}}) == Bytes{1, 3, 1, 3});
    CHECK(assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{.finish = FINISH}}) ==
          Bytes{1, 3, 17, 0, 10, 0, 0, 0, 20, 0, 0, 0, 0xE2, 0xFF, 0xFF, 0xFF, 40, 0, 0, 0});
    CHECK(assets::write_wormhead_rules({.zone = ZONE}) ==
          Bytes{1, 4, 24, 8, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 30, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0});
    CHECK(assets::write_wormhead_rules({.land = LAND}) == Bytes{1, 5, 4, 0x40, 0x0B, 0x10, 0x04});

    // The records in any order; a community record with every rule off is
    // no rules.
    Bytes order = block_of(3, {0});
    const Bytes fog = assets::write_wormhead_rules({.fog = FOG}).value();
    order.insert(order.end(), fog.begin() + 1, fog.end());
    order.insert(order.end(), {2, 3, 0, 0, 0});
    CHECK(assets::read_wormhead_rules(order).value() == WormheadRules{.fog = FOG, .realtime = WormheadRealtimeRule{}});
}

TEST_CASE("whether a game has any WORMHEAD rule", "[assets][wormhead_rules]") {
    CHECK_FALSE(assets::any_rule(WormheadRules{}));
    CHECK(assets::any_rule(WormheadRules{.fog = FOG}));
    CHECK(assets::any_rule(WormheadRules{.community = WormheadCommunityRules{.attack_from_rope = true}}));
    CHECK(assets::any_rule(WormheadRules{.community = WormheadCommunityRules{.target = WormheadTargetRule::NOT_LAST}}));
    CHECK(assets::any_rule(WormheadRules{.realtime = WormheadRealtimeRule{}}));
    CHECK(assets::any_rule(WormheadRules{.zone = WormheadZoneRule{}}));
    CHECK(assets::any_rule(WormheadRules{.land = LAND}));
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
        {{1, 2, 3, 1, 1}, RulesProblem::CUT_SHORT},
        {{1, 1, 8, 0, 0, 0, 0, 0, 0, 0, 0}, RulesProblem::WRONG_LENGTH},
        {{1, 2, 2, 1, 1}, RulesProblem::WRONG_LENGTH},
        {{1, 3, 2, 0, 0}, RulesProblem::WRONG_LENGTH},
        {{1, 4, 0}, RulesProblem::WRONG_LENGTH},
        {{1, 4, 4, 1, 0, 0, 0}, RulesProblem::WRONG_LENGTH},
        {{1, 5, 0}, RulesProblem::WRONG_LENGTH},
        {{1, 5, 2, 0x80, 0x07}, RulesProblem::WRONG_LENGTH},
        {{1, 1, 9, 0, 0, 0, 0, 0, 0, 0, 0, 2}, RulesProblem::OUT_OF_RANGE},
        {{1, 2, 3, 4, 0, 0}, RulesProblem::OUT_OF_RANGE},
        {{1, 2, 3, 0, 2, 0}, RulesProblem::OUT_OF_RANGE},
        {{1, 2, 3, 0, 0, 3}, RulesProblem::OUT_OF_RANGE},
        {{1, 3, 1, 4}, RulesProblem::OUT_OF_RANGE},
        {{1, 5, 4, 0x41, 0x0B, 0x10, 0x04}, RulesProblem::OUT_OF_RANGE},
        {{1, 5, 4, 0x40, 0x0B, 0x00, 0x01}, RulesProblem::OUT_OF_RANGE},
    }));

    CHECK(assets::read_wormhead_rules(block).error() == problem);
}

TEST_CASE("the reader and writer agree on the bounds and grid of a land size", "[assets][wormhead_rules]") {
    struct Case {
        WormheadLandSize land;
        bool allowed;
    };

    const auto [land, allowed] = GENERATE(values<Case>({
        {{.width = 1280, .height = 480}, true},
        {{.width = 5760, .height = 2088}, true},
        {{.width = 1272, .height = 480}, false},
        {{.width = 5768, .height = 480}, false},
        {{.width = 1280, .height = 472}, false},
        {{.width = 1280, .height = 2096}, false},
        {{.width = 1284, .height = 480}, false},
        {{.width = 1280, .height = 484}, false},
    }));

    CAPTURE(land.width, land.height);
    const Bytes bytes =
        block_of(5, {static_cast<std::uint8_t>(land.width), static_cast<std::uint8_t>(land.width >> 8),
                     static_cast<std::uint8_t>(land.height), static_cast<std::uint8_t>(land.height >> 8)});
    const auto read = assets::read_wormhead_rules(bytes);
    const auto written = assets::write_wormhead_rules({.land = land});
    if (allowed) {
        CHECK(read == WormheadRules{.land = land});
        CHECK(written == bytes);
    } else {
        CHECK(read == std::unexpected(RulesProblem::OUT_OF_RANGE));
        CHECK(written == std::unexpected(RulesProblem::OUT_OF_RANGE));
    }
}

TEST_CASE("the writer refuses a rules enum the reader would refuse", "[assets][wormhead_rules]") {
    const auto mode = static_cast<WormheadRealtimeMode>(4);
    const auto written = assets::write_wormhead_rules({.realtime = WormheadRealtimeRule{.mode = mode}});
    CHECK(written == std::unexpected(RulesProblem::OUT_OF_RANGE));
}

TEST_CASE("a rule's second record refuses the block", "[assets][wormhead_rules]") {
    const Bytes record =
        GENERATE(Bytes{1, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0}, Bytes{2, 3, 1, 0, 0}, Bytes{3, 1, 0},
                 assets::write_wormhead_rules({.zone = ZONE}).value() | std::views::drop(1) | std::ranges::to<Bytes>(),
                 Bytes{5, 4, 0x00, 0x05, 0xE0, 0x01});
    Bytes block{assets::WORMHEAD_RULES_VERSION};
    block.insert(block.end(), record.begin(), record.end());
    REQUIRE(assets::read_wormhead_rules(block).has_value());
    block.insert(block.end(), record.begin(), record.end());
    CHECK(assets::read_wormhead_rules(block).error() == RulesProblem::TWICE);
}
