// SPDX-License-Identifier: GPL-3.0-or-later
// A worm as the match setup builds it (worms/worm_construct.hh), on the S3
// of a match the test sets up, changed where the recordings do not reach.
#include <manager/manager_construct.hh>
#include <teams/team_construct.hh>
#include <worms/worm_construct.hh>

#include <wh/sim/setup/match_objects.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

setup::BuiltMatch before_tree() { return wh::testing::synthetic_before_tree({.worms_per_team = 4}); }

const Worm& worm_of(const MatchState& state, std::int32_t team, std::int32_t slot) {
    const Worm* found = nullptr;

    for (const auto& node : state.objects) {
        const auto* worm = std::get_if<Worm>(&node.kind);
        if (worm != nullptr && worm->block.team == static_cast<std::uint32_t>(team) &&
            worm->block.slot == static_cast<std::uint32_t>(slot)) {
            found = worm;
        }
    }

    REQUIRE(found != nullptr);
    return *found;
}

// The text up to its terminator.
std::string text_of(const std::array<std::uint8_t, 0x12>& text) {
    std::string characters;

    for (auto at = text.begin(); at != text.end() && *at != 0; ++at) {
        characters.push_back(static_cast<char>(*at));
    }

    return characters;
}

}  // namespace

TEST_CASE("a worm's health text is clamped to 0..9999", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.state.data.teams.teams[0].worms[0].health = 12000;
    built.state.data.teams.teams[0].worms[1].health = -5;
    REQUIRE(setup::construct_objects(built).has_value());
    CHECK(text_of(worm_of(built.state, 1, 1).block.health_text) == "9999");
    CHECK(text_of(worm_of(built.state, 1, 2).block.health_text) == "0");
    CHECK(text_of(worm_of(built.state, 1, 3).block.health_text) == "100");
}

TEST_CASE("worms placed by hand wait in state AWAITING_SPAWN and the manager waits for them", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.state.setup.worm_placement = PlacementRule::BY_HAND;
    REQUIRE(setup::construct_objects(built).has_value());
    const Worm& worm = worm_of(built.state, 2, 4);
    CHECK(worm.entity.block.state == 100);
    CHECK(worm.entity.block.y == Fixed::from_int(-10000));
    CHECK(worm.entity.block.settle_hold == 1);
    CHECK(worm.block.placement_owed == 1);
    CHECK(built.state.data.teams.worm_awaiting_spawn == 1);
    // No key was taken.
    CHECK(built.state.spawn_keys.entries.size() == 8);
}

TEST_CASE("a worm starting below the water does not drop, one above it falls to the ground", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    RosterWorm& below = built.settings.roster[0].worms[0];
    below.has_start = 1;
    below.start_x = 100;
    below.start_y = built.state.data.frame.water_level + 5;
    RosterWorm& above = built.settings.roster[0].worms[1];
    above.has_start = 1;
    above.start_x = 82;
    above.start_y = 200;
    REQUIRE(setup::construct_objects(built).has_value());
    // It stays where it was put, or where the base constructor left it when
    // the place is taken, and is not dropped.
    CHECK(worm_of(built.state, 1, 1).entity.block.y.whole() <= below.start_y);
    // The spawn key at (82, 276) stands on the ground.
    const Fixed landed = worm_of(built.state, 1, 2).entity.block.y;
    CHECK(landed > Fixed::from_int(200));
    CHECK(landed < Fixed::from_int(built.state.data.frame.water_level));
}

TEST_CASE("before logic version 93 a worm does not join its team's bag; from 77 to 92 the bag starts full",
          "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.settings.logic_version = 80;
    built.state.settings.logic_version = 80;
    MatchStage stage(built.state.objects, built.state);
    const ObjectId manager = construct_manager_base(built.state, built.settings);
    REQUIRE(construct_teams(stage, manager, built.settings).has_value());
    const auto& team = built.state.objects.get<Team>(built.state.objects.at(manager).children[0]);
    CHECK(team.block.worm_bag_count == 8);
    CHECK(team.block.worm_bag[7] == 8);
}

TEST_CASE("a team's bag takes no worm past 100", "[worm_construct]") {
    TeamBlock team{};
    team.worm_bag_count = 100;
    append_to_worm_bag(team, 3);
    CHECK(team.worm_bag_count == 100);
    team.worm_bag_count = 99;
    append_to_worm_bag(team, 3);
    CHECK(team.worm_bag_count == 100);
    CHECK(team.worm_bag[99] == 3);
}

TEST_CASE("a team stops being built where a worm cannot be placed", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.state.spawn_keys.entries.clear();
    built.state.setup.worm_placement = PlacementRule::SPAWN_KEYS_ONLY;
    // With no key left the landscape search places the worms; on a map of
    // no width it is a division WA.exe faults on.
    built.state.setup.map_width = 0;
    built.state.setup.has_border = false;
    const auto result = setup::construct_objects(built);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().blocker == setup::SetupBlocker::UNPORTED);
}

TEST_CASE("the control rules add collision layers to a worm", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.state.setup.control_rules = 8;
    REQUIRE(setup::construct_objects(built).has_value());
    const Worm& worm = worm_of(built.state, 1, 1);
    CHECK(worm.block.saved_collides_with == 0x420CF6u);
    CHECK(worm.block.probe_layers == 0x21CFEu);
}

TEST_CASE("a worm of a team without a player is marked so", "[worm_construct]") {
    setup::BuiltMatch built = before_tree();
    built.settings.roster[1].player = -1;
    REQUIRE(setup::construct_objects(built).has_value());
    CHECK(worm_of(built.state, 2, 1).block.no_player == 1);
    CHECK(worm_of(built.state, 1, 1).block.no_player == 0);
}
