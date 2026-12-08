// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds a team tells: its turn's opening line, a freed weapon's chime,
// the worm switch and the ready countdown's ticks.
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace wh::sim;
using wh::ids::EffectSample;
using wh::ids::Sound;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using wh::sim::testing::TestMatch;

namespace {

void send(TestMatch& match, std::uint32_t team, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.teams[team - 1], Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

Sound line(std::uint8_t team, SpeechCategory said) { return SpeechLine{.team = team, .line = said}; }

std::vector<SoundQueued> take_queued(TestMatch& match) {
    std::vector<SoundQueued> queued = match.events.told<SoundQueued>();
    match.events.events.clear();
    return queued;
}

}  // namespace

TEST_CASE("a turn opens with the team's yes sir, heard from its worm", "[team sound]") {
    TestMatch match({1});
    send(match, 1, MessageId::TURN_STARTS, {1});
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == line(1, SpeechCategory::YES_SIR));
    CHECK(started[0].priority == 3);
    CHECK(started[0].volume.raw() == 0x10000);
    CHECK(started[0].slot == NO_SLOT);
    CHECK(started[0].source == SoundSource{.from = Heard::OBJECT,
                                           .x = match.worm(1, 1).entity.block.x,
                                           .y = match.worm(1, 1).entity.block.y,
                                           .object = match.worm_id(1, 1)});
}

TEST_CASE("a worm waiting far above the map to be placed is answered from the cursor", "[team sound]") {
    for (const std::int32_t height : {-10000, -10001}) {
        TestMatch match({1});
        match.worm(1, 1).entity.block.y = Fixed::from_int(height);
        match.state.transient.cursor = {.x = Fixed::from_int(300), .y = Fixed::from_int(-40)};
        send(match, 1, MessageId::TURN_STARTS, {1});
        const auto started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == 1);
        // Where the cursor is as the line is said.
        CHECK(started[0].source ==
              SoundSource{.from = Heard::CURSOR, .x = Fixed::from_int(300), .y = Fixed::from_int(-40)});
    }
}

TEST_CASE("a freed weapon chimes and the team says drop, from its worm, instead of yes sir", "[team sound]") {
    TestMatch match({1});
    match.state.data.alliance_turns[0] = 1;
    match.state.data.teams.inventories[0].flags[5] = 1;
    match.state.data.teams.inventories[0].counts[5] = 1;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(match.events.told<SoundStarted>().empty());
    const auto queued = take_queued(match);
    REQUIRE(queued.size() == 2);
    CHECK(queued[0].sound == Sound{EffectSample::COLLECT});
    CHECK(queued[1].sound == line(1, SpeechCategory::DROP));

    for (const SoundQueued& sound : queued) {
        CHECK(sound.priority == 8);
        CHECK(sound.source.from == Heard::OBJECT);
        CHECK(sound.source.object == match.worm_id(1, 1));
    }
}

TEST_CASE("before logic version 35 a freed weapon's collect line plays at once, and yes sir follows", "[team sound]") {
    TestMatch match({1});
    match.state.settings.logic_version = 34;
    match.team(1).block.turns_taken = 1;
    match.state.data.teams.inventories[0].flags[5] = 1;
    send(match, 1, MessageId::TURN_STARTS, {1});
    const auto started = match.events.told<SoundStarted>();
    CHECK(take_queued(match).empty());
    REQUIRE(started.size() == 2);
    CHECK(started[0].sound == line(1, SpeechCategory::COLLECT));
    CHECK(started[0].source.from == Heard::SCREEN);
    CHECK(started[0].priority == 8);
    CHECK(started[0].slot == NO_SLOT);
    CHECK(started[1].sound == line(1, SpeechCategory::YES_SIR));
}

TEST_CASE("switching worms during the turn selects with a sound", "[team sound]") {
    TestMatch match({2});
    match.team(1).block.has_turn = 1;
    send(match, 1, MessageId::SWITCH_WORM, {1, 2});
    const auto queued = take_queued(match);
    REQUIRE(queued.size() == 1);
    CHECK(queued[0] == SoundQueued{.sound = EffectSample::WORM_SELECT,
                                   .priority = 8,
                                   .pitch = Fixed::from_raw(0x10000),
                                   .volume = Fixed::from_raw(0x10000),
                                   .source = {}});
    // Outside the turn, nothing.
    TestMatch idle({2});
    send(idle, 1, MessageId::SWITCH_WORM, {1, 2});
    CHECK(take_queued(idle).empty());
}

TEST_CASE("the ready countdown ticks each of its last three seconds a little higher, and its end", "[team sound]") {
    TestMatch match({0});
    Team& team = match.team(1);
    team.block.ready_countdown_ms = 3020;
    team.block.previous_ready_countdown_ms = 3020;
    send(match, 1, MessageId::FRAME);
    CHECK(take_queued(match).empty());
    send(match, 1, MessageId::FRAME);
    auto ticks = take_queued(match);
    REQUIRE(ticks.size() == 1);
    CHECK(ticks[0].sound == Sound{EffectSample::PAUSE_TICK});
    CHECK(ticks[0].priority == 8);
    CHECK(ticks[0].pitch.raw() == 0x13333 - 0x30000 / 24);
    send(match, 1, MessageId::FRAME);
    CHECK(take_queued(match).empty());
    team.block.ready_countdown_ms = 20;
    send(match, 1, MessageId::FRAME);
    ticks = take_queued(match);
    REQUIRE(ticks.size() == 1);
    CHECK(ticks[0].pitch.raw() == 0x13333);
    // Earlier than the last three seconds, nothing.
    team.block.ready_countdown_ms = 5000;
    team.block.previous_ready_countdown_ms = 6000;
    send(match, 1, MessageId::FRAME);
    CHECK(take_queued(match).empty());
}

TEST_CASE("a played recording ticks no ready countdown", "[team sound]") {
    TestMatch match({0});
    match.state.settings.plays_recording = true;
    match.team(1).block.ready_countdown_ms = 20;
    send(match, 1, MessageId::FRAME);
    CHECK(take_queued(match).empty());
}
