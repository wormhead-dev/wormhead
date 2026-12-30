// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::wormhead_rules: the assets rules together with the
// simulation's, the combinations that cannot make a playable game, the
// build's gate that refuses a rule no match plays yet, and the request setup
// applying a rule state under WORMHEAD's logic version.
#include <wormhead_apply.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace assets = wh::assets;
namespace sim = wh::sim;
using wh::match_setup::asks_simultaneous_turns;
using wh::match_setup::parse_wormhead_rules;
using wh::match_setup::playable_wormhead_rules;
using wh::match_setup::plays_wormhead_rules;
using wh::match_setup::supported_wormhead_rules;
using wh::match_setup::unplayable_wormhead_rules;
using wh::match_setup::wormhead_rules_block;
using wh::match_setup::wormhead_rules_for_match;
using wh::match_setup::wormhead_rules_of;
using wh::sim::setup::SetupBlocker;

namespace {

constexpr assets::WormheadMapRegion ASSETS_SPAWN{.left = 10, .top = 20, .right = 30, .bottom = 40};
constexpr assets::WormheadMapRegion ASSETS_FINISH{.left = 100, .top = 200, .right = 300, .bottom = 400};
constexpr sim::WormheadMapRegion SPAWN{.left = 10, .top = 20, .right = 30, .bottom = 40};
constexpr sim::WormheadMapRegion FINISH{.left = 100, .top = 200, .right = 300, .bottom = 400};
constexpr assets::WormheadFogOfWarRule ASSETS_FOG{.radius = 320, .cell_size = 4, .line_of_sight = false};
constexpr assets::WormheadRisingWaterRule ASSETS_WATER{.first_turn = 8, .interval = 2, .rise_pixels = 12};

std::vector<std::uint8_t> block_of(const assets::WormheadRules& rules) {
    const auto written = assets::write_wormhead_rules(rules);
    REQUIRE(written.has_value());
    return *written;
}

}  // namespace

TEST_CASE("a WORMHEAD rules block converts to the simulation's rules", "[wormhead rules]") {
    const assets::WormheadRules all{.game_mode = assets::WormheadGameMode::RACE,
                                    .turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                    .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE,
                                    .ghost_worms = true,
                                    .community = {.crate_before_attack = assets::WormheadCrateBeforeAttack::HEALTH,
                                                  .require_attack_from_rope = true,
                                                  .attack_target = assets::WormheadAttackTargetRule::NOT_LAST},
                                    .map = {.spawn_zone = ASSETS_SPAWN, .finish_zone = ASSETS_FINISH},
                                    .fog_of_war = ASSETS_FOG,
                                    .rising_water = ASSETS_WATER};
    const sim::WormheadRules converted = wormhead_rules_of(all);
    CHECK(converted.game_mode == sim::WormheadGameMode::RACE);
    CHECK(converted.turn_mode == sim::WormheadTurnMode::SIMULTANEOUS);
    CHECK(converted.turn_end == sim::WormheadTurnEndPolicy::IMMEDIATE);
    CHECK(converted.ghost_worms);
    CHECK(converted.community.crate_before_attack == sim::WormheadCrateBeforeAttack::HEALTH);
    CHECK(converted.community.require_attack_from_rope);
    CHECK(converted.community.attack_target == sim::WormheadAttackTargetRule::NOT_LAST);
    CHECK(converted.map.spawn_zone == SPAWN);
    CHECK(converted.map.finish_zone == FINISH);
    CHECK(converted.fog_of_war == sim::WormheadFogOfWarRule{.radius = 320, .cell_size = 4, .line_of_sight = false});
    CHECK(converted.rising_water == sim::WormheadRisingWaterRule{.first_turn = 8, .interval = 2, .rise_pixels = 12});

    // Its defaults are WA's: no zone, fog or water rule.
    const sim::WormheadRules plain = wormhead_rules_of(assets::WormheadRules{});
    CHECK(plain == sim::WormheadRules{});
    CHECK_FALSE(plain.map.spawn_zone.has_value());
    CHECK_FALSE(plain.map.finish_zone.has_value());
    CHECK_FALSE(plain.fog_of_war.has_value());
    CHECK_FALSE(plain.rising_water.has_value());
}

