// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's sounds: the end-of-step queue on the screen, a team's lines,
// the turn timer's tick and the nearest other team.
#include <manager/manager_sound.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <vector>

using namespace wh::sim;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using wh::sim::testing::TestMatch;

namespace {

template <typename F>
std::vector<SoundQueued> queued_by(TestMatch& match, const F& f) {
    match.call(match.root, [&](auto&, MatchDelivery& delivery) { f(delivery); });
    return match.events.told<SoundQueued>();
}

}  // namespace

TEST_CASE("the manager queues its sounds on the screen at priority 8", "[manager sound]") {
    TestMatch match({1});
    const auto queued = queued_by(match, [](MatchDelivery& delivery) {
        queue_screen_sound(delivery, EffectSample::START_ROUND);
        queue_screen_sound(delivery, EffectSample::TEAM_BOUNCE, 5, 0x8000, 0x4000);
        queue_team_line(delivery, 2, SpeechCategory::HURRY);
    });
    REQUIRE(queued.size() == 3);
    CHECK(queued[0] == SoundQueued{.sound = EffectSample::START_ROUND,
                                   .priority = 8,
                                   .pitch = Fixed::from_raw(0x10000),
                                   .volume = Fixed::from_raw(0x10000),
                                   .source = {}});
    CHECK(queued[1].priority == 5);
    CHECK(queued[1].pitch.raw() == 0x8000);
    CHECK(queued[1].volume.raw() == 0x4000);
    CHECK(queued[2].sound == wh::ids::Sound{SpeechLine{.team = 2, .line = SpeechCategory::HURRY}});
    CHECK(queued[2].source.from == Heard::SCREEN);
}

TEST_CASE("the turn timer's tick drops a twentieth for each second left", "[manager sound]") {
    TestMatch match({1});
    const auto queued = queued_by(match, [](MatchDelivery& delivery) {
        queue_countdown_tick(delivery, 0);
        queue_countdown_tick(delivery, 5);
    });
    REQUIRE(queued.size() == 2);
    CHECK(queued[0].sound == wh::ids::Sound{EffectSample::TIMER_TICK});
    CHECK(queued[0].pitch.raw() == 0x10000);
    CHECK(queued[1].pitch.raw() == 0x10000 - 0x50000 / 20);
}

TEST_CASE("the nearest other team is the team of the nearest standing worm", "[manager sound]") {
    // Worms stand at x = 100 * team + 30 * slot, y = 500.
    TestMatch match({2, 1, 1});
    const Fixed y = Fixed::from_int(500);
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(130), y) == 2);
    CHECK(nearest_other_team(match.state, 2, Fixed::from_int(230), y) == 1);
    CHECK(nearest_other_team(match.state, 3, Fixed::from_int(330), y) == 2);
    // The distance adds both axes' distances.
    match.worm(3, 1).entity.block.y = Fixed::from_int(400);
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(280), y) == 2);
    // A tie goes to the first in the world's list.
    match.worm(3, 1).entity.block.y = y;
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(280), y) == 2);
}

TEST_CASE("only other teams' standing worms count, and none gives the team itself", "[manager sound]") {
    TestMatch match({1, 1, 1});
    const Fixed y = Fixed::from_int(500);
    match.worm(2, 1).entity.block.layer = Layer::SWIMMING_WORMS;
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(230), y) == 3);
    match.state.objects.remove(match.worm_id(3, 1));
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(230), y) == 0);
    CHECK(nearest_other_team_or(match.state, 1, Fixed::from_int(230), y) == 1);
    match.state.objects.sweep();
    CHECK(nearest_other_team_or(match.state, 1, Fixed::from_int(230), y) == 1);
    match.worm(2, 1).entity.block.layer = Layer::STANDING_WORMS;
    CHECK(nearest_other_team_or(match.state, 1, Fixed::from_int(230), y) == 2);
}

TEST_CASE("the first standing worm counts even when its team is numbered 0", "[manager sound]") {
    TestMatch match({1, 1, 1});
    match.worm(2, 1).block.team = 0;
    // Team 0's worm is nearest but leaves the pick open: the next worm found
    // takes it whatever its distance.
    CHECK(nearest_other_team(match.state, 1, Fixed::from_int(230), Fixed::from_int(500)) == 3);
}
