// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/animation.hh>

#include <wh/math/wrapping.hh>

#include <cstddef>

namespace wh::sim {

namespace {

constexpr std::int32_t RING_SIZE = 16;
// Two sprites with timing of their own: the full keys, flags included,
// not addresses.
constexpr std::int32_t SLOW_GLYPH_KEY = 0x8001D5;
constexpr std::int32_t FAST_GLYPH_KEY = 0x80012D;

// The ring's next index the way WA.exe computes it (and 8000000Fh, with the
// sign fix-up): the remainder keeps the sign of the dividend.
std::int32_t next_index(std::int32_t index) { return math::wrapping_add(index, 1) % RING_SIZE; }

bool in_ring(std::int32_t index) { return index >= 0 && index < RING_SIZE; }

void play_head(AnimationBlock& animation) {
    const AnimationStep& step = animation.queue[static_cast<std::size_t>(animation.head)];
    animation.value = step.target;
    animation.glyph = step.glyph;
    animation.speed = step.speed;
    animation.wraps = step.wraps;
    animation.divisor = step.divisor;
    animation.head = next_index(animation.head);
}

}  // namespace

AnimationFrame animation_frame(const AnimationBlock& animation) {
    return {.glyph = animation.glyph, .value = animation.value};
}

void advance_animation(AnimationBlock& animation, std::int32_t delta, MatchState& match) {
    while (delta != 0 && animation.glyph != 0) {
        const std::int32_t speed = animation.speed;
        // Bits 16..47 of the 64-bit product, sign-extended again.
        const auto scaled = static_cast<std::int32_t>((static_cast<std::int64_t>(delta) * speed) >> 16);
        const auto step = math::divide(scaled, animation.divisor);
        if (!step) {
            match.unported.note("a division WA.exe faults on (the body animation's step)");
            return;
        }

        const std::int32_t previous = animation.value;
        animation.value = math::wrapping_add(*step, previous);

        if (animation.tail == animation.head) {
            return;
        }

        const bool same_frame = (static_cast<std::uint32_t>(animation.value ^ previous) & 0xFFFF0000u) == 0;
        if (same_frame && (animation.wraps != 0 || animation.value < math::Fixed::ONE_RAW) && speed != 0) {
            return;
        }

        if (speed != 0) {
            const auto time_taken = math::fixed_divide(
                math::wrapping_mul(math::wrapping_sub(animation.value, previous), animation.divisor), speed);
            if (!time_taken) {
                match.unported.note("a division WA.exe faults on (the body animation's leftover time)");
                return;
            }

            delta = *time_taken;
        } else {
            delta = 0;
        }

        if (!in_ring(animation.head)) {
            match.unported.note("a body animation ring index out of range");
            return;
        }

        play_head(animation);
    }
}

void set_animation_value(AnimationBlock& animation, std::int32_t value) {
    if (animation.speed == 0) {
        animation.value = value;
    }
}

void reset_animation(AnimationBlock& animation) {
    animation.value = 0;
    animation.speed = 0;
    animation.wraps = 0;
    animation.divisor = 0;
    animation.glyph = 0;
    animation.tail = 0;
    animation.head = 0;
}

void queue_animation(AnimationBlock& animation, std::int32_t glyph, std::int32_t start, MatchState& match) {
    const std::int32_t tail = next_index(animation.tail);
    if (tail == animation.head) {
        return;
    }

    if (!in_ring(animation.tail) || !in_ring(animation.head)) {
        match.unported.note("a body animation ring index out of range");
        return;
    }

    const auto sprite = static_cast<std::uint32_t>(glyph) & 0xFFFF;
    const auto& timing = sprite - 1 <= 0x3FE ? match.setup.glyphs[sprite] : std::optional<GlyphTiming>{};
    if (!timing) {
        // The game takes the key itself as the speed and unset values for
        // the rest.
        match.unported.note("a body animation sprite without timing");
        return;
    }

    GlyphTiming queued = *timing;

    if (glyph == SLOW_GLYPH_KEY) {
        queued.divisor = 8;
    } else if (glyph == FAST_GLYPH_KEY) {
        queued.speed = math::wrapping_mul(queued.speed, 4);
    }

    animation.queue[static_cast<std::size_t>(animation.tail)] = {
        .target = start, .glyph = glyph, .speed = queued.speed, .wraps = queued.wraps, .divisor = queued.divisor};
    animation.tail = tail;

    if ((animation.glyph & 0xFFFF) == 0) {
        play_head(animation);
    }
}

}  // namespace wh::sim
