// SPDX-License-Identifier: GPL-3.0-or-later
#include <effects/effects.hh>

#include <match/draws.hh>
#include <teams/team_effects.hh>
#include <world/line.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

// The shuffle bags the explosion's word is drawn from: bags 8 and 9.
constexpr std::size_t WORD_BAGS = 4;
constexpr std::int32_t SMALLEST_WORDED_EXPLOSION = 40;
constexpr std::int32_t SHUFFLE_BAG_SIZE = 100;
constexpr std::int32_t CHIP_TRIES = 6;

// The landscape's pixel, a colour where it is solid and
// 0 elsewhere. wh-sim keeps no colours: every solid pixel's is taken to be
// other than 0, which holds for the art the collision mask is built from.
// Under the pixel bug the pixel must also have been solid when the
// landscape was built: a girder's or the border's is 0.
bool landscape_pixel(MatchState& match, std::int32_t x, std::int32_t y) {
    if (!landscape_solid(match, x, y)) {
        return false;
    }

    if (!match.settings.pixel_bug) {
        return true;
    }

    const CollisionMask& built = match.landscape.built_mask;
    if (built.width != match.landscape.mask.width || built.height != match.landscape.mask.height) {
        match.unported.note("the pixel bug's landscape as it was built, which this match lacks");
        return true;
    }

    const std::size_t at = (static_cast<std::size_t>(y) * built.stride) + static_cast<std::size_t>(x >> 3);
    return ((built.rows[at] >> (x & 7)) & 1U) != 0;
}

}  // namespace

void throw_embers(MatchDelivery& delivery, math::Fixed x, math::Fixed y, std::int32_t count, std::int32_t scale) {
    MatchState& match = delivery.context();
    delivery.emit(EmbersThrown{
        .x = x, .y = y, .count = count, .scale = scale, .secondary_random = match.data.random.secondary_random});

    for (std::int32_t piece = 0; piece < count; ++piece) {
        // Its two speeds, which way it faces and how fast it ages.
        for (int draw = 0; draw < 4; ++draw) {
            draw_secondary_random(match);
        }
    }
}

namespace {

// The word over a plain explosion of a size of 40 or more, from the bags.
std::int32_t draw_word(MatchState& match, BlastKind kind, std::int32_t size) {
    if (kind != BlastKind::PLAIN || size < SMALLEST_WORDED_EXPLOSION) {
        return SmokeThrown::NO_WORD;
    }

    const auto roll = static_cast<std::uint16_t>(draw_secondary_random(match));
    const std::int32_t left = match.data.random.bags[2 * WORD_BAGS].remaining;
    const std::int32_t drawn = match.data.random.bags[2 * WORD_BAGS + 1].remaining;
    if (left == 0) {
        match.unported.note("a division WA.exe faults on (an empty shuffle bag)");
        return SmokeThrown::NO_WORD;
    }

    if (left < 0 || left > SHUFFLE_BAG_SIZE || drawn < 0 || drawn >= SHUFFLE_BAG_SIZE) {
        match.unported.note("a shuffle bag count out of range");
        return SmokeThrown::NO_WORD;
    }

    return static_cast<std::int32_t>(draw_from_bag(match, WORD_BAGS, roll));
}

}  // namespace

void throw_rings(MatchDelivery& delivery, BlastKind kind, math::Fixed x, math::Fixed y, std::int32_t size) {
    MatchState& match = delivery.context();
    const std::uint32_t before = match.data.random.secondary_random;
    const std::int32_t puffs = size / 10 + 3;
    if (puffs > 0) {
        // Each puff of the two rings draws how long it lasts.
        for (int ring = 0; ring < 2; ++ring) {
            for (std::int32_t puff = 0; puff < puffs; ++puff) {
                draw_secondary_random(match);
            }
        }
    }

    const std::int32_t word = draw_word(match, kind, size);
    delivery.emit(SmokeThrown{.kind = kind, .x = x, .y = y, .size = size, .secondary_random = before, .word = word});
}

void throw_chips(MatchDelivery& delivery, math::Fixed x, math::Fixed y, std::int32_t direction, std::int32_t spread,
                 std::int32_t reach) {
    MatchState& match = delivery.context();
    std::int32_t across = 0;

    for (std::int32_t chip = 0; chip < CHIP_TRIES; ++chip) {
        const math::Angle angle{
            static_cast<std::uint16_t>(math::wrapping_sub(math::wrapping_add(direction, across / 5), spread / 2))};
        const std::int32_t px = math::wrapping_add(x.raw(), math::wrapping_mul(reach, math::sine(angle).raw())) >> 16;
        const std::int32_t py = math::wrapping_sub(y.raw(), math::wrapping_mul(reach, math::cosine(angle).raw())) >> 16;
        if (landscape_pixel(match, px, py)) {
            // Its speed, from two draws.
            const std::uint32_t first = draw_match_random(match);
            const std::uint32_t second = draw_match_random(match);
            delivery.emit(ChipThrown{.x = x,
                                     .y = y,
                                     .direction = direction,
                                     .first_draw = first,
                                     .second_draw = second,
                                     .pixel_x = px,
                                     .pixel_y = py});
        }

        across = math::wrapping_add(across, spread);
    }
}

namespace {

void shed(MatchDelivery& delivery, std::int32_t hit, math::Fixed x, math::Fixed y, math::Fixed from_x,
          math::Fixed from_y, bool jitter) {
    MatchState& match = delivery.context();

    if (hit <= 2) {
        return;
    }

    math::Fixed dx = x - from_x;
    math::Fixed dy = y - from_y;
    if (math::normalize(dx, dy, match.settings.logic_version).raw() == 0) {
        return;
    }

    const std::int32_t spread = jitter ? math::wrapping_mul(hit, match.settings.hit_particles) / 500 : hit / 20;
    delivery.emit(ParticlesShed{.x = x,
                                .y = y,
                                .dx = dx,
                                .dy = dy,
                                .hit = hit,
                                .spread = spread,
                                .jitter = jitter,
                                .second_sprite = match.data.random.particle_event_variant != 0,
                                .gravity = felt_gravity(match),
                                .match_random = match_random_state(match),
                                .frame = match.data.frame.frame});

    for (std::int32_t particle = -spread; particle <= spread; ++particle) {
        // Two draws for the jitter of its speed, then its lifetime and its
        // place across the line.
        const int draws = jitter ? 5 : 3;
        for (int draw = 0; draw < draws; ++draw) {
            draw_match_random(match);
        }
    }
}

}  // namespace

void shed_particles(MatchDelivery& delivery, std::int32_t hit, math::Fixed x, math::Fixed y, math::Fixed from_x,
                    math::Fixed from_y) {
    shed(delivery, hit, x, y, from_x, from_y, delivery.context().settings.rules().shed_particles_jitter());
}

void shed_plain_particles(MatchDelivery& delivery, std::int32_t hit, math::Fixed x, math::Fixed y, math::Fixed from_x,
                          math::Fixed from_y) {
    shed(delivery, hit, x, y, from_x, from_y, false);
}

}  // namespace wh::sim
