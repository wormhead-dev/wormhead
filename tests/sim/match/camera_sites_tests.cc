// SPDX-License-Identifier: GPL-3.0-or-later
// Where the match moves the camera's boxes: the worms' keys and
// turns, a drowning worm, the team's cursor and the steps.
#include <match/camera.hh>
#include <worms/worm.hh>

#include <wh/sim/events/camera.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::time_sprites;

namespace {

void send(TestMatch& match, ObjectId target, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(target, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

const FocusBox& box_of(const MatchState& match, FocusReason reason) {
    return match.transient.camera_focus.by_reason.at(static_cast<std::size_t>(reason));
}

// Team 1's idle worm at (100, 200) with its turn, the map wide enough for it.
TestMatch worm_match() {
    TestMatch match({1});
    time_sprites(match.state);
    match.state.setup.map_right = Fixed::from_int(1000);
    match.state.data.frame.lowest_spawn_y = 500;
    match.state.settings.local_player = 12;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.x = Fixed::from_int(100);
    worm.entity.block.y = Fixed::from_int(200);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.has_turn = 1;
    return match;
}

bool set_on_worm(const MatchState& match) {
    const FocusBox& set = match.transient.camera_focus.set;
    return set.used == 1 && set.left == Fixed::from_int(100) && set.top == Fixed::from_int(200);
}

}  // namespace

TEST_CASE("a movement key looks at its worm", "[camera]") {
    TestMatch match = worm_match();
    send(match, match.worm_id(1, 1), MessageId::FACE_LEFT);
    CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 1);
    // The fire key does not.
    clear_focus(match.state);
    send(match, match.worm_id(1, 1), MessageId::FIRE_RELEASED);
    CHECK(box_of(match.state, FocusReason::OTHER_TURN_WORM).used == 0);
}

TEST_CASE("a worm's turn and its freedom set the camera on it, but not with the Bridge Kit", "[camera]") {
    TestMatch match = worm_match();
    send(match, match.worm_id(1, 1), MessageId::TURN_STARTS);
    CHECK(set_on_worm(match.state));

    match.state.transient.camera_focus = {};
    send(match, match.worm_id(1, 1), MessageId::WORM_FREE);
    CHECK(set_on_worm(match.state));

    match.state.transient.camera_focus = {};
    match.worm(1, 1).block.weapon = static_cast<std::uint32_t>(Weapon::BRIDGEKIT);
    send(match, match.worm_id(1, 1), MessageId::WORM_FREE);
    CHECK(match.state.transient.camera_focus.set.used == 0);
}

TEST_CASE("a celebrating worm is looked at, unless it waits to be placed", "[camera]") {
    TestMatch match = worm_match();
    send(match, match.worm_id(1, 1), MessageId::CELEBRATE);
    CHECK(set_on_worm(match.state));

    match.state.transient.camera_focus = {};
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::AWAITING_SPAWN);
    send(match, match.worm_id(1, 1), MessageId::CELEBRATE);
    CHECK(match.state.transient.camera_focus.set.used == 0);
}

TEST_CASE("a turn's end and a drowning clear the camera's boxes", "[camera]") {
    TestMatch match = worm_match();
    send(match, match.worm_id(1, 1), MessageId::TURN_ENDS);
    CHECK(match.events.told<CameraFocusReset>() == std::vector{CameraFocusReset{.level = ALL_FOCUS_REASONS}});

    TestMatch drowning = worm_match();
    drowning.call(drowning.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        set_state(drowning.worm(1, 1), WormState::DROWNING, delivery);
    });
    CHECK(drowning.events.told<CameraFocusReset>() ==
          std::vector{CameraFocusReset{.level = std::to_underlying(FocusReason::DROWNING_WORM)}});
}

TEST_CASE("the team's aim puts the cursor where the camera looks the next frame", "[camera]") {
    TestMatch match = worm_match();
    send(match, match.teams[0], MessageId::AIM_POSITION, {1, 30, 40});
    CHECK(match.team(1).transient.aim_shown == 1);
    CHECK(box_of(match.state, FocusReason::CURSOR).used == 0);
    send(match, match.teams[0], MessageId::FRAME);
    CHECK(match.team(1).transient.aim_shown == 0);
    CHECK(box_of(match.state, FocusReason::CURSOR) == FocusBox{.used = 1,
                                                               .left = Fixed::from_int(30),
                                                               .top = Fixed::from_int(40),
                                                               .right = Fixed::from_int(30),
                                                               .bottom = Fixed::from_int(40)});
    // Another team's aim is not this team's.
    send(match, match.teams[0], MessageId::AIM_POSITION, {2, 30, 40});
    CHECK(match.team(1).transient.aim_shown == 0);
}
