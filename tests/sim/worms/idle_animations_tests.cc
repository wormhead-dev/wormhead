// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/animation.hh>
#include <worms/idle_animations.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestMatch;
using wh::sim::testing::time_sprites;

namespace {

// Worm 1 of team 1 playing `glyph` at `value`, nothing queued.
Worm& playing(TestMatch& match, std::int32_t glyph, std::int32_t value = 0) {
    Worm& worm = match.worm(1, 1);
    worm.animation = {};
    worm.animation.glyph = glyph;
    worm.animation.value = value;
    return worm;
}

void pick(TestMatch& match) { pick_idle_animation(match.worm(1, 1), match.state); }

void keep(TestMatch& match) { keep_idle_animation(match.worm(1, 1), match.state); }

std::array<std::uint8_t, sizeof(AnimationBlock)> bytes(const AnimationBlock& animation) {
    return std::bit_cast<std::array<std::uint8_t, sizeof(AnimationBlock)>>(animation);
}

std::uint32_t after_draws(int draws) {
    wh::math::MatchRandom random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(0);
    }

    return random.state();
}

// Two entity handles in use: slot 5 the newest, the worm's slot 7 one older.
void hold_handles(TestMatch& match) {
    HandleRegistry& registry = match.state.data.handles;
    registry.next_handle = 2;
    registry.slot_to_handle[0] = 5;
    registry.slot_to_handle[1] = 7;
    registry.handle_to_slot[5] = 0;
    registry.handle_to_slot[7] = 1;
    match.worm(1, 1).block.handle_slot = 7;
}

bool camera_on_worm(const TestMatch& match) {
    const HandleRegistry& registry = match.state.data.handles;
    return registry.handle_to_slot[7] == 0 && registry.handle_to_slot[5] == 1;
}

// A fidget is due: the idle animation is in the last tenth of its frame.
constexpr std::int32_t FRAME_END = 0xF000;

}  // namespace

TEST_CASE("a worm stands in its health's idle animation", "[idle animations]") {
    TestMatch match({1});
    const IdleAnimations healthy = idle_animations(match.worm(1, 1), match.state);
    CHECK(healthy.main == 185);
    CHECK(healthy.alternate == 0);
    match.record(1, 1).health = 30;
    CHECK(idle_animations(match.worm(1, 1), match.state).main == 185);
    match.record(1, 1).health = 29;
    CHECK(idle_animations(match.worm(1, 1), match.state).main == 188);
}

TEST_CASE("a poisoned worm idles sick", "[idle animations]") {
    TestMatch match({1});
    match.worm(1, 1).block.poison = 1;
    const IdleAnimations sick = idle_animations(match.worm(1, 1), match.state);
    CHECK(sick.main == 179);
    CHECK(sick.alternate == 301);
}

TEST_CASE("a passive team's worm stands in its team's own sprites", "[idle animations]") {
    TestMatch match({1});
    match.state.settings.roster[0].passive = 1;
    match.state.settings.roster[0].speech_bank = 7;
    // Before the poison.
    match.worm(1, 1).block.poison = 1;
    const IdleAnimations passive = idle_animations(match.worm(1, 1), match.state);
    CHECK(passive.main == 252);
    CHECK(passive.alternate == 458);
}

TEST_CASE("a beaten team's worm stands beaten", "[idle animations]") {
    TestMatch match({1});
    match.state.data.teams.teams[0].eliminated = 1;
    // Before the team's own sprites.
    match.state.settings.roster[0].passive = 1;
    const IdleAnimations beaten = idle_animations(match.worm(1, 1), match.state);
    CHECK(beaten.main == 242);
    CHECK(beaten.alternate == 448);
}

TEST_CASE("a celebrating worm cheers before anything else", "[idle animations]") {
    TestMatch match({1});
    match.worm(1, 1).block.celebrating = 1;
    match.state.data.teams.teams[0].eliminated = 1;
    const IdleAnimations cheering = idle_animations(match.worm(1, 1), match.state);
    CHECK(cheering.main == 241);
    CHECK(cheering.alternate == 0);
}

TEST_CASE("an idle worm now and then fidgets, drawn by weight", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    hold_handles(match);
    Worm& worm = playing(match, 185, FRAME_END);
    pick(match);
    // From 0 on frame 0 the first draw, 0x3C6EF35F, sets the cooldown to
    // 0xF35F % 100 + 200; the second, 0x47502932, rolls 0x5029, which falls
    // in the third share of the weights (50 + 20 + 50 of 325): fidget 0xC5.
    CHECK(worm.block.idle_animation_cooldown == 203);
    CHECK(match.state.data.random.match_random == 0x47502932u);
    CHECK(worm.animation.glyph == 185);
    CHECK(worm.animation.queue[0].glyph == 0xC5);
    CHECK(worm.animation.queue[1].glyph == 185);
    CHECK(worm.animation.tail == 2);
    CHECK(camera_on_worm(match));
}

