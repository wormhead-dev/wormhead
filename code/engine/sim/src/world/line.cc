// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/line.hh>

#include <world/collision.hh>
#include <world/entities.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/worm_state.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_neg;
using math::wrapping_sub;

constexpr std::int32_t SEGMENT_LENGTH = 0x80000;  // 8 pixels
constexpr std::int32_t SHORTEST_LINE = 0xA0000;  // 10 pixels
// The most a walk turns the line in one step, a tenth of a turn.
constexpr std::int32_t MOST_TURN = 0x1999;
// A full turn in radians, 16.16 (0x6487E).
constexpr std::int32_t FULL_TURN_RADIANS = 0x6487E;
constexpr std::int32_t MOST_WALKS = 10;

std::int32_t sine_of(std::int32_t angle) { return math::sine(math::Angle{static_cast<std::uint16_t>(angle)}).raw(); }

std::int32_t cosine_of(std::int32_t angle) {
    return math::cosine(math::Angle{static_cast<std::uint16_t>(angle)}).raw();
}

std::int32_t mul16(std::int32_t a, std::int32_t b) { return (Fixed::from_raw(a) * Fixed::from_raw(b)).raw(); }

// A line `length` (16.16) long takes this many steps: its length in 8-pixel
// steps, truncated, plus one.
std::int32_t steps_for(std::int32_t length) { return ((length / 8) >> 16) + 1; }

ArcStep& step_at(EntityBase& entity, std::int32_t index) {
    assert(index >= 0 && static_cast<std::size_t>(index) < entity.arc.size());
    return entity.arc[static_cast<std::size_t>(index)];
}

const LineSegment& segment_at(const LinePlan& plan, std::int32_t index) {
    assert(index >= 0 && static_cast<std::size_t>(index) < plan.segments.size());
    return plan.segments[static_cast<std::size_t>(index)];
}

}  // namespace

// The line lost its hold: its anchor, or the landscape just past one of its
// wraps, is no longer solid, by the rules; by them too a worm on the Bungee
// is not asked about its anchor.
bool lost_hold(const MatchState& match, ObjectId self, const EntityBase& entity, const LinePlan& plan) {
    const Rules rules = match.settings.rules();
    if (!rules.line_loses_hold()) {
        return false;
    }

    const bool on_bungee = is_worm(match, self) && static_cast<WormState>(entity.block.state) == WormState::BUNGEE;
    if (!rules.bungee_line_skips_anchor() || !on_bungee) {
        const LineSegment& anchor = segment_at(plan, 0);
        if (!landscape_solid(match, static_cast<std::int16_t>(anchor.x >> 16),
                             static_cast<std::int16_t>(anchor.y >> 16))) {
            return true;
        }
    }

    std::int32_t heading = 0;
    std::int32_t from = 0;

    for (std::int32_t index = 0; index < plan.free_index; ++index) {
        const ArcStep& step = entity.arc[static_cast<std::size_t>(index)];
        heading = wrapping_add(heading, step.angle_change);

        if ((index == 0 && !rules.bungee_line_skips_anchor()) || step.flag == 0) {
            continue;
        }

        // Past the wrap, turned by its flag, as far from the last wrap as
        // this one is.
        const std::int32_t turned = wrapping_add(step.flag, heading);
        const std::int32_t steps = wrapping_add(wrapping_sub(index, from), 1);
        const LineSegment& start = segment_at(plan, from);
        const std::int32_t x = wrapping_add(start.x, wrapping_mul(wrapping_mul(sine_of(turned), steps), 8));
        const std::int32_t y = wrapping_sub(start.y, wrapping_mul(wrapping_mul(cosine_of(turned), steps), 8));
        if (!landscape_solid(match, x >> 16, y >> 16)) {
            return true;
        }

        from = index + 1;
    }

    return false;
}

