// SPDX-License-Identifier: GPL-3.0-or-later
// Where a new worm starts (worms/worm_placement.hh).
#include <objects/drop_point.hh>
#include <worms/worm_placement.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

setup::BuiltMatch before_tree() { return wh::testing::synthetic_before_tree({.worms_per_team = 4}); }

constexpr std::int32_t key(std::int32_t x, std::int32_t y) { return x << 16 | y; }

}  // namespace

TEST_CASE("a worm with a start of its own starts there and takes no key", "[worm_placement]") {
    setup::BuiltMatch built = before_tree();
    RosterWorm worm{};
    worm.has_start = 1;
    worm.start_x = 300;
    worm.start_y = -20;
    const auto keys = built.state.spawn_keys;
    const auto placement = place_worm(built.state, built.settings, 1, worm);
    REQUIRE(placement.has_value());
    CHECK(placement->x == Fixed::from_int(300));
    CHECK(placement->y == Fixed::from_int(-20));
    CHECK_FALSE(placement->by_hand);
    CHECK(built.state.spawn_keys == keys);
}

TEST_CASE("a worm placed by hand waits half way across, 10000 pixels up", "[worm_placement]") {
    setup::BuiltMatch built = before_tree();
    built.state.setup.worm_placement = PlacementRule::BY_HAND;
    const auto placement = place_worm(built.state, built.settings, 1, RosterWorm{});
    REQUIRE(placement.has_value());
    CHECK(placement->x == Fixed::from_raw(Fixed::from_int(built.state.setup.map_width).raw() / 2));
    CHECK(placement->y == Fixed::from_int(-10000));
    CHECK(placement->by_hand);
}

TEST_CASE("keys taken in order go last to odd alliances and first to the others", "[worm_placement]") {
    setup::BuiltMatch built = before_tree();
    built.settings.spawn_keys_in_order = 1;
    built.settings.roster[0].alliance = 1;
    built.settings.roster[1].alliance = 2;
    built.state.spawn_keys.entries = {{.key = key(10, 20), .weight = 1}, {.key = key(30, 40), .weight = 1}};
    const wh::math::Lcg random = built.state.transient.placement_random;
    const auto odd = place_worm(built.state, built.settings, 1, RosterWorm{});
    REQUIRE(odd.has_value());
    CHECK(odd->x == Fixed::from_int(30));
    CHECK(odd->y == Fixed::from_int(40));
    const auto even = place_worm(built.state, built.settings, 2, RosterWorm{});
    REQUIRE(even.has_value());
    CHECK(even->x == Fixed::from_int(10));
    CHECK(built.state.spawn_keys.entries.empty());
    CHECK(built.state.transient.placement_random == random);
    // With no key left the landscape is searched with the placement
    // generator.
    MatchState expected = built.state;
    const DropPoint point = pick_worm_respawn_position(expected, DropRandom::PLACEMENT).value();
    const auto searched = place_worm(built.state, built.settings, 2, RosterWorm{});
    REQUIRE(searched.has_value());
    CHECK(searched->x == point.x);
    CHECK(searched->y == point.y);
    CHECK_FALSE(searched->by_hand);
    CHECK(built.state.transient.placement_random == expected.transient.placement_random);
    CHECK_FALSE(built.state.transient.placement_random == random);
}

TEST_CASE("a drawn key comes from the placement generator and leaves the list", "[worm_placement]") {
    setup::BuiltMatch built = before_tree();
    built.state.spawn_keys.entries = {{.key = key(5, 6), .weight = 1}};
    wh::math::Lcg random = built.state.transient.placement_random;
    random.next();
    const auto placement = place_worm(built.state, built.settings, 1, RosterWorm{});
    REQUIRE(placement.has_value());
    CHECK(placement->x == Fixed::from_int(5));
    CHECK(placement->y == Fixed::from_int(6));
    CHECK(built.state.transient.placement_random == random);
    CHECK(built.state.spawn_keys.entries.empty());
    // An empty list draws again, then the search draws its place.
    random.next();
    MatchState expected = built.state;
    expected.transient.placement_random = random;
    const DropPoint point = pick_worm_respawn_position(expected, DropRandom::PLACEMENT).value();
    const auto searched = place_worm(built.state, built.settings, 1, RosterWorm{});
    REQUIRE(searched.has_value());
    CHECK(searched->x == point.x);
    CHECK(built.state.transient.placement_random == expected.transient.placement_random);
}

TEST_CASE("a worm with no key left on a map of no width stops the setup", "[worm_placement]") {
    setup::BuiltMatch built = before_tree();
    built.state.spawn_keys.entries.clear();
    built.state.setup.map_width = 0;
    built.state.setup.has_border = false;
    const auto none = place_worm(built.state, built.settings, 1, RosterWorm{});
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().blocker == setup::SetupBlocker::UNPORTED);
}
