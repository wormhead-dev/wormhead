// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's sounds: the cues it tells where WA.exe calls its sound system,
// with its slot, its source and the line or effect.
#include <manager/manager_sound.hh>
#include <worms/worm.hh>
#include <worms/worm_physics.hh>
#include <worms/worm_sound.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;

namespace {

void enter(TestMatch& match, WormState state) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { set_state(worm, state, delivery); });
}

std::vector<SoundStarted> started(const TestMatch& match) { return match.events.told<SoundStarted>(); }

}  // namespace

TEST_CASE("a worm's voice follows the worm in its voice slot", "[worm sound]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.x = Fixed::from_int(40);
    worm.entity.block.y = Fixed::from_int(-7);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        restart_voice(worm, delivery, EffectSample::WORM_POP, 0x8000, 5);
    });
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::WORM_POP});
    CHECK(told[0].volume.raw() == 0x8000);
    CHECK(told[0].priority == 5);
    CHECK_FALSE(told[0].loop);
    CHECK(told[0].source == SoundSource{.from = Heard::OBJECT,
                                        .x = Fixed::from_int(40),
                                        .y = Fixed::from_int(-7),
                                        .object = match.worm_id(1, 1)});
    CHECK(told[0].slot == worm_slot(match.worm_id(1, 1), WormSound::VOICE));
}

TEST_CASE("a worm popping far above the map is heard from its target point", "[worm sound]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.y = Fixed::from_int(-10000);
    worm.block.target_x = 0x10000 * 12;
    worm.block.target_y = 0x10000 * 34;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        restart_voice(worm, delivery, EffectSample::WORM_POP, 0x10000, 3);
        restart_voice(worm, delivery, EffectSample::WORM_LANDING, 0x10000, 3);
    });
    const auto told = started(match);
    REQUIRE(told.size() == 2);
    CHECK(told[0].source ==
          SoundSource{.from = Heard::POINT, .x = Fixed::from_int(12), .y = Fixed::from_int(34), .object = NO_OBJECT});
    CHECK(told[1].source.from == Heard::OBJECT);
}

TEST_CASE("a team's line is told by the worm's team", "[worm sound]") {
    TestMatch match({1, 1});
    CHECK(team_line(match.worm(2, 1), SpeechCategory::OW2) ==
          wh::ids::Sound{SpeechLine{.team = 2, .line = SpeechCategory::OW2}});
}

TEST_CASE("entering and leaving the water are heard", "[worm sound]") {
    TestMatch match({1});
    enter(match, WormState::SWIMMING);
    enter(match, WormState::IDLE);
    const auto told = started(match);
    REQUIRE(told.size() == 2);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::FREEZE});
    CHECK(told[1].sound == wh::ids::Sound{EffectSample::UN_FREEZE});
}

TEST_CASE("a jump says the team's jump line, or springs on a backflip", "[worm sound]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.jump_direction = 1;
    enter(match, WormState::JUMPING);
    worm.block.jump_direction = 0;
    enter(match, WormState::JUMPING);
    worm.block.backflip = 1;
    enter(match, WormState::JUMPING);
    const auto told = started(match);
    REQUIRE(told.size() == 3);
    CHECK(told[0].sound == wh::ids::Sound{SpeechLine{.team = 1, .line = SpeechCategory::JUMP1}});
    CHECK(told[1].sound == wh::ids::Sound{SpeechLine{.team = 1, .line = SpeechCategory::JUMP2}});
    CHECK(told[2].sound == wh::ids::Sound{EffectSample::WORM_SPRING});
}

TEST_CASE("a landing is as loud as the fall was fast", "[worm sound]") {
    TestMatch match({1});
    match.worm(1, 1).entity.block.speed_y = Fixed::from_raw(-0x40000);
    enter(match, WormState::LANDING);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::WORM_LANDING});
    CHECK(told[0].volume.raw() == 0x8000);
}

TEST_CASE("a hard landing twangs, picked by the match's draw", "[worm sound]") {
    TestMatch match({1});
    match.worm(1, 1).block.hard_landing = 1;
    enter(match, WormState::LANDING_HARD);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    const auto* effect = std::get_if<EffectSample>(&told[0].sound);
    REQUIRE(effect != nullptr);
    CHECK(*effect >= EffectSample::TWANG1);
    CHECK(*effect <= EffectSample::TWANG6);
}

namespace {

// Every glyph timed: queued, each plays at once.
void time_all_sprites(MatchState& state) {
    for (auto& timing : state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }
}

// Message FRAME for the worm, on a map 1000 pixels wide.
void run_frame(TestMatch& match) {
    match.state.setup.map_width = 1000;
    match.state.setup.map_right = Fixed::from_int(1000);
    match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FRAME});
}

void hit(TestMatch& match, ObjectId other, HitSide direction) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { worm_confirm_hit(worm, other, direction, delivery); });
}

}  // namespace

