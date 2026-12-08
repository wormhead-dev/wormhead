// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/homing_shot.hh>

#include <match/send.hh>
#include <world/line.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/team_message.hh>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;
// A homing shot flies at most 16 pixels a frame each way.
constexpr std::int32_t TOP_SPEED = 0x100000;
// The pigeon looks up to 300 pixels ahead, in steps of 10, and turns by up to
// 300/700 of a turn's 2^16 units away from the landscape it sees; it then
// flies at 12 pixels a frame.
constexpr std::int32_t LOOK_AHEAD_PIXELS = 300;
constexpr std::int32_t LOOK_STEP = 10;
constexpr std::int32_t LOOK_STEP_COST = 20;
constexpr std::int32_t TURN_DIVISOR = 700;
constexpr std::int32_t AVOIDING_SPEED = 0xC0000;

// The 16.16 product's whole part shifted back, bits 16..47 of the 64-bit product.
std::int32_t scaled(std::int32_t value, std::int32_t by) {
    return static_cast<std::int32_t>((std::int64_t{value} * by) >> 16);
}

std::int32_t limited(std::int32_t speed) { return std::clamp(speed, -TOP_SPEED, TOP_SPEED); }

void set_speed(Projectile& projectile, std::int32_t x, std::int32_t y) {
    projectile.block.homing_speed_x = x;
    projectile.block.homing_speed_y = y;
    projectile.entity.block.speed_x = Fixed::from_raw(x);
    projectile.entity.block.speed_y = Fixed::from_raw(y);
}

// The shot turns toward its target. From its first homing frame it keeps a
// speed of its own, pulled toward the target harder the nearer it is (in map
// widths), and held to 16 pixels a frame along its direction.
void steer(Projectile& projectile, MatchState& match) {
    ProjectileBlock& block = projectile.block;
    const EntityBlock& entity = projectile.entity.block;
    if (block.homing_started == 0) {
        block.homing_speed_x = entity.speed_x.raw();
        block.homing_speed_y = entity.speed_y.raw();
        block.homing_started = 1;
    }

    Fixed toward_x = block.launch.target_x - entity.x;
    Fixed toward_y = block.launch.target_y - entity.y;
    const std::int32_t length = math::normalize(toward_x, toward_y, match.settings.logic_version).raw();
    if (length < Fixed::ONE_RAW) {
        return;
    }

    const std::int32_t width = match.setup.map_width;
    const auto whole = Fixed::from_int(width).raw();
    const std::int32_t left = wrapping_sub(whole, length);
    std::int32_t pull = whole / 4;
    if (left >= whole / 4) {
        pull = std::min(left, whole);
    }

    const auto share = math::divide(pull, width);
    if (!share) {
        match.unported.note("a division WA.exe faults on (a homing shot's pull)");
        return;
    }

    const std::int32_t x = wrapping_add(block.homing_speed_x, wrapping_mul(2, scaled(*share, toward_x.raw())));
    const std::int32_t y = wrapping_add(block.homing_speed_y, wrapping_mul(2, scaled(*share, toward_y.raw())));
    // Held to the top speed along the axis that passed it, the other scaled
    // to keep the direction. Neither quotient's size passes the speed it
    // scales, and its divisor is past the top speed: the 16.16 division cannot fault.
    std::int32_t held_x = limited(x);
    std::int32_t held_y = limited(y);
    if (held_x != x) {
        held_y = math::fixed_divide(scaled(y, held_x), x).value();
    } else if (held_y != y) {
        held_x = math::fixed_divide(scaled(x, held_y), y).value();
    }

    set_speed(projectile, held_x, held_y);
}

// The pigeon steers round the landscape. It looks along its flight for up to
// the target's distance (300 pixels at most), and if it sees ground it turns
// away from it, toward the side with room below or above it within 20 pixels,
// and flies at 12 pixels a frame.
void avoid_landscape(Projectile& projectile, MatchState& match) {
    const ProjectileBlock& block = projectile.block;
    const EntityBlock& entity = projectile.entity.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const std::int32_t version = match.settings.logic_version;
    Fixed toward_x = block.launch.target_x - x;
    Fixed toward_y = block.launch.target_y - y;
    const std::int32_t target_side = toward_x.raw();
    const std::int32_t run = block.homing_speed_x;
    const std::int32_t distance = math::normalize(toward_x, toward_y, version).raw();
    Fixed along_x = Fixed::from_raw(block.homing_speed_x);
    Fixed along_y = Fixed::from_raw(block.homing_speed_y);
    std::int32_t speed = math::normalize(along_x, along_y, version).raw();
    std::int32_t heading = math::atan2(along_x, Fixed::from_raw(math::wrapping_neg(along_y.raw()))).units;
    // Ground just above (-1) or below (1) it, 5 to 20 pixels away.
    std::int32_t ground = 0;

    for (std::int32_t offset = 5; offset < 25; offset += 5) {
        if (landscape_solid(match, x.whole(), y.whole() - offset)) {
            ground = -1;
            break;
        }

        if (landscape_solid(match, x.whole(), y.whole() + offset)) {
            ground = 1;
            break;
        }
    }

    std::int32_t reach = std::min(distance >> 16, LOOK_AHEAD_PIXELS);
    const math::Angle look{static_cast<std::uint16_t>(heading)};
    const std::int32_t step_x = wrapping_mul(LOOK_STEP, math::sine(look).raw());
    const std::int32_t step_y = wrapping_mul(-LOOK_STEP, math::cosine(look).raw());
    std::int32_t ahead_x = x.raw();
    std::int32_t ahead_y = y.raw();
    bool sees_ground = true;
    while (!landscape_solid(match, ahead_x >> 16, ahead_y >> 16)) {
        ahead_x = wrapping_add(ahead_x, step_x);
        ahead_y = wrapping_add(ahead_y, step_y);
        reach -= LOOK_STEP_COST;

        if (reach <= 0) {
            sees_ground = false;
            break;
        }
    }

    if (sees_ground) {
        const bool turn_up =
            ground != 0 ? (run > 0 && ground == 1) || (run < 0 && ground == -1) : target_side > 0 && run > 0;
        heading = turn_up ? wrapping_add(heading, wrapping_mul(-Fixed::ONE_RAW, reach) / TURN_DIVISOR)
                          : wrapping_add(heading, Fixed::from_int(reach).raw() / TURN_DIVISOR);
        speed = AVOIDING_SPEED;
    }

    const math::Angle flight{static_cast<std::uint16_t>(heading)};
    set_speed(projectile, limited(scaled(math::sine(flight).raw(), speed)),
              limited(math::wrapping_neg(scaled(math::cosine(flight).raw(), speed))));
}

}  // namespace

void home(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    ShotConfig& shot = block.shot;
    if (std::int32_t& delay = homing_delay_ms(shot); delay != 0) {
        delay = wrapping_sub(delay, FRAME_MS);

        if (delay <= 0) {
            // Its team hears it lock on and beeps (message CRATE_PINGED).
            if (block.launch.team != 0) {
                send_manager(delivery, CratePinged{.team = block.launch.team});
            }

            delay = 0;
        }

        return;
    }

    std::int32_t& left = homing_left_ms(shot);
    if (left == 0) {
        return;
    }

    switch (homing_of(shot)) {
    case Homing::STRAIGHT:
        steer(projectile, match);
        break;
    case Homing::AROUND_LAND:
        steer(projectile, match);
        avoid_landscape(projectile, match);
        break;
    default:
        break;
    }

    left = wrapping_sub(left, FRAME_MS);

    if (left <= 0) {
        left = 0;
        block.homing_started = 0;
    }
}

}  // namespace wh::sim