TEST_CASE("a block asks for simultaneous turns only when it reads and its turn mode says so", "[wormhead rules]") {
    CHECK(asks_simultaneous_turns(block_of({.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS})));

    // Another active rule with turns one after another, no active rule, no
    // block, and a block that doesn't read.
    CHECK_FALSE(asks_simultaneous_turns(block_of({.ghost_worms = true})));
    CHECK_FALSE(asks_simultaneous_turns(block_of({})));
    CHECK_FALSE(asks_simultaneous_turns({}));
    CHECK_FALSE(asks_simultaneous_turns(std::vector<std::uint8_t>{assets::WORMHEAD_RULES_VERSION, 1}));
}

TEST_CASE("an empty or default WORMHEAD block is a game without WORMHEAD rules", "[wormhead rules]") {
    const std::vector<std::uint8_t> default_block = block_of(assets::WormheadRules{});
    CHECK(default_block == std::vector<std::uint8_t>{assets::WORMHEAD_RULES_VERSION});
    CHECK_FALSE(assets::any_rule(assets::WormheadRules{}));

    for (const std::span<const std::uint8_t> block : {std::span<const std::uint8_t>{}, std::span(default_block)}) {
        const auto parsed = parse_wormhead_rules(block);
        REQUIRE(parsed.has_value());
        CHECK_FALSE(parsed->has_value());
        const auto for_match = wormhead_rules_for_match(block);
        REQUIRE(for_match.has_value());
        CHECK_FALSE(for_match->has_value());
        CHECK(plays_wormhead_rules(block));
    }

    CHECK(supported_wormhead_rules(sim::WormheadRules{}));
    CHECK_FALSE(playable_wormhead_rules(sim::WormheadRules{}).has_value());
}

