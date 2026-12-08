// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::SimView: a wh-sim match as the director reads it.
#include <wh/audio/director/match_view.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

using wh::audio::SimView;
using wh::audio::classic::Point;
using wh::math::Fixed;

TEST_CASE("the view reads the frame counter and the replay flag", "[match_view]") {
    wh::sim::MatchState match{};
    match.data.frame.frame = 42;
    const SimView view(match);
    CHECK(view.frame() == 42);
    CHECK_FALSE(view.replay_hurried());
    match.transient.sync.replay_slowdown_over = 1;
    CHECK(view.replay_hurried());
}

TEST_CASE("an entity has its position; other objects exist without one", "[match_view]") {
    wh::sim::MatchState match{};
    const auto root = match.objects.add_root(wh::sim::Manager{});
    wh::sim::Worm worm{};
    worm.entity.block.x = Fixed::from_int(30);
    worm.entity.block.y = Fixed::from_int(-4);
    const auto worm_id = match.objects.add(root, worm);
    const SimView view(match);
    CHECK(view.exists(root));
    CHECK_FALSE(view.position(root).has_value());
    CHECK(view.position(worm_id) == Point{.x = 30 * 0x10000, .y = -4 * 0x10000});
    match.objects.remove(worm_id);
    CHECK_FALSE(view.exists(worm_id));
    CHECK_FALSE(view.position(worm_id).has_value());
    CHECK_FALSE(view.exists(wh::sim::ObjectId{99}));
    CHECK_FALSE(view.position(wh::sim::ObjectId{99}).has_value());
}

TEST_CASE("the view reads what the ambience follows", "[match_view]") {
    wh::sim::MatchState match{};
    const SimView empty(match);
    CHECK(empty.ambience() == wh::audio::classic::AmbientState{});
    wh::sim::Manager manager{};
    manager.frame.crowd_called = 1;
    manager.frame.board_long_hold = 1;
    match.objects.add_root(manager);
    match.transient.drowning_worms = 3;
    match.transient.sync.replaying = 1;
    match.transient.sync.replay_slowdown_over = 1;
    const SimView view(match);
    CHECK(view.ambience() == wh::audio::classic::AmbientState{.drowning_worms = 3,
                                                              .replaying = true,
                                                              .replay_hurried = true,
                                                              .crowd_called = true,
                                                              .board_long_hold = true});
}

TEST_CASE("a match whose root is not the manager calls for no crowd or morse", "[match_view]") {
    wh::sim::MatchState match{};
    match.objects.add_root(wh::sim::Worm{});
    const SimView view(match);
    CHECK(view.ambience() == wh::audio::classic::AmbientState{});
}

TEST_CASE("an object without an entity is heard where its own block puts it", "[match_view]") {
    wh::sim::MatchState match{};
    const auto root = match.objects.add_root(wh::sim::Manager{});
    wh::sim::AirStrike strike{};
    strike.block.x = Fixed::from_int(12);
    strike.block.y = Fixed::from_int(-208);
    const auto strike_id = match.objects.add(root, strike);
    const SimView view(match);
    CHECK(view.position(strike_id) == Point{.x = 12 * 0x10000, .y = -208 * 0x10000});
}