TEST_CASE("a worm hit by explosions shows how hard", "[idle animations]") {
    struct Hits {
        std::int32_t hits;
        std::int32_t fidget;
    };

    for (const Hits& entry : {Hits{10, 0xE5}, Hits{25, 0xE5}, Hits{26, 0xCE}}) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = playing(match, 185, FRAME_END);
        worm.block.recent_hits = entry.hits;
        pick(match);
        CAPTURE(entry.hits);
        CHECK(worm.animation.queue[0].glyph == entry.fidget);
        CHECK(worm.block.recent_hits == 0);
        CHECK(match.state.data.random.match_random == after_draws(2));
    }
}

TEST_CASE("a poisoned worm yawns, and the yawn draws its sound", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 179, FRAME_END);
    worm.block.poison = 1;
    pick(match);
    CHECK(worm.animation.queue[0].glyph == 0xB6);
    CHECK(worm.animation.queue[1].glyph == 179);
    CHECK(match.state.data.random.match_random == after_draws(3));
}

TEST_CASE("a worm with no fidget to play draws its roll all the same", "[idle animations]") {
    // 179 without the poison that chose it, and the weak worm's 188.
    for (const std::int32_t glyph : {179, 188}) {
        TestMatch match({1});
        time_sprites(match.state);
        const Worm& worm = playing(match, glyph, FRAME_END);
        pick(match);
        CAPTURE(glyph);
        CHECK(worm.block.idle_animation_cooldown == 203);
        CHECK(match.state.data.random.match_random == after_draws(2));
        CHECK(worm.animation.tail == 0);
    }
}

TEST_CASE("a fidget waits for its cooldown", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 185, FRAME_END);
    worm.block.idle_animation_cooldown = 3;
    pick(match);
    CHECK(worm.block.idle_animation_cooldown == 2);
    CHECK(match.state.data.random.match_random == 0u);
    CHECK(worm.animation.tail == 0);
}

TEST_CASE("a fidget starts only in the last tenth of a frame", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    const Worm& worm = playing(match, 185, 0xE666);
    pick(match);
    CHECK(match.state.data.random.match_random == 0u);
    playing(match, 185, 0xE667);
    pick(match);
    CHECK(worm.animation.tail == 2);
}

TEST_CASE("a worm with its turn, moving or in another animation does not fidget", "[idle animations]") {
    struct Case {
        std::uint32_t has_turn;
        std::uint32_t turn_ending;
        WormState state;
        std::int32_t glyph;
    };

    const std::array cases{Case{1, 0, WormState::IDLE, 185}, Case{0, 1, WormState::IDLE, 185},
                           Case{0, 0, WormState::WALKING, 185}, Case{0, 0, WormState::IDLE, 148}};
    for (const Case& entry : cases) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = playing(match, entry.glyph, FRAME_END);
        worm.block.has_turn = entry.has_turn;
        worm.block.turn_ending = entry.turn_ending;
        worm.entity.block.state = std::to_underlying(entry.state);
        pick(match);
        CAPTURE(entry.has_turn, entry.turn_ending, entry.state, entry.glyph);
        CHECK(match.state.data.random.match_random == 0u);
        CHECK(worm.block.idle_animation_cooldown == 0);
    }

    // State IDLE_BLOCKED counts as idle.
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 185, FRAME_END);
    worm.entity.block.state = std::to_underlying(WormState::IDLE_BLOCKED);
    pick(match);
    CHECK(worm.animation.tail == 2);
}

TEST_CASE("a worm in its idle animation or its alternate keeps it", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 185, 0x4000);
    const auto healthy = bytes(worm.animation);
    keep(match);
    CHECK(bytes(worm.animation) == healthy);
    worm.block.poison = 1;

    for (const std::int32_t glyph : {301, 179}) {
        playing(match, glyph, 0x4000);
        const auto sick = bytes(worm.animation);
        keep(match);
        CAPTURE(glyph);
        CHECK(bytes(worm.animation) == sick);
    }
}

TEST_CASE("an idle version gives way to the worm's own idle animation once it has played", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    // 0x8001DB: the idle version of 478.
    Worm& worm = playing(match, 0x8001DB, 0xFFFF);
    keep(match);
    CHECK(worm.animation.tail == 0);
    playing(match, 0x8001DB, 0x10000);
    keep(match);
    CHECK(worm.animation.glyph == 0x8001DB);
    CHECK(worm.animation.queue[0].glyph == 185);
}