TEST_CASE("unreadable WORMHEAD rules stop as unreadable, and a rule no match plays yet as unplayable",
          "[wormhead rules]") {
    const std::vector<std::uint8_t> malformed{assets::WORMHEAD_RULES_VERSION, 1};
    const auto unreadable = parse_wormhead_rules(malformed);
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error().blocker == SetupBlocker::UNREADABLE_RULES);
    CHECK(unreadable.error().detail == "the WORMHEAD rules block doesn't read");
    const auto match_unreadable = wormhead_rules_for_match(malformed);
    REQUIRE_FALSE(match_unreadable.has_value());
    CHECK(match_unreadable.error() == unreadable.error());
    CHECK_FALSE(plays_wormhead_rules(malformed));

    // A valid default record with ghost worms on is a rule this build can't
    // play yet: refused rather than silently played as WA's.
    const std::vector<std::uint8_t> ghost_block = block_of({.ghost_worms = true});
    const auto parsed = parse_wormhead_rules(ghost_block);
    REQUIRE(parsed.has_value());
    const std::optional<sim::WormheadRules> parsed_rules = parsed.value();
    REQUIRE(parsed_rules.has_value());
    CHECK(parsed_rules.value() == sim::WormheadRules{.ghost_worms = true});
    CHECK_FALSE(supported_wormhead_rules(parsed_rules.value()));
    const auto playable = playable_wormhead_rules(parsed_rules.value());
    REQUIRE(playable.has_value());
    CHECK(playable.value().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(playable.value().detail == "WORMHEAD rules this version doesn't play yet");
    const auto for_match = wormhead_rules_for_match(ghost_block);
    REQUIRE_FALSE(for_match.has_value());
    CHECK(for_match.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(for_match.error().detail == "WORMHEAD rules this version doesn't play yet");
    CHECK_FALSE(plays_wormhead_rules(ghost_block));
}

TEST_CASE("WORMHEAD rules of a later version stop as newer", "[wormhead rules]") {
    for (const std::vector<std::uint8_t>& block :
         {std::vector<std::uint8_t>{static_cast<std::uint8_t>(assets::WORMHEAD_RULES_VERSION + 1)},
          std::vector<std::uint8_t>{assets::WORMHEAD_RULES_VERSION, 200, 0}}) {
        const auto newer = parse_wormhead_rules(block);
        REQUIRE_FALSE(newer.has_value());
        CHECK(newer.error().blocker == SetupBlocker::NEWER_RULES);
        CHECK_FALSE(plays_wormhead_rules(block));
    }
}

TEST_CASE("the simulation's rules go back into the block they came from", "[wormhead rules]") {
    for (const assets::WormheadRules& rules : {
             assets::WormheadRules{},
             assets::WormheadRules{.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                   .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE},
             assets::WormheadRules{
                 .game_mode = assets::WormheadGameMode::RACE,
                 .ghost_worms = true,
                 .community = {.crate_before_attack = assets::WormheadCrateBeforeAttack::WEAPON,
                               .require_attack_from_rope = true,
                               .attack_target = assets::WormheadAttackTargetRule::NOT_LAST},
                 .map = {.spawn_zone = assets::WormheadMapRegion{.left = 1, .top = 2, .right = 3, .bottom = 4},
                         .finish_zone = ASSETS_FINISH},
                 .fog_of_war = assets::WormheadFogOfWarRule{.radius = 100, .cell_size = 4, .line_of_sight = false},
                 .rising_water = assets::WormheadRisingWaterRule{.first_turn = 3, .interval = 2, .rise_pixels = 9}},
         }) {
        CHECK(wormhead_rules_block(wormhead_rules_of(rules)) == block_of(rules));
    }

    // Fog without a radius fits no block.
    CHECK_FALSE(wormhead_rules_block({.fog_of_war = sim::WormheadFogOfWarRule{.radius = 0}}).has_value());
}

TEST_CASE("semantic combinations that cannot be played are refused", "[wormhead rules]") {
    CHECK_FALSE(unplayable_wormhead_rules(sim::WormheadRules{}).has_value());

    // A race needs a finish zone.
    const auto race_stop = unplayable_wormhead_rules(sim::WormheadRules{.game_mode = sim::WormheadGameMode::RACE});
    REQUIRE(race_stop.has_value());
    const wh::sim::setup::SetupStop race_stop_value = race_stop.value();
    CHECK(race_stop_value.blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(race_stop_value.detail == "a race without a finish zone");
    const std::vector<std::uint8_t> race_block = block_of({.game_mode = assets::WormheadGameMode::RACE});
    const auto parsed_race = parse_wormhead_rules(race_block);
    REQUIRE_FALSE(parsed_race.has_value());
    CHECK(parsed_race.error() == race_stop_value);
    CHECK_FALSE(plays_wormhead_rules(race_block));

    // A finish zone is a race's.
    const std::vector<std::uint8_t> finish_block = block_of({.map = {.finish_zone = ASSETS_FINISH}});
    const auto parsed_finish = parse_wormhead_rules(finish_block);
    REQUIRE_FALSE(parsed_finish.has_value());
    CHECK(parsed_finish.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(parsed_finish.error().detail == "a finish zone without a race");
    CHECK_FALSE(plays_wormhead_rules(finish_block));

    // Ghost worms compose with simultaneous turns, and a race with a finish
    // zone; no match plays ghost worms or a race yet, so the build refuses
    // them.
    const assets::WormheadRules composed{.game_mode = assets::WormheadGameMode::RACE,
                                         .turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                         .ghost_worms = true,
                                         .map = {.finish_zone = ASSETS_FINISH}};
    const sim::WormheadRules converted = wormhead_rules_of(composed);
    CHECK_FALSE(unplayable_wormhead_rules(converted).has_value());
    const std::vector<std::uint8_t> composed_block = block_of(composed);
    const auto parsed_composed = parse_wormhead_rules(composed_block);
    REQUIRE(parsed_composed.has_value());
    const std::optional<sim::WormheadRules> composed_rules = parsed_composed.value();
    REQUIRE(composed_rules.has_value());
    CHECK(composed_rules.value() == converted);
    CHECK_FALSE(supported_wormhead_rules(converted));
    CHECK_FALSE(plays_wormhead_rules(composed_block));
}

TEST_CASE("constructed sim rules with invalid parameters are refused", "[wormhead rules]") {
    const sim::WormheadRules valid{
        .turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
        .turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE,
        .ghost_worms = true,
        .community = {.crate_before_attack = sim::WormheadCrateBeforeAttack::OFF,
                      .require_attack_from_rope = true,
                      .attack_target = sim::WormheadAttackTargetRule::OFF},
        .map = {.spawn_zone = SPAWN},
        .fog_of_war = sim::WormheadFogOfWarRule{.radius = 1, .cell_size = 1, .line_of_sight = true},
        .rising_water = sim::WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 1}};
    CHECK_FALSE(unplayable_wormhead_rules(valid).has_value());

    struct BadRule {
        sim::WormheadRules rules;
        std::string_view detail;
    };

    const std::vector<BadRule> bad{
        {.rules = {.game_mode = static_cast<sim::WormheadGameMode>(2)}, .detail = "a game mode outside the schema"},
        {.rules = {.turn_mode = static_cast<sim::WormheadTurnMode>(2)}, .detail = "a turn mode outside the schema"},
        {.rules = {.turn_end = static_cast<sim::WormheadTurnEndPolicy>(2)}, .detail = "a turn end outside the schema"},
        {.rules = {.community = {.crate_before_attack = static_cast<sim::WormheadCrateBeforeAttack>(4)}},
         .detail = "a crate before attack rule outside the schema"},
        {.rules = {.community = {.attack_target = static_cast<sim::WormheadAttackTargetRule>(3)}},
         .detail = "an attack target rule outside the schema"},
        {.rules = {.map = {.spawn_zone = sim::WormheadMapRegion{.left = -1, .top = 0, .right = 10, .bottom = 10}}},
         .detail = "a spawn zone outside the map or empty"},
        {.rules = {.map = {.spawn_zone = sim::WormheadMapRegion{.left = 0, .top = -1, .right = 10, .bottom = 10}}},
         .detail = "a spawn zone outside the map or empty"},
        {.rules = {.map = {.spawn_zone = sim::WormheadMapRegion{.left = 5, .top = 0, .right = 5, .bottom = 10}}},
         .detail = "a spawn zone outside the map or empty"},
        {.rules = {.map = {.spawn_zone = sim::WormheadMapRegion{.left = 0, .top = 5, .right = 10, .bottom = 5}}},
         .detail = "a spawn zone outside the map or empty"},
        {.rules = {.map = {.finish_zone = sim::WormheadMapRegion{.left = -1, .top = 0, .right = 10, .bottom = 10}}},
         .detail = "a finish zone outside the map or empty"},
        {.rules = {.map = {.finish_zone = sim::WormheadMapRegion{.left = 0, .top = -1, .right = 10, .bottom = 10}}},
         .detail = "a finish zone outside the map or empty"},
        {.rules = {.map = {.finish_zone = sim::WormheadMapRegion{.left = 5, .top = 0, .right = 5, .bottom = 10}}},
         .detail = "a finish zone outside the map or empty"},
        {.rules = {.map = {.finish_zone = sim::WormheadMapRegion{.left = 0, .top = 5, .right = 10, .bottom = 5}}},
         .detail = "a finish zone outside the map or empty"},
        {.rules = {.fog_of_war = sim::WormheadFogOfWarRule{.radius = 0, .cell_size = 8, .line_of_sight = true}},
         .detail = "fog of war without a positive radius"},
        {.rules = {.fog_of_war = sim::WormheadFogOfWarRule{.radius = 960, .cell_size = 0, .line_of_sight = true}},
         .detail = "fog of war without a positive cell size"},
        {.rules = {.rising_water = sim::WormheadRisingWaterRule{.first_turn = -1, .interval = 1, .rise_pixels = 20}},
         .detail = "rising water with a negative first turn"},
        {.rules = {.rising_water = sim::WormheadRisingWaterRule{.first_turn = 16, .interval = 0, .rise_pixels = 20}},
         .detail = "rising water without a positive interval"},
        {.rules = {.rising_water = sim::WormheadRisingWaterRule{.first_turn = 16, .interval = 1, .rise_pixels = 0}},
         .detail = "rising water without a positive rise"},
    };

    for (const BadRule& item : bad) {
        INFO(item.detail);
        const auto stop = unplayable_wormhead_rules(item.rules);
        REQUIRE(stop.has_value());
        CHECK(stop.value().blocker == SetupBlocker::UNPLAYABLE_RULES);
        CHECK(stop.value().detail == item.detail);
        const auto playable = playable_wormhead_rules(item.rules);
        REQUIRE(playable.has_value());
        CHECK(playable.value() == stop.value());
    }
}

TEST_CASE("a match with WORMHEAD rules starts WA's path and the low-level apply sets active state",
          "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);

    // The WA path stays WA's.
    wh::match_setup::LiveRequest base_live = wh::testing::offline_request();
    const auto base = wh::match_setup::set_up_match(base_live.request, base_live.land, game.folder(),
                                                    wh::match_setup::GfxArchive::GFX);
    REQUIRE(base.has_value());
    CHECK(base->built->settings.logic_version == 500);
    CHECK(base->built->state.settings.logic_version == 500);
    CHECK_FALSE(base->built->state.wormhead_rules.has_value());
    CHECK(base->start_checksum == sim::match_checksum(base->built->state));

    // An engaged rule state with no active rule is WA's still.
    wh::match_setup::LiveRequest default_live = wh::testing::offline_request();
    default_live.request.wormhead_rules = sim::WormheadRules{};
    const auto default_set_up = wh::match_setup::set_up_match(default_live.request, default_live.land, game.folder(),
                                                              wh::match_setup::GfxArchive::GFX);
    REQUIRE(default_set_up.has_value());
    CHECK(default_set_up->built->settings.logic_version == 500);
    CHECK(default_set_up->built->state.settings.logic_version == 500);
    CHECK_FALSE(default_set_up->built->state.wormhead_rules.has_value());
    CHECK(default_set_up->start_checksum == base->start_checksum);

    // Active rules from a playable request stop at the build-support gate.
    const sim::WormheadRules rules{
        .turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
        .ghost_worms = true,
        .map = {.spawn_zone = SPAWN},
        .fog_of_war = sim::WormheadFogOfWarRule{.radius = 960, .cell_size = 8, .line_of_sight = true},
        .rising_water = sim::WormheadRisingWaterRule{.first_turn = 16, .interval = 1, .rise_pixels = 20}};
    wh::match_setup::LiveRequest with_rules = wh::testing::offline_request();
    with_rules.request.wormhead_rules = rules;
    const auto set_up = wh::match_setup::set_up_match(with_rules.request, with_rules.land, game.folder(),
                                                      wh::match_setup::GfxArchive::GFX);
    REQUIRE_FALSE(set_up.has_value());
    CHECK(set_up.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(set_up.error().detail == "WORMHEAD rules this version doesn't play yet");

    // The low-level activation path (synthetic tests and later phases) keeps
    // the rule state beside the stream before the first frame's checksum.
    const std::uint32_t wa_checksum = base->start_checksum;
    wh::match_setup::apply_wormhead_rules(*base->built, sim::WormheadRules{});
    CHECK(base->built->settings.logic_version == 500);
    CHECK(base->built->state.settings.logic_version == 500);
    CHECK_FALSE(base->built->state.wormhead_rules.has_value());
    CHECK(sim::match_checksum(base->built->state) == wa_checksum);

    // A non-simultaneous rule state does not turn on simultaneous side state.
    const sim::WormheadRules sequential{.ghost_worms = true};
    wh::match_setup::apply_wormhead_rules(*base->built, sequential);
    CHECK(base->built->state.settings.rules().wormhead());
    CHECK(base->built->state.wormhead_rules.value() == sequential);
    CHECK_FALSE(base->built->state.simultaneous_turns.has_value());

    wh::match_setup::apply_wormhead_rules(*base->built, rules);
    CHECK(base->built->settings.logic_version == sim::WORMHEAD_LOGIC_VERSION);
    CHECK(base->built->state.settings.logic_version == sim::WORMHEAD_LOGIC_VERSION);
    CHECK(base->built->state.settings.rules().wormhead());
    REQUIRE(base->built->state.wormhead_rules.has_value());
    CHECK(base->built->state.wormhead_rules.value() == rules);
    CHECK(base->built->state.simultaneous_turns.has_value());
    CHECK(sim::match_checksum(base->built->state) != wa_checksum);
}

TEST_CASE("a constructed match request with invalid WORMHEAD parameters stops at setup", "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;

    struct BadRequest {
        sim::WormheadRules rules;
        std::string_view detail;
    };

    const std::vector<BadRequest> bad{
        {.rules = {.game_mode = sim::WormheadGameMode::RACE, .map = {.finish_zone = sim::WormheadMapRegion{}}},
         .detail = "a finish zone outside the map or empty"},
        {.rules = {.fog_of_war = sim::WormheadFogOfWarRule{.radius = 960, .cell_size = 0, .line_of_sight = true}},
         .detail = "fog of war without a positive cell size"},
        {.rules = {.rising_water = sim::WormheadRisingWaterRule{.first_turn = 16, .interval = 0, .rise_pixels = 20}},
         .detail = "rising water without a positive interval"},
        {.rules = {.map = {.spawn_zone = sim::WormheadMapRegion{.left = -1, .top = 0, .right = 10, .bottom = 10}}},
         .detail = "a spawn zone outside the map or empty"},
    };

    for (const BadRequest& item : bad) {
        INFO(item.detail);
        wh::match_setup::LiveRequest live = wh::testing::offline_request();
        live.request.wormhead_rules = item.rules;
        const auto set_up =
            wh::match_setup::set_up_match(live.request, live.land, game.folder(), wh::match_setup::GfxArchive::GFX);
        REQUIRE_FALSE(set_up.has_value());
        CHECK(set_up.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
        CHECK(set_up.error().detail == item.detail);
    }
}

TEST_CASE("a directly constructed request with valid but unsupported WORMHEAD rules stops at setup",
          "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;
    for (const sim::WormheadRules& rules :
         {sim::WormheadRules{.ghost_worms = true}, sim::WormheadRules{.community = {.require_attack_from_rope = true}},
          sim::WormheadRules{.fog_of_war = sim::WormheadFogOfWarRule{}}}) {
        wh::match_setup::LiveRequest live = wh::testing::offline_request();
        live.request.wormhead_rules = rules;
        const auto set_up =
            wh::match_setup::set_up_match(live.request, live.land, game.folder(), wh::match_setup::GfxArchive::GFX);
        REQUIRE_FALSE(set_up.has_value());
        CHECK(set_up.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
        CHECK(set_up.error().detail == "WORMHEAD rules this version doesn't play yet");
    }
}

TEST_CASE("an inherited request with valid but unsupported WORMHEAD rules stops at setup", "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;
    wh::match_setup::LiveRequest live = wh::testing::offline_request();
    sim::setup::MatchRequest counted = live.request;
    counted.wormhead_rules = sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true};
    const sim::setup::MatchRequest next =
        sim::setup::next_round_request(counted, sim::setup::PreMatch{}, sim::RoundResults{});
    REQUIRE(next.wormhead_rules.has_value());
    CHECK(next.wormhead_rules.value() == counted.wormhead_rules.value());

    const auto set_up = wh::match_setup::set_up_match(next, live.land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE_FALSE(set_up.has_value());
    CHECK(set_up.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(set_up.error().detail == "WORMHEAD rules this version doesn't play yet");
}

TEST_CASE("standard turns in either mode and with either end are playable here, with rising water or without",
          "[wormhead rules]") {
    const std::vector<assets::WormheadRules> supported_cases{
        {.turn_mode = assets::WormheadTurnMode::SEQUENTIAL, .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE},
        {.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS, .turn_end = assets::WormheadTurnEndPolicy::SETTLE},
        {.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS, .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE},
        {.rising_water = ASSETS_WATER},
        {.turn_mode = assets::WormheadTurnMode::SEQUENTIAL,
         .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE,
         .rising_water = ASSETS_WATER},
        {.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
         .turn_end = assets::WormheadTurnEndPolicy::SETTLE,
         .rising_water = ASSETS_WATER},
        {.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
         .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE,
         .rising_water = ASSETS_WATER},
    };
    for (const assets::WormheadRules& asset_rules : supported_cases) {
        const sim::WormheadRules expected = wormhead_rules_of(asset_rules);
        CHECK(supported_wormhead_rules(expected));
        CHECK_FALSE(playable_wormhead_rules(expected).has_value());
        const std::vector<std::uint8_t> block = block_of(asset_rules);
        CHECK(parse_wormhead_rules(block).value() == std::optional<sim::WormheadRules>{expected});
        const auto for_match = wormhead_rules_for_match(block);
        REQUIRE(for_match.has_value());
        CHECK(for_match->value() == expected);
        CHECK(plays_wormhead_rules(block));
    }

    const std::vector<sim::WormheadRules> refused{
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
         .community = {.crate_before_attack = sim::WormheadCrateBeforeAttack::ANY}},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS, .community = {.require_attack_from_rope = true}},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
         .community = {.attack_target = sim::WormheadAttackTargetRule::LEADER}},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS, .map = {.spawn_zone = SPAWN}},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS, .map = {.finish_zone = FINISH}},
        {.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
         .fog_of_war = sim::WormheadFogOfWarRule{.radius = 960, .cell_size = 8, .line_of_sight = true}},
        {.fog_of_war = sim::WormheadFogOfWarRule{}, .rising_water = sim::WormheadRisingWaterRule{}},
        {.game_mode = sim::WormheadGameMode::RACE, .map = {.finish_zone = FINISH}},
        {.turn_mode = sim::WormheadTurnMode::SEQUENTIAL, .ghost_worms = true},
    };
    for (const sim::WormheadRules& rules : refused) {
        CHECK_FALSE(supported_wormhead_rules(rules));
        CHECK(playable_wormhead_rules(rules).has_value());
    }
}

TEST_CASE("a turn mode or a turn end this build does not know is not supported", "[wormhead rules]") {
    constexpr std::uint8_t UNKNOWN = 200;
    sim::WormheadRules rules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
                             .turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE};
    REQUIRE(supported_wormhead_rules(rules));
    rules.turn_mode = static_cast<sim::WormheadTurnMode>(UNKNOWN);
    CHECK_FALSE(supported_wormhead_rules(rules));
    rules.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS;
    rules.turn_end = static_cast<sim::WormheadTurnEndPolicy>(UNKNOWN);
    CHECK_FALSE(supported_wormhead_rules(rules));
}