namespace {

// Whether a step from `heading` to `turned` passes the last wrap's
// heading: starting on it, any step off it does.
bool crosses_wrap(std::int32_t heading, std::int32_t turned, std::int32_t wrap) {
    if (heading > wrap) {
        return turned < wrap;
    }

    if (turned > wrap) {
        return true;
    }

    return heading == wrap && turned < wrap;
}

// The free part now points at `heading`: its first step keeps the turn from
// the segment before.
void swing_end_to(EntityBase& entity, const LinePlan& plan, std::int32_t heading) {
    const std::int32_t free = plan.free_index;
    step_at(entity, free).angle_change =
        free == 0 ? heading : wrapping_sub(heading, segment_at(plan, free - 1).heading);
}

}  // namespace

// One walk of the free part. The entity swings about the free part's start
// at its speed across the line, in up to (speed / 1 px) + 1 steps of the
// step's time; the line wraps where it meets the landscape and unwraps where
// the entity fits without the wrap. Returns what the entity ran into;
// `time_left` keeps the time not walked (none once the walk ends).
ObjectId walk_line(MatchState& match, ObjectId self, EntityBase& entity, const LinePlan& plan, std::int32_t& time_left,
                   std::int32_t* part) {
    EntityBlock& block = entity.block;
    const Rules rules = match.settings.rules();

    if (plan.free_length <= Fixed::ONE_RAW) {
        time_left = 0;
        return NO_OBJECT;
    }

    const std::int32_t heading = plan.heading;
    std::int32_t swing =
        wrapping_add(mul16(sine_of(heading), block.speed_y.raw()), mul16(cosine_of(heading), block.speed_x.raw()));
    if (swing == 0) {
        block.speed_x = {};
        block.speed_y = {};
        time_left = 0;
        return NO_OBJECT;
    }

    if (const std::int32_t limit = match.settings.max_rope_speed; limit != 0) {
        if (swing < wrapping_neg(limit)) {
            swing = wrapping_neg(limit);
        } else if (swing > limit) {
            swing = limit;
        }
    }

    const std::int32_t direction = swing >= 0 ? 1 : -1;
    // The turn a whole step makes: the swing over the free part's
    // circumference, at most a tenth of a turn either way. The divisor is
    // above 0x6487E, so WA.exe's 16.16 division cannot fault here.
    const std::int32_t circumference = mul16(FULL_TURN_RADIANS, plan.free_length);
    const auto rate = static_cast<std::int32_t>((static_cast<std::int64_t>(swing) * Fixed::ONE_RAW) / circumference);
    const std::int32_t turn = std::clamp(rate, -MOST_TURN, MOST_TURN);
    const std::int32_t steps = wrapping_add(math::wrapping_abs(swing) >> 16, 1);
    // Only part of the steps under the draw-time advance, rounded; a walk
    // that stops at `step` leaves the part each remaining step takes.
    const std::int32_t scaled = part == nullptr ? 0 : wrapping_mul(steps, *part);
    const std::int32_t walked = part == nullptr ? steps : wrapping_add(scaled, 0x8000) >> 16;
    const auto leave_part = [&](std::int32_t step) {
        if (part != nullptr) {
            *part = wrapping_add(wrapping_sub(scaled, wrapping_mul(step, Fixed::ONE_RAW)), Fixed::ONE_RAW) /
                    wrapping_add(wrapping_sub(steps, step), 1);
        }
    };

    if (walked < 1) {
        time_left = 0;
        return NO_OBJECT;
    }

    const std::int32_t free = plan.free_index;
    assert(free >= 0);
    std::int32_t elapsed = 0;  // the part of the time the steps so far took
    for (std::int32_t step = 1; step <= walked; ++step) {
        const std::int32_t fraction = wrapping_mul(step, Fixed::ONE_RAW) / steps;
        const std::int32_t turned = wrapping_add(heading, mul16(turn, fraction));
        const std::int32_t sine = sine_of(turned);
        const std::int32_t cosine = cosine_of(turned);

        // Swinging back past the last wrap, against the way it wrapped, the
        // line unwraps there if the entity fits on the straight line.
        if (free != 0 && (step_at(entity, free - 1).flag < 0) != (direction < 0)) {
            const std::int32_t wrap = segment_at(plan, free - 1).heading;
            if (crosses_wrap(heading, turned, wrap)) {
                bool unwraps = !rules.unwrap_needs_room();
                if (!unwraps) {
                    const LineSegment& start = segment_at(plan, free);
                    const std::int32_t y = wrapping_sub(start.y, mul16(cosine_of(wrap), plan.free_length));
                    const std::int32_t x = wrapping_add(start.x, mul16(sine_of(wrap), plan.free_length));
                    unwraps = find_collision_at(match, self, Fixed::from_raw(x), Fixed::from_raw(y)) == NO_OBJECT;
                }

                if (unwraps) {
                    step_at(entity, free).angle_change = 0;
                    step_at(entity, free - 1).flag = 0;
                    leave_part(step);
                    return NO_OBJECT;
                }
            }
        }

        // The line wraps at the first of the free part's segments whose end
        // is in the landscape.
        const LineSegment& start = segment_at(plan, free);
        std::int32_t x = start.x;
        std::int32_t y = start.y;

        for (std::int32_t index = free; index < block.arc_steps - 1; ++index) {
            y = wrapping_sub(y, wrapping_mul(cosine, 8));
            x = wrapping_add(x, wrapping_mul(sine, 8));

            if (!landscape_solid(match, x >> 16, y >> 16)) {
                continue;
            }

            std::int32_t flag = direction;

            if (rules.wrap_flag_by_heading()) {
                const std::int32_t before = free == 0 ? 0 : segment_at(plan, free - 1).heading;
                flag = wrapping_sub(wrapping_sub(turned, step_at(entity, free).angle_change), before);

                if (flag == 0 && rules.level_wrap_flag_by_direction()) {
                    flag = rules.wrap_direction_shifted_up() ? Fixed::from_int(direction).raw() : direction >> 16;
                }
            }

            step_at(entity, index).flag = flag;
            time_left = wrapping_sub(time_left, mul16(time_left, elapsed));
            leave_part(step);
            return NO_OBJECT;
        }

        const std::int32_t end_x = wrapping_add(start.x, mul16(sine, plan.free_length));
        const std::int32_t end_y = wrapping_sub(start.y, mul16(cosine, plan.free_length));
        const ObjectId hit = find_collision(match, self, Fixed::from_raw(end_x), Fixed::from_raw(end_y), block.shape,
                                            block.collides_with);
        if (hit != NO_OBJECT) {
            time_left = wrapping_sub(time_left, mul16(time_left, elapsed));
            leave_part(step);
            return hit;
        }

        swing_end_to(entity, plan, turned);
        block.speed_x = Fixed::from_raw(mul16(swing, cosine));
        block.speed_y = Fixed::from_raw(mul16(swing, sine));
        elapsed = fraction;
        block.x = Fixed::from_raw(end_x);
        block.y = Fixed::from_raw(end_y);
    }

    time_left = 0;
    return NO_OBJECT;
}

