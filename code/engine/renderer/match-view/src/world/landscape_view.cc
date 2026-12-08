// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/landscape_view.hh>

#include <easing/approach.hh>

#include <wh/math/distance.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <limits>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::uint32_t RANDOM_SEED = 0x87654321;
constexpr std::uint32_t RANDOM_MULTIPLIER = 1664525;
constexpr std::uint32_t RANDOM_INCREMENT = 1013904223;
constexpr std::uint32_t LOW_WORD = 0xFFFF;
constexpr std::int32_t MOST_NEGATIVE = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t MOST_POSITIVE = std::numeric_limits<std::int32_t>::max();

// Setup: the particles start up to 256 pixels above the map's top, at a
// height drawn from the generator's low 12 bits; the three parallax layers
// a third, two thirds and the whole of the horizontal step; the fall rate
// 262 + low word / 200.
constexpr std::int32_t SKY_MARGIN = 0x100;
constexpr std::uint32_t START_HEIGHT_MASK = 0xFFF;
constexpr std::int32_t PARALLAX_LAYERS = 3;
constexpr std::int32_t FALL_RATE_DIVISOR = 200;
constexpr std::int32_t FALL_RATE_BASE = 262;

// The tick: the waves and the slide move 0x7AE a tick; the arrows
// abs(wind) / 3 + 0x51E; a bubble every eighth tick, in a column of the
// map's width plus 256 pixels either side.
constexpr std::int32_t ANIMATION_STEP = 0x7AE;
constexpr std::uint32_t WAVE_PHASE_MASK = 0xFFFF;
constexpr std::int32_t ARROW_DIVISOR = 3;
constexpr std::int32_t ARROW_STEP = 0x51E;
constexpr std::uint32_t BUBBLE_INTERVAL_MASK = 7;
constexpr std::int32_t BUBBLE_MARGIN = 0x100;
constexpr std::int32_t BUBBLE_SIZES = 3;
// The debris' motion: the wind ten times, the fall rate fifty times, a
// random nudge of -0x8000..0x7FFF on each axis, then 0.8 of the speed kept;
// a particle that reaches the water starts again 256 pixels up.
constexpr std::int32_t WIND_GAIN = 10;
constexpr std::int32_t FALL_GAIN = 50;
constexpr std::int32_t NUDGE_CENTRE = 0x8000;
constexpr std::int32_t SPEED_KEPT = 0xCCCC;
constexpr Fixed RESTART_HEIGHT = Fixed::from_int(-0x100);

// The blast reaches ten times its radius (0xA0000 = 10 << 16); the push is
// half the falloff-scaled unit vector.
constexpr std::int32_t BLAST_REACH = 0xA0000;
constexpr std::int32_t PUSH_DIVISOR = 2;
constexpr std::int32_t DEPTH_BIAS = 0x1000000;
constexpr std::uint32_t WHOLE_PIXELS_MASK = 0xFFFF0000;

std::uint32_t next_random(std::uint32_t state) { return (state * RANDOM_MULTIPLIER) + RANDOM_INCREMENT; }

// The generator's low word, as the code reads it before each advance.
std::int32_t low(std::uint32_t state) { return static_cast<std::int32_t>(state & LOW_WORD); }

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

// A bubble at a random column, one draw for the column and one for the size,
// and a third the code makes after the spawn.
std::expected<BubbleSpawn, LandscapeViewError> bubble(LandscapeView& view, const LandscapeTick& tick) {
    const std::int32_t span = wrapping_add(tick.map_width, 2 * BUBBLE_MARGIN);
    if (span == 0) {
        return std::unexpected(LandscapeViewError::MAP_WIDTH_DIVIDE_FAULT);
    }

    const std::int32_t column = low(view.random) % span;
    view.random = next_random(view.random);
    const auto size = static_cast<std::int32_t>((view.random >> Fixed::WHOLE_SHIFT) % BUBBLE_SIZES) + 1;
    view.random = next_random(view.random);
    return BubbleSpawn{
        .x = Fixed::from_int(column - BUBBLE_MARGIN), .y = Fixed::from_int(tick.bubble_line), .size = size};
}

