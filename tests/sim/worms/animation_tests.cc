// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/animation.hh>

#include <wh/sim/state/match_state.hh>

#include <support/match_checks.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>

using namespace wh::sim;
using wh::sim::testing::noted;

namespace {

constexpr GlyphTiming ONE_FRAME_A_SECOND{.speed = 0x10000, .wraps = 1, .divisor = 1};

}  // namespace

TEST_CASE("a sprite queued on a stopped animation plays at once with its timing", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0x20000, .wraps = 1, .divisor = 3};
    AnimationBlock animation{};
    queue_animation(animation, 137, 0x4000, state);
    CHECK(animation.glyph == 137);
    CHECK(animation.value == 0x4000);
    CHECK(animation.speed == 0x20000);
    CHECK(animation.wraps == 1);
    CHECK(animation.divisor == 3);
    // It went through the ring: taken out as soon as it was put in.
    CHECK(animation.tail == 1);
    CHECK(animation.head == 1);
    const AnimationFrame frame = animation_frame(animation);
    CHECK(frame.glyph == 137);
    CHECK(frame.value == 0x4000);
    CHECK(state.unported.parts.empty());
}

TEST_CASE("a sprite queued behind a playing one waits in the ring", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    state.setup.glyphs[148] = GlyphTiming{.speed = 0x8000, .wraps = 0, .divisor = 2};
    AnimationBlock animation{};
    queue_animation(animation, 137, state);
    queue_animation(animation, 148, state);
    CHECK(animation.glyph == 137);
    CHECK(animation.head == 1);
    CHECK(animation.tail == 2);
    const AnimationStep& waiting = animation.queue[1];
    CHECK(waiting.glyph == 148);
    CHECK(waiting.target == 0);
    CHECK(waiting.speed == 0x8000);
    CHECK(waiting.wraps == 0);
    CHECK(waiting.divisor == 2);
}

TEST_CASE("a sprite's flags travel with it and its low 16 bits pick the timing", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0x3000, .wraps = 0, .divisor = 5};
    AnimationBlock animation{};
    // A glyph of flags alone counts as stopped: the new sprite plays at once.
    animation.glyph = 0x800000;
    queue_animation(animation, 0x800089, state);
    CHECK(animation.glyph == 0x800089);
    CHECK(animation.speed == 0x3000);
    CHECK(animation.divisor == 5);
}

TEST_CASE("two sprite keys have timing of their own", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[0x1D5] = GlyphTiming{.speed = 100, .wraps = 1, .divisor = 2};
    state.setup.glyphs[0x12D] = GlyphTiming{.speed = 100, .wraps = 1, .divisor = 2};
    AnimationBlock slow{};
    queue_animation(slow, 0x8001D5, state);
    CHECK(slow.divisor == 8);
    CHECK(slow.speed == 100);
    AnimationBlock fast{};
    queue_animation(fast, 0x80012D, state);
    CHECK(fast.speed == 400);
    CHECK(fast.divisor == 2);
    // The keys include the flags: the plain sprites keep the table's timing.
    AnimationBlock plain_slow{};
    queue_animation(plain_slow, 0x1D5, state);
    CHECK(plain_slow.divisor == 2);
    AnimationBlock plain_fast{};
    queue_animation(plain_fast, 0x12D, state);
    CHECK(plain_fast.speed == 100);
}

TEST_CASE("a sprite without timing is noted and not queued", "[worm animation]") {
    // Sprite 0 and sprites past 0x3FF are outside the table, whatever its
    // first entry holds.
    for (const std::int32_t glyph : {137, 0x10000, 0x400}) {
        MatchState state{};
        state.setup.glyphs[0] = ONE_FRAME_A_SECOND;
        AnimationBlock animation{};
        queue_animation(animation, glyph, state);
        CAPTURE(glyph);
        CHECK(animation.glyph == 0);
        CHECK(animation.tail == 0);
        CHECK(noted(state, "a body animation sprite without timing"));
    }
}

TEST_CASE("a ring of sixteen holds fifteen waiting sprites", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};

    // The first plays at once and fifteen wait behind it.
    for (std::int32_t start = 0; start < 16; ++start) {
        queue_animation(animation, 137, start, state);
    }

    CHECK(animation.head == 1);
    CHECK(animation.tail == 0);
    CHECK(animation.queue[15].target == 15);
    // The ring is full: the next sprite is dropped without a word.
    queue_animation(animation, 137, 99, state);
    CHECK(animation.tail == 0);
    CHECK(animation.queue[0].target == 0);
    CHECK(state.unported.parts.empty());
}

TEST_CASE("a ring index out of range is noted and not followed", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock past_end{};
    past_end.tail = 16;
    queue_animation(past_end, 137, state);
    CHECK(past_end.tail == 16);
    CHECK(noted(state, "a body animation ring index out of range"));

    MatchState other{};
    other.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock before_start{};
    before_start.head = -1;
    queue_animation(before_start, 137, other);
    CHECK(before_start.tail == 0);
    CHECK(before_start.glyph == 0);
    CHECK(noted(other, "a body animation ring index out of range"));
}

