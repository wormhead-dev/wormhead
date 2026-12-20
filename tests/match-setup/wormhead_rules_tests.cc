// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::wormhead_rules: a game's rules block converted to the
// simulation's realtime rule and zone, written back, and turned on in a match
// this setup built.
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/checksum/match_checksum.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

namespace assets = wh::assets;
namespace sim = wh::sim;
using wh::match_setup::WormheadRules;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr sim::FinishZone FINISH{.left = 10, .top = 20, .right = 30, .bottom = 40};
constexpr sim::ZoneRule ZONE{
    .first_turn = 8, .every = 2, .steps = 4, .final_percent = 30, .water_turn = 12, .water_pixels = 25};

}  // namespace

TEST_CASE("a game's WORMHEAD rules become the simulation's realtime rule and zone", "[wormhead][rules]") {
    const WormheadRules cases[] = {
        {},
        {.realtime = sim::RealtimeRule{}},
        {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::RACE, .finish = FINISH}},
        {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::HIDDEN_MOVE, .finish = {}}},
        {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::MOVE_AIM_FIRE, .finish = {}}},
        {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::MOVE_AND_SHOOT, .finish = {}}},
        {.zone = sim::ZoneRule{}},
        {.zone = ZONE},
        {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::MOVE_AND_SHOOT, .finish = FINISH}, .zone = ZONE},
    };

    for (const WormheadRules& rules : cases) {
        const Bytes block = wh::match_setup::write_wormhead_rules(rules);
        const auto read = wh::match_setup::read_wormhead_rules(block);
        REQUIRE(read.has_value());
        CHECK(read.value() == rules);
    }

    CHECK_FALSE(wh::match_setup::any_rule(WormheadRules{}));
    CHECK(wh::match_setup::any_rule(WormheadRules{.realtime = sim::RealtimeRule{}}));
    CHECK(wh::match_setup::any_rule(WormheadRules{.zone = sim::ZoneRule{}}));
}

TEST_CASE("the rules block a WORMHEAD game writes is the assets block", "[wormhead][rules]") {
    CHECK(wh::match_setup::write_wormhead_rules({}) == assets::write_wormhead_rules({}));
    CHECK(wh::match_setup::write_wormhead_rules({.realtime = sim::RealtimeRule{.finish = FINISH}}) ==
          assets::write_wormhead_rules(
              {.realtime = assets::WormheadRealtimeRule{
                   .mode = assets::WormheadRealtimeMode::RACE,
                   .finish = assets::WormheadFinishZone{.left = 10, .top = 20, .right = 30, .bottom = 40}}}));
    CHECK(
        wh::match_setup::write_wormhead_rules(
            {.realtime = sim::RealtimeRule{.mode = sim::RealtimeMode::MOVE_AND_SHOOT, .finish = {}}, .zone = ZONE}) ==
        assets::write_wormhead_rules(
            {.realtime =
                 assets::WormheadRealtimeRule{.mode = assets::WormheadRealtimeMode::MOVE_AND_SHOOT, .finish = {}},
             .zone = assets::WormheadZoneRule{
                 .first_turn = 8, .every = 2, .steps = 4, .final_percent = 30, .water_turn = 12, .water_pixels = 25}}));

    // A block the assets reader refuses is refused as it is.
    CHECK(std::get<assets::RulesProblem>(wh::match_setup::read_wormhead_rules(Bytes{}).error()) ==
          assets::RulesProblem::EMPTY);
}

TEST_CASE("a valid WORMHEAD block is unplayable if any rule in it is unsupported", "[wormhead][rules]") {
    for (const assets::WormheadRules& rules : {
             assets::WormheadRules{.fog = assets::WormheadFogRule{}},
             assets::WormheadRules{.community = {.attack_from_rope = true}, .realtime = assets::WormheadRealtimeRule{}},
             assets::WormheadRules{.land = assets::WormheadLandSize{}},
         }) {
        const Bytes block = assets::write_wormhead_rules(rules);
        REQUIRE(assets::read_wormhead_rules(block).has_value());
        const auto read = wh::match_setup::read_wormhead_rules(block);
        REQUIRE_FALSE(read.has_value());
        CHECK(std::holds_alternative<wh::match_setup::UnplayableWormheadRules>(read.error()));
    }
}

TEST_CASE("applying a game's WORMHEAD rules turns them on and takes the start checksum again", "[wormhead][rules]") {
    wh::match_setup::SetUpMatch untouched{
        .built = std::make_unique<sim::setup::BuiltMatch>(), .start_checksum = 0x12345678, .land_dat = {}};
    wh::match_setup::apply_wormhead_rules(untouched, {});
    CHECK(untouched.start_checksum == 0x12345678);

    wh::testing::SyntheticMatch match;
    wh::match_setup::SetUpMatch set_up{
        .built = std::move(match.built), .start_checksum = match.start_checksum, .land_dat = {}};
    const std::uint32_t before = set_up.start_checksum;
    const sim::RealtimeRule realtime{.mode = sim::RealtimeMode::MOVE_AND_SHOOT, .finish = FINISH};
    wh::match_setup::apply_wormhead_rules(set_up, {.realtime = realtime, .zone = ZONE});

    const sim::MatchState& state = set_up.built->state;
    CHECK(state.settings.logic_version == sim::WORMHEAD_LOGIC_VERSION);
    REQUIRE(state.realtime.has_value());
    CHECK(state.realtime.value().rule == realtime);
    REQUIRE(state.zone.has_value());
    CHECK(state.zone.value().rule == ZONE);
    CHECK(set_up.start_checksum == sim::match_checksum(state));
    CHECK(set_up.start_checksum != before);
}