TEST_CASE("each frame holds the jet pack's loops and lets the worm's sounds go", "[worm sound]") {
    TestMatch match({1});
    time_all_sprites(match.state);
    match.worm(1, 1).block.thrust_x = 0x8000;
    run_frame(match);
    const auto held = match.events.told<SoundHeld>();
    REQUIRE(held.size() == 2);
    CHECK(held[0].sound == wh::ids::Sound{EffectSample::JET_PACK_LOOP2});
    CHECK(held[0].volume.raw() == 0x8000);
    CHECK(held[0].slot == worm_slot(match.worm_id(1, 1), WormSound::THRUST_LOW));
    CHECK(held[1].sound == wh::ids::Sound{EffectSample::JET_PACK_LOOP1});
    CHECK(held[1].volume.raw() == 0);
    // Standing without a weapon, its action sound stops outright; its own
    // sound, its voice and the match's home-run jingle go once they finish.
    CHECK(match.events.told<SoundStopped>() ==
          std::vector{SoundStopped{.slot = worm_slot(match.worm_id(1, 1), WormSound::ACTION)}});
    CHECK(match.events.told<SoundSlotReleased>() ==
          std::vector{SoundSlotReleased{.slot = worm_slot(match.worm_id(1, 1), WormSound::OWN)},
                      SoundSlotReleased{.slot = worm_slot(match.worm_id(1, 1), WormSound::VOICE)},
                      SoundSlotReleased{.slot = manager_slot(match.state.objects.root(), ManagerSound::HOME_RUN)}});
}

TEST_CASE("a worm with a weapon out lets its action sound finish", "[worm sound]") {
    TestMatch match({1});
    time_all_sprites(match.state);
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::CHARGING);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        release_worm_sounds(match.worm(1, 1), delivery);
        stop_worm_sounds(delivery);
    });
    const auto released = match.events.told<SoundSlotReleased>();
    REQUIRE(released.size() == 2);
    CHECK(released[0].slot == worm_slot(match.worm_id(1, 1), WormSound::ACTION));
    // Destroyed, every sound it keeps stops, its own last.
    const auto stopped = match.events.told<SoundStopped>();
    REQUIRE(stopped.size() == 5);
    CHECK(stopped.back().slot == worm_slot(match.worm_id(1, 1), WormSound::OWN));
}

TEST_CASE("a sick worm idling out of its turn coughs", "[worm sound]") {
    TestMatch match({1});
    time_all_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.poison = 1;
    worm.animation = {};
    worm.animation.glyph = 179;
    worm.animation.value = 0xF000;
    worm.animation.divisor = 1;
    run_frame(match);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    const auto* effect = std::get_if<EffectSample>(&told[0].sound);
    REQUIRE(effect != nullptr);
    CHECK(*effect >= EffectSample::COUGH1);
    CHECK(*effect <= EffectSample::COUGH6);
}

TEST_CASE("a frozen worm knocks on what it hits unless an earthquake shakes the map", "[worm sound]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    worm.entity.block.speed_x = Fixed::from_raw(0x20000);
    worm.entity.block.speed_y = Fixed::from_raw(-0x20000);
    match.state.data.random.quake_shake = 8;
    hit(match, match.landscape, HitSide::DOWN);
    CHECK(started(match).empty());
    match.state.data.random.quake_shake = 0;
    worm.entity.block.speed_x = Fixed::from_raw(0x20000);  // the first hit stopped it
    worm.entity.block.speed_y = Fixed::from_raw(-0x20000);
    hit(match, match.landscape, HitSide::DOWN);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::FROZEN_WORM_IMPACT});
    CHECK(told[0].volume.raw() == 0x10000);
    CHECK(told[0].slot == worm_slot(match.worm_id(1, 1), WormSound::OWN));
}

TEST_CASE("a jet pack thuds into things a tenth as loud as its speed", "[worm sound]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::JET_PACK);
    worm.entity.block.speed_x = Fixed::from_raw(0x50000);
    worm.entity.block.speed_y = Fixed::from_raw(0x50000);
    hit(match, match.landscape, HitSide::LEFT);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::WORM_LANDING});
    CHECK(told[0].volume.raw() == 0x10000);
}

TEST_CASE("a worm past the map's side cries out once", "[worm sound]") {
    TestMatch match({1});
    time_all_sprites(match.state);
    match.worm(1, 1).entity.block.x = Fixed::from_int(2000);
    run_frame(match);
    run_frame(match);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{SpeechLine{.team = 1, .line = SpeechCategory::NOOO}});
}

TEST_CASE("under the scheme's bounce a worm thuds, which /boing can silence", "[worm sound]") {
    TestMatch match({1});
    match.state.settings.bounce = 0x8000;
    match.state.settings.emulation_bucket = 2;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FLYING);
    worm.entity.block.speed_y = Fixed::from_raw(0x40000);
    hit(match, match.landscape, HitSide::DOWN);
    const auto told = started(match);
    REQUIRE(told.size() == 1);
    CHECK(told[0].sound == wh::ids::Sound{EffectSample::BANANA_IMPACT});
    CHECK(told[0].boing);
    CHECK(told[0].volume.raw() == 0x10000);
}