LinePlan plan_line(const EntityBase& entity) {
    const EntityBlock& block = entity.block;
    assert(entity.arc.size() == static_cast<std::size_t>(std::max(block.arc_steps, 0)));
    LinePlan plan;
    std::int32_t x = block.arc_a.raw();
    std::int32_t y = block.arc_b.raw();
    std::int32_t heading = 0;

    for (std::int32_t index = 0; index < block.arc_steps; ++index) {
        heading = wrapping_add(heading, entity.arc[static_cast<std::size_t>(index)].angle_change);
        LineSegment& segment = plan.segments[static_cast<std::size_t>(index)];
        segment.x = x;
        segment.y = y;
        segment.heading = heading;
        segment.sine = sine_of(heading);
        segment.neg_cosine = wrapping_neg(cosine_of(heading));
        x = wrapping_add(x, wrapping_mul(segment.sine, 8));
        y = wrapping_add(y, wrapping_mul(segment.neg_cosine, 8));
        segment.end_x = x;
        segment.end_y = y;
    }

    plan.heading = heading;
    // The segments after the last wrap swing as one: the free part.
    std::int32_t free_length = block.arc_phase % SEGMENT_LENGTH;
    std::int32_t free_index = block.arc_steps - 1;
    while (free_index > 0 && entity.arc[static_cast<std::size_t>(free_index - 1)].flag == 0) {
        --free_index;
        free_length = wrapping_add(free_length, SEGMENT_LENGTH);
    }

    plan.free_length = free_length;
    plan.free_index = free_index;
    return plan;
}