TEST_CASE("the idle versions of logic version 95 count from that version", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    // 0x80012D: the idle version of 179, the cure's animation.
    match.state.settings.logic_version = 95;
    Worm& worm = playing(match, 0x80012D, 0x10000);
    keep(match);
    CHECK(worm.animation.glyph == 0x80012D);
    CHECK(worm.animation.queue[0].glyph == 185);
    // Before, it is any animation: replaced at once.
    match.state.settings.logic_version = 94;
    playing(match, 0x80012D, 0x10000);
    keep(match);
    CHECK(worm.animation.glyph == 185);
}

TEST_CASE("a weapon's animation is centred, then replaced by its idle version", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    // 516 and its idle version 0x8001EE.
    Worm& worm = playing(match, 516, 0x8000);
    keep(match);
    CHECK(worm.animation.queue[0].glyph == 0x8001EE);
    // Close to the middle it snaps there.
    playing(match, 516, 0x8100);
    keep(match);
    CHECK(worm.animation.value == 0x8000);
    CHECK(worm.animation.tail == 0);
    // Further out it moves 0.7 of the way: 0x2000 * 0xB333 >> 16, plus 0x2666.
    playing(match, 516, 0x2000);
    keep(match);
    CHECK(worm.animation.value == 15564);
    // A moving animation is not set.
    playing(match, 516, 0x2000);
    worm.animation.speed = 5;
    keep(match);
    CHECK(worm.animation.value == 0x2000);
}

TEST_CASE("an animation with an idle version of its own plays out", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    const Worm& worm = playing(match, 478, 0x4000);
    const auto treading = bytes(worm.animation);
    keep(match);
    CHECK(bytes(worm.animation) == treading);
    // 179's idle version counts from logic version 95; before, 179 is
    // replaced like any other.
    match.state.settings.logic_version = 95;
    playing(match, 179, 0x4000);
    const auto sick = bytes(worm.animation);
    keep(match);
    CHECK(bytes(worm.animation) == sick);
    match.state.settings.logic_version = 94;
    playing(match, 179, 0x4000);
    keep(match);
    CHECK(worm.animation.glyph == 185);
}

TEST_CASE("a fidget plays out", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);

    for (const std::int32_t glyph : {182, 191, 194, 197, 200, 203, 206, 209, 212, 215, 218, 226, 229, 232, 235, 238}) {
        const Worm& worm = playing(match, glyph, 0x4000);
        const auto fidget = bytes(worm.animation);
        keep(match);
        CAPTURE(glyph);
        CHECK(bytes(worm.animation) == fidget);
    }
}

TEST_CASE("anything else gives way to the idle animation, the alternate first", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 148, 0x4000);
    keep(match);
    CHECK(worm.animation.glyph == 185);
    CHECK(worm.animation.value == 0);
    CHECK(worm.animation.tail == 1);
    worm.block.poison = 1;
    playing(match, 148, 0x4000);
    keep(match);
    CHECK(worm.animation.glyph == 301);
    CHECK(worm.animation.queue[1].glyph == 179);
}

TEST_CASE("a worm stopping in an animation with an idle version plays it", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 478, 0x4000);
    play_idle_version(worm, 478, match.state);
    CHECK(worm.animation.glyph == 0x8001DB);
    CHECK(worm.animation.value == 0);
}

TEST_CASE("a weapon's animation is left to be centred when the worm stops", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 516, 0x4000);
    const auto before = bytes(worm.animation);
    play_idle_version(worm, 516, match.state);
    CHECK(bytes(worm.animation) == before);
}

TEST_CASE("the idle version of the cure plays from logic version 95", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    match.state.settings.logic_version = 94;
    Worm& worm = playing(match, 179, 0x4000);
    const auto before = bytes(worm.animation);
    play_idle_version(worm, 179, match.state);
    CHECK(bytes(worm.animation) == before);
    match.state.settings.logic_version = 95;
    play_idle_version(worm, 179, match.state);
    CHECK(worm.animation.glyph == 0x80012D);
    // The cure's key plays four times as fast.
    CHECK(worm.animation.speed == 0x40000);
}

TEST_CASE("an animation without an idle version is left as it is", "[idle animations]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = playing(match, 148, 0x4000);
    const auto before = bytes(worm.animation);
    play_idle_version(worm, 148, match.state);
    CHECK(bytes(worm.animation) == before);
}