TEST_CASE("the value moves by the frame's time at the sprite's speed", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0x20000, .wraps = 0, .divisor = 4};
    AnimationBlock animation{};
    queue_animation(animation, 137, 0xFF00, state);
    advance_animation(animation, 1310, state);
    // 1310 at twice the speed is 2620, over the divisor 4: 655. With nothing
    // queued the value runs on past the end of its frame.
    CHECK(animation.value == 0xFF00 + 655);
    CHECK(animation.glyph == 137);
}

TEST_CASE("a stopped animation or no time leaves the value alone", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock stopped{};
    stopped.value = 5;
    advance_animation(stopped, 1310, state);
    CHECK(stopped.value == 5);

    AnimationBlock playing{};
    queue_animation(playing, 137, 0x100, state);
    advance_animation(playing, 0, state);
    CHECK(playing.value == 0x100);
}

TEST_CASE("a queued sprite starts when the value leaves its frame", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    state.setup.glyphs[148] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};
    queue_animation(animation, 137, 0xF000, state);
    queue_animation(animation, 148, state);
    advance_animation(animation, 0x2000, state);
    // 0xF000 + 0x2000 crosses into the next frame; the step took the whole
    // 0x2000, which the queued sprite then plays from its start.
    CHECK(animation.glyph == 148);
    CHECK(animation.value == 0x2000);
    CHECK(animation.head == 2);
    CHECK(animation.tail == 2);
}

TEST_CASE("a sprite that does not wrap gives way within its last frame", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0x10000, .wraps = 0, .divisor = 1};
    state.setup.glyphs[148] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};
    queue_animation(animation, 137, 0x10000, state);
    queue_animation(animation, 148, state);
    advance_animation(animation, 0x100, state);
    CHECK(animation.glyph == 148);
    CHECK(animation.value == 0x100);

    // A wrapping sprite plays on within the frame.
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock wrapping{};
    queue_animation(wrapping, 137, 0x10000, state);
    queue_animation(wrapping, 148, state);
    advance_animation(wrapping, 0x100, state);
    CHECK(wrapping.glyph == 137);
    CHECK(wrapping.value == 0x10100);
}

TEST_CASE("a sprite without speed gives way to the queued one at once", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0, .wraps = 1, .divisor = 1};
    state.setup.glyphs[148] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};
    queue_animation(animation, 137, 0x3000, state);
    queue_animation(animation, 148, 0x500, state);
    advance_animation(animation, 1310, state);
    // No time is left over for the new sprite: it stays at its start.
    CHECK(animation.glyph == 148);
    CHECK(animation.value == 0x500);
}

TEST_CASE("a step WA.exe would fault on is noted", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 0x10000, .wraps = 0, .divisor = 0};
    AnimationBlock animation{};
    queue_animation(animation, 137, 0x100, state);
    advance_animation(animation, 1310, state);
    CHECK(animation.value == 0x100);
    CHECK(noted(state, "a division WA.exe faults on (the body animation's step)"));
}

TEST_CASE("leftover time that does not fit in 32 bits is noted", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = -1, .wraps = 0, .divisor = 1};
    state.setup.glyphs[148] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};
    queue_animation(animation, 137, state);
    queue_animation(animation, 148, state);
    // (0x7FFFFFFF * -1) >> 16 rounds down to -32768; the time it took,
    // -32768 << 16 over -1, is 2^31.
    advance_animation(animation, 0x7FFFFFFF, state);
    CHECK(animation.value == -32768);
    CHECK(animation.glyph == 137);
    CHECK(noted(state, "a division WA.exe faults on (the body animation's leftover time)"));
}

TEST_CASE("a head index out of range is noted when the next sprite is due", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = ONE_FRAME_A_SECOND;
    AnimationBlock animation{};
    queue_animation(animation, 137, 0xF000, state);
    animation.tail = 3;
    animation.head = 16;
    advance_animation(animation, 0x2000, state);
    CHECK(animation.glyph == 137);
    CHECK(animation.value == 0x11000);
    CHECK(noted(state, "a body animation ring index out of range"));
}

TEST_CASE("the value is set only while the animation stands still", "[worm animation]") {
    AnimationBlock animation{};
    set_animation_value(animation, 0x1234);
    CHECK(animation.value == 0x1234);
    animation.speed = 1;
    set_animation_value(animation, 0x5678);
    CHECK(animation.value == 0x1234);
}

TEST_CASE("a reset stops the animation and empties its ring", "[worm animation]") {
    MatchState state{};
    state.setup.glyphs[137] = GlyphTiming{.speed = 7, .wraps = 1, .divisor = 3};
    AnimationBlock animation{};
    queue_animation(animation, 137, 0x500, state);
    queue_animation(animation, 137, state);
    reset_animation(animation);
    CHECK(animation.glyph == 0);
    CHECK(animation.value == 0);
    CHECK(animation.speed == 0);
    CHECK(animation.wraps == 0);
    CHECK(animation.divisor == 0);
    CHECK(animation.tail == 0);
    CHECK(animation.head == 0);
}