TEST_CASE("supported WORMHEAD matches set up at the WORMHEAD logic version", "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);
    for (const sim::WormheadRules& rules : {sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SEQUENTIAL,
                                                               .turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE},
                                            sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
                                                               .turn_end = sim::WormheadTurnEndPolicy::SETTLE},
                                            sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
                                                               .turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE},
                                            sim::WormheadRules{.rising_water = sim::WormheadRisingWaterRule{}}}) {
        wh::match_setup::LiveRequest live = wh::testing::offline_request();
        live.request.wormhead_rules = rules;
        const auto set_up =
            wh::match_setup::set_up_match(live.request, live.land, game.folder(), wh::match_setup::GfxArchive::GFX);
        REQUIRE(set_up.has_value());
        CHECK(set_up->built->settings.logic_version == sim::WORMHEAD_LOGIC_VERSION);
        REQUIRE(set_up->built->state.wormhead_rules.has_value());
        CHECK(set_up->built->state.wormhead_rules.value() == rules);
        CHECK(set_up->built->state.simultaneous_turns.has_value() ==
              (rules.turn_mode == sim::WormheadTurnMode::SIMULTANEOUS));
        CHECK(set_up->start_checksum == sim::match_checksum(set_up->built->state));
    }
}

TEST_CASE("a match request with rules that cannot be played stops at setup", "[wormhead rules][setup]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::match_setup::LiveRequest live = wh::testing::offline_request();
    live.request.wormhead_rules = sim::WormheadRules{.game_mode = sim::WormheadGameMode::RACE};
    const auto set_up =
        wh::match_setup::set_up_match(live.request, live.land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE_FALSE(set_up.has_value());
    CHECK(set_up.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    CHECK(set_up.error().detail == "a race without a finish zone");
}
