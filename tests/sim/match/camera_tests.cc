// SPDX-License-Identifier: GPL-3.0-or-later
// The camera's boxes (match/camera.cc): the records by reason, their
// clearing (each step's), the set box and a worm's reason.
#include <match/camera.hh>

#include <wh/sim/events/camera.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::noted;

namespace {

Fixed px(std::int32_t pixels) { return Fixed::from_int(pixels); }

const FocusBox& box_of(const MatchState& match, FocusReason reason) {
    return match.transient.camera_focus.by_reason.at(static_cast<std::size_t>(reason));
}

// A match whose map spans 0..1000 across and from 0 down, worms placed down
// to 500, with team 1's worm at (100, 200) at rest and idle.
TestMatch camera_match() {
    TestMatch match({1, 1});
    match.state.setup.map_left = px(0);
    match.state.setup.map_right = px(1000);
    match.state.setup.map_top = px(0);
    match.state.data.frame.lowest_spawn_y = 500;
    EntityBlock& entity = match.worm(1, 1).entity.block;
    entity.x = px(100);
    entity.y = px(200);
    entity.state = std::to_underlying(WormState::IDLE);
    return match;
}

}  // namespace

TEST_CASE("a reason's first place sets its box and later ones grow it", "[camera]") {
    TestMatch match({1});
    record_focus(match.state, px(10), px(20), FocusReason::FIRE);
    CHECK(box_of(match.state, FocusReason::FIRE) ==
          FocusBox{.used = 1, .left = px(10), .top = px(20), .right = px(10), .bottom = px(20)});
    record_focus(match.state, px(4), px(30), FocusReason::FIRE);
    record_focus(match.state, px(15), px(5), FocusReason::FIRE);
    CHECK(box_of(match.state, FocusReason::FIRE) ==
          FocusBox{.used = 1, .left = px(4), .top = px(5), .right = px(15), .bottom = px(30)});
    CHECK(box_of(match.state, FocusReason::STRIKE).used == 0);
}

TEST_CASE("rain and earthquakes hold the camera's boxes still", "[camera]") {
    TestMatch match({1});
    match.state.data.random.event_this_turn = 1;
    record_focus(match.state, px(10), px(20), FocusReason::FIRE);
    CHECK(box_of(match.state, FocusReason::FIRE).used == 0);
}

TEST_CASE("a reason past the fourteen is noted", "[camera]") {
    TestMatch match({1});
    record_focus(match.state, px(1), px(2), 14);
    record_focus(match.state, px(1), px(2), -1);
    CHECK(noted(match.state, "a camera reason past the fourteen"));
    CHECK(match.state.transient.camera_focus == CameraFocus{});
}

TEST_CASE("clearing the boxes keeps their places and tells the level", "[camera]") {
    TestMatch match({1});
    record_focus(match.state, px(10), px(20), FocusReason::FIRE);
    set_focus(match.state, px(1), px(2));
    match.call(match.root, [](auto&, MatchDelivery& delivery) { reset_focus(delivery, 9); });
    const CameraFocus& focus = match.state.transient.camera_focus;
    CHECK(focus.level == 9);
    CHECK(focus.set.used == 0);
    CHECK(box_of(match.state, FocusReason::FIRE).used == 0);
    CHECK(box_of(match.state, FocusReason::FIRE).left == px(10));
    CHECK(match.events.told<CameraFocusReset>() == std::vector{CameraFocusReset{.level = 9}});

    record_focus(match.state, px(3), px(4), FocusReason::FIRE);
    clear_focus(match.state);
    CHECK(focus.level == 9);
    CHECK(box_of(match.state, FocusReason::FIRE).used == 0);
}

TEST_CASE("the set box is set to its one place", "[camera]") {
    TestMatch match({1});
    set_focus(match.state, px(5), px(6));
    set_focus(match.state, px(7), px(8));
    CHECK(match.state.transient.camera_focus.set ==
          FocusBox{.used = 1, .left = px(7), .top = px(8), .right = px(7), .bottom = px(8)});
    CHECK(match.state.transient.camera_focus.level == -1);
}

TEST_CASE("the map's halves round toward zero", "[camera]") {
    CHECK(half_of_pixels(3) == Fixed::from_raw(0x18000));
    CHECK(half_of_pixels(-3) == Fixed::from_raw(-0x18000));
    CHECK(half_of_pixels(0) == Fixed{});
}

TEST_CASE("a worm's reason is what it does", "[camera]") {
    TestMatch match = camera_match();
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::RESTING_WORM).used == 1);

    entity.x = px(1001);
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::WORM_OFF_MAP).used == 1);

    entity.speed_x = Fixed::from_raw(1);
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::MOVING_WORM).used == 1);

    entity.state = std::to_underlying(WormState::DROWNING);
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::DROWNING_WORM).used == 1);
}

TEST_CASE("the worm whose turn it is is this machine's or another's", "[camera]") {
    TestMatch match = camera_match();
    Worm& worm = match.worm(1, 1);
    worm.block.has_turn = 1;
    match.state.settings.local_player = match.state.settings.roster[0].player;
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::TURN_WORM).used == 1);
    CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 0);

    match.state.transient.sync.replaying = 1;
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 1);

    clear_focus(match.state);
    match.state.transient.sync.replaying = 0;
    match.state.settings.local_player = 12;
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 1);

    for (const std::uint32_t team : {0U, 7U}) {
        clear_focus(match.state);
        worm.block.team = team;
        record_worm_focus(match.state, worm);
        CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 1);
    }
}

TEST_CASE("a worm too high or too low is not followed", "[camera]") {
    TestMatch match = camera_match();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.y = px(500);
    record_worm_focus(match.state, worm);
    worm.entity.block.y = px(-10000);
    record_worm_focus(match.state, worm);
    CHECK(match.state.transient.camera_focus == CameraFocus{});
    worm.entity.block.y = px(-9999);
    record_worm_focus(match.state, worm);
    CHECK(box_of(match.state, FocusReason::WORM_OFF_MAP).used == 1);
}

TEST_CASE("a weapon's reason is where it is", "[camera]") {
    TestMatch match = camera_match();
    record_weapon_focus(match.state, px(10), px(10), false);
    CHECK(box_of(match.state, FocusReason::WEAPON).used == 1);
    record_weapon_focus(match.state, px(10), px(-1), false);
    CHECK(box_of(match.state, FocusReason::WEAPON_OFF_MAP).used == 1);
    record_weapon_focus(match.state, px(-1), px(10), true);
    CHECK(box_of(match.state, FocusReason::SUNK_WEAPON).used == 1);
}