// One step for every live particle.
void move_debris(LandscapeView& view, const LandscapeTick& tick) {
    for (DebrisParticle& particle : std::span(view.debris).first(static_cast<std::size_t>(view.debris_count))) {
        const std::int32_t x_velocity = particle.x_velocity.raw();
        const std::int32_t y_velocity = particle.y_velocity.raw();
        particle.x = Fixed::from_raw(wrapping_add(particle.x.raw(), scaled(x_velocity, particle.parallax_scale.raw())));
        particle.y = Fixed::from_raw(wrapping_add(particle.y.raw(), y_velocity));
        std::int32_t next_x = wrapping_add(x_velocity, wrapping_mul(tick.wind.raw(), WIND_GAIN));
        std::int32_t next_y = wrapping_add(wrapping_mul(particle.fall_rate, FALL_GAIN), y_velocity);
        next_x = wrapping_add(next_x, low(view.random) - NUDGE_CENTRE);
        view.random = next_random(view.random);
        next_y = wrapping_add(next_y, low(view.random) - NUDGE_CENTRE);
        view.random = next_random(view.random);
        particle.x_velocity = Fixed::from_raw(scaled(next_x, SPEED_KEPT));
        particle.y_velocity = Fixed::from_raw(scaled(next_y, SPEED_KEPT));

        if (static_cast<std::int16_t>(particle.y.whole()) >= tick.water_line) {
            particle.y = RESTART_HEIGHT;
        }

        const std::int32_t width = wrapping_sub(tick.map_right.raw(), tick.map_left.raw());

        if (particle.x < tick.map_left) {
            particle.x = Fixed::from_raw(wrapping_add(width, particle.x.raw()));
        }

        if (particle.x > tick.map_right) {
            particle.x = Fixed::from_raw(wrapping_sub(particle.x.raw(), width));
        }

        particle.phase = wrapping_add(particle.phase, particle.fall_rate);
    }
}

// position - origin, pinned to the end of the range when the operands'
// signs say the 32-bit subtraction wrapped.
std::int32_t saturating_difference(std::int32_t position, std::int32_t origin) {
    const std::int32_t difference = wrapping_sub(position, origin);

    if (position < 0) {
        if (origin > 0 && difference > 0) {
            return MOST_NEGATIVE;
        }
    } else if (origin < 0 && difference < 0) {
        return MOST_POSITIVE;
    }

    return difference;
}

// layer + offset, pinned where two operands of one sign wrap past it.
std::int32_t saturating_sum(std::int32_t layer, std::int32_t offset) {
    const std::int32_t sum = wrapping_add(layer, offset);
    if (offset < 0 && layer < 0 && sum > 0) {
        return MOST_NEGATIVE;
    }

    if (offset > 0 && layer > 0 && sum < 0) {
        return MOST_POSITIVE;
    }

    return sum;
}

// The parallax projection's x: the blast's place on the debris layer, which the
// camera moves past at the layer's rate. Nothing when the depth plus 0x1000000
// is not positive: WA.exe then leaves the result where the caller put it.
std::expected<std::optional<std::int32_t>, LandscapeViewError> layer_x(const DebrisBlast& blast) {
    const std::int32_t denominator = wrapping_add(blast.parallax_depth.raw(), DEPTH_BIAS);
    if (denominator <= 0) {
        return std::nullopt;
    }

    const std::optional<std::int32_t> rate = math::fixed_divide(DEPTH_BIAS, denominator);
    if (!rate) {
        return std::unexpected(LandscapeViewError::PARALLAX_DIVIDE_FAULT);
    }

    const auto view_x = static_cast<std::int32_t>(static_cast<std::uint32_t>(blast.camera.x.raw()) & WHOLE_PIXELS_MASK);
    const std::int32_t offset = saturating_difference(blast.x.raw(), view_x);
    const std::int32_t anchor = blast.camera.anchor_x.raw();
    const std::int32_t layer = wrapping_add(scaled(wrapping_sub(view_x, anchor), *rate), anchor);
    return saturating_sum(layer, offset);
}

// One particle pushed from the blast's centre.
void push_particle(DebrisParticle& particle, const DebrisBlast& blast, std::int32_t centre_x) {
    const std::int32_t reach = wrapping_mul(blast.radius, BLAST_REACH);
    if (reach == 0) {
        return;
    }

    Fixed dx = Fixed::from_raw(wrapping_sub(particle.x.raw(), centre_x));
    Fixed dy = particle.y - blast.y;
    std::int32_t distance = wrapping_add(wrapping_abs(dy.raw()), wrapping_abs(dx.raw()));
    if (distance > reach || distance == 0) {
        return;
    }

    distance = std::max(distance, 0);
    // Reach >= distance >= 0, or reach < 0 with the distance pinned to 0, so
    // the quotient is at most 1 and the division cannot fault.
    const auto falloff = static_cast<std::int32_t>(
        (static_cast<std::int64_t>(wrapping_sub(reach, distance)) * (std::int64_t{1} << Fixed::WHOLE_SHIFT)) / reach);
    const std::int32_t strength = scaled(falloff, blast.radius);
    static_cast<void>(math::normalize(dx, dy, blast.logic_version));
    particle.x_velocity =
        Fixed::from_raw(wrapping_add(particle.x_velocity.raw(), wrapping_mul(dx.raw(), strength) / PUSH_DIVISOR));
    particle.y_velocity =
        Fixed::from_raw(wrapping_add(particle.y_velocity.raw(), wrapping_mul(dy.raw(), strength) / PUSH_DIVISOR));
}

}  // namespace