bool landscape_solid(const MatchState& match, std::int32_t x, std::int32_t y) {
    const CollisionMask& mask = match.landscape.mask;
    if (x < 0 || x >= mask.width || y < 0 || y >= mask.height) {
        return false;
    }

    const std::size_t at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x >> 3);
    assert(at < mask.rows.size());
    return ((mask.rows[at] >> (x & 7)) & 1) != 0;
}

std::int32_t cast_ray(const MatchState& match, std::int32_t x, std::int32_t y, std::int32_t dx, std::int32_t dy,
                      std::int32_t steps) {
    for (std::int32_t step = 0; step <= steps; ++step) {
        if (landscape_solid(match, x >> 16, y >> 16)) {
            return step;
        }

        x = wrapping_add(x, dx);
        y = wrapping_add(y, dy);
    }

    return -1;
}

bool attach_line(MatchState& match, EntityBase& entity, std::int32_t x, std::int32_t y, std::int32_t length,
                 std::int32_t angle) {
    EntityBlock& block = entity.block;
    block.arc_phase = length;
    block.arc_b = Fixed::from_raw(y);
    block.arc_a = Fixed::from_raw(x);
    const std::int32_t steps = steps_for(length);
    block.arc_steps = steps;

    if (steps > MAX_LINE_STEPS) {
        return false;
    }

    if (steps < 1) {
        match.unported.note("a line of no steps");
        return false;
    }

    entity.arc.assign(static_cast<std::size_t>(steps), ArcStep{});
    entity.arc.front().angle_change = angle;
    block.angle = static_cast<std::uint32_t>(wrapping_sub(angle, 0x8000) & 0xFFFF);
    block.projectile_physics = 1;

    if (match.settings.rules().line_wakes_resting() && block.resting > 0) {
        block.resting = 0;
    }

    return true;
}

bool hold_line_around(MatchState& match, ObjectId self, std::int32_t x, std::int32_t y) {
    constexpr std::int32_t PIXEL = Fixed::ONE_RAW;
    EntityBase& entity = *entity_of(match, self);
    EntityBlock& block = entity.block;
    const std::int32_t start_x = block.x.raw();
    const std::int32_t start_y = block.y.raw();

    for (std::int32_t row = -PIXEL; row <= PIXEL; row += PIXEL) {
        for (std::int32_t column = -PIXEL; column <= PIXEL; column += PIXEL) {
            move_to(match, self, Fixed::from_raw(wrapping_add(start_x, column)),
                    Fixed::from_raw(wrapping_add(start_y, row)));

            if (block.projectile_physics != 0) {
                continue;
            }

            // From the anchor to where the entity is now. WA.exe also divides
            // both by the length (its quotients unused); the length bounds
            // them, so neither can fault.
            const Fixed off_x = Fixed::from_raw(wrapping_sub(block.x.raw(), x));
            const Fixed off_y = Fixed::from_raw(wrapping_sub(block.y.raw(), y));
            const math::Angle angle = math::atan2(off_x, Fixed::from_raw(wrapping_neg(off_y.raw())));
            const std::int32_t length = math::distance(off_x, off_y).raw();
            if (length < SHORTEST_LINE) {
                continue;
            }

            const std::int32_t sine = math::sine(angle).raw();
            const std::int32_t cosine = math::cosine(angle).raw();

            for (const std::int32_t reach : {length, wrapping_sub(length, PIXEL)}) {
                if (move_to(match, self, Fixed::from_raw(wrapping_add(x, mul16(reach, sine))),
                            Fixed::from_raw(wrapping_sub(y, mul16(reach, cosine))))) {
                    return attach_line(match, entity, x, y, reach, angle.units);
                }
            }
        }
    }

    move_to(match, self, Fixed::from_raw(start_x), Fixed::from_raw(start_y));
    return false;
}