std::span<const DebrisParticle> LandscapeView::live_debris() const {
    return std::span(debris).first(static_cast<std::size_t>(debris_count));
}

// The landscape entity's drawing setup, its debris.
std::expected<LandscapeView, LandscapeViewError> start_landscape_view(const LandscapeViewSetup& setup) {
    LandscapeView view;
    view.random = RANDOM_SEED;

    if (!setup.has_display) {
        return view;
    }

    for (const std::uint8_t colour : setup.sky_gradient_column) {
        if (view.sky_band_count >= static_cast<std::int32_t>(MAX_SKY_BANDS)) {
            break;
        }

        const auto bands = std::span(view.sky_bands).first(static_cast<std::size_t>(view.sky_band_count));
        if (std::ranges::find(bands, colour) == bands.end()) {
            view.sky_bands[static_cast<std::size_t>(view.sky_band_count++)] = colour;
        }
    }

    const std::int32_t height_span = wrapping_add(setup.water_line, SKY_MARGIN);
    if (height_span == 0) {
        return std::unexpected(LandscapeViewError::WATER_LINE_DIVIDE_FAULT);
    }

    view.debris_count = setup.has_border ? DEBRIS_WITH_BORDER : static_cast<std::int32_t>(MAX_DEBRIS);
    const std::int32_t left = setup.map_left.whole();
    const std::int32_t width = (setup.map_right - setup.map_left).whole();

    for (std::int32_t index = 0; index < view.debris_count; ++index) {
        DebrisParticle& particle = view.debris[static_cast<std::size_t>(index)];
        particle.x = Fixed::from_int(wrapping_add(wrapping_mul(width, index) / view.debris_count, left));
        particle.y =
            Fixed::from_int(static_cast<std::int32_t>(view.random & START_HEIGHT_MASK) % height_span - SKY_MARGIN);
        view.random = next_random(view.random);
        particle.parallax_scale =
            Fixed::from_raw(Fixed::from_int((index % PARALLAX_LAYERS) + 1).raw() / PARALLAX_LAYERS);
        particle.fall_rate = (low(view.random) / FALL_RATE_DIVISOR) + FALL_RATE_BASE;
        view.random = next_random(view.random);
    }

    return view;
}

// The landscape entity's message PRESENTATION.
std::expected<std::optional<BubbleSpawn>, LandscapeViewError> tick_landscape_view(LandscapeView& view,
                                                                                  const LandscapeTick& tick) {
    view.wind_bar_target = tick.replaying ? Fixed() : Fixed::from_int(1);
    view.wind_bar_slide = approach(view.wind_bar_slide, view.wind_bar_target, ANIMATION_STEP);
    view.wave_phase = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(wrapping_add(view.wave_phase, ANIMATION_STEP)) & WAVE_PHASE_MASK);
    std::optional<BubbleSpawn> spawn;

    if ((static_cast<std::uint32_t>(view.steps) & BUBBLE_INTERVAL_MASK) == 0) {
        const auto made = bubble(view, tick);
        if (!made) {
            return std::unexpected(made.error());
        }

        spawn = *made;
    }

    if (tick.detail >= 4) {
        move_debris(view, tick);
    }

    view.arrow_phase = wrapping_add(view.arrow_phase, (wrapping_abs(tick.wind.raw()) / ARROW_DIVISOR) + ARROW_STEP);
    view.steps = wrapping_add(view.steps, 1);
    return spawn;
}

// The landscape entity's debris push.
std::expected<void, LandscapeViewError> push_debris(LandscapeView& view, const DebrisBlast& blast) {
    const auto projected = layer_x(blast);
    if (!projected) {
        return std::unexpected(projected.error());
    }

    // A declined projection leaves the blast's y as its x (WA.exe passes the
    // y argument's slot for the x result).
    const std::int32_t centre_x = projected->value_or(blast.y.raw());

    for (DebrisParticle& particle : std::span(view.debris).first(static_cast<std::size_t>(view.debris_count))) {
        push_particle(particle, blast, centre_x);
    }

    return {};
}

}  // namespace wh::renderer::match_view