bool set_line_length(MatchState& match, ObjectId self, std::int32_t length) {
    EntityBase& entity = *entity_of(match, self);
    EntityBlock& block = entity.block;
    if (block.projectile_physics == 0 || length < SHORTEST_LINE) {
        return false;
    }

    const std::int32_t steps = steps_for(length);
    const bool longer = length >= block.arc_phase;
    if (longer && steps > MAX_LINE_STEPS) {
        return false;
    }

    // Lengthened, the line goes on along its last segment; shortened, along
    // the segment it now ends in.
    const std::int32_t last = (longer ? block.arc_steps : steps) - 1;
    std::int32_t x = block.arc_a.raw();
    std::int32_t y = block.arc_b.raw();
    std::int32_t heading = 0;
    for (std::int32_t index = 0; index < last; ++index) {
        heading = wrapping_add(heading, step_at(entity, index).angle_change);
        x = wrapping_add(x, wrapping_mul(sine_of(heading), 8));
        y = wrapping_add(y, wrapping_mul(wrapping_neg(cosine_of(heading)), 8));
    }

    const std::int32_t rest =
        wrapping_add(wrapping_sub(length, wrapping_mul(last + 1, SEGMENT_LENGTH)), SEGMENT_LENGTH);
    heading = wrapping_add(heading, step_at(entity, std::max(last, 0)).angle_change);
    const std::int32_t end_y = wrapping_add(y, mul16(wrapping_neg(cosine_of(heading)), rest));
    const std::int32_t end_x = wrapping_add(x, mul16(sine_of(heading), rest));
    if (!move_to(match, self, Fixed::from_raw(end_x), Fixed::from_raw(end_y))) {
        return false;
    }

    if (static_cast<std::size_t>(steps) > entity.arc.size()) {
        entity.arc.resize(static_cast<std::size_t>(steps), ArcStep{});
    } else {
        entity.arc.resize(static_cast<std::size_t>(steps));
    }

    block.arc_steps = steps;
    // The swing keeps its momentum: the speed scales with the length.
    const auto scale =
        static_cast<std::int32_t>((static_cast<std::int64_t>(block.arc_phase) * Fixed::ONE_RAW) / length);
    block.speed_x = Fixed::from_raw(mul16(block.speed_x.raw(), scale));
    block.speed_y = Fixed::from_raw(mul16(block.speed_y.raw(), scale));
    block.arc_phase = length;
    return true;
}

void swing_on_line(MatchDelivery& delivery, ObjectId self) {
    MatchState& match = delivery.context();
    LinePlan plan = plan_line(*entity_of(match, self));
    if (lost_hold(match, self, *entity_of(match, self), plan)) {
        arc_gap(delivery, self);
    }

    EntityBase* entity = entity_of(match, self);
    EntityBlock& block = entity->block;
    if (block.projectile_physics == 0) {
        return;
    }

    block.speed_x = block.speed_x * block.air_resistance;
    block.speed_y = block.speed_y * block.air_resistance;
    std::int32_t time_left = Fixed::ONE_RAW;

    for (std::int32_t walk = 1;; ++walk) {
        const ObjectId hit = walk_line(match, self, *entity, plan, time_left);
        if (hit != NO_OBJECT) {
            arc_hit(delivery, self, hit);
        }

        if (walk >= MOST_WALKS || time_left == 0) {
            break;
        }

        plan = plan_line(*entity);
    }

    // The entity faces along the line; swinging up near the top, it slows.
    std::int32_t heading = 0;

    for (const ArcStep& step : entity->arc) {
        heading = wrapping_add(heading, step.angle_change);
    }

    block.angle = static_cast<std::uint32_t>(wrapping_sub(heading, 0x8000) & 0xFFFF);
    std::int32_t angle = heading & 0xFFFF;
    std::int32_t along =
        wrapping_add(mul16(block.speed_y.raw(), sine_of(angle)), mul16(block.speed_x.raw(), cosine_of(angle)));
    if (angle > 0x8000) {
        angle = Fixed::ONE_RAW - angle;
        along = wrapping_neg(along);
    }

    if (angle < block.boost_angle && along < 0) {
        block.speed_x = Fixed::from_raw(wrapping_mul(block.speed_x.raw(), 19) / 20);
        block.speed_y = Fixed::from_raw(wrapping_mul(block.speed_y.raw(), 19) / 20);
    }

    block.spin = 0;
}

}  // namespace wh::sim
