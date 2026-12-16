// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/crosshair.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/rules.hh>

#include <optional>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t HALF_TURN = 0x20000;  // the aim's units
constexpr std::uint32_t WHOLE_PART = 0xFFFF0000;
constexpr std::int32_t HALF_PIXEL = 0x8000;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::int32_t rounded(std::int32_t raw) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapping_add(raw, HALF_PIXEL)) & WHOLE_PART);
}

struct Ray {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t dx = 0;
    std::int32_t dy = 0;
};

// The unit vector of an aim angle turned to face the worm's way, at half of it
// in the sine table's units.
Ray along(std::int32_t angle, std::int32_t facing, std::int32_t x, std::int32_t y) {
    const std::int32_t turned = facing < 0 ? wrapping_sub(HALF_TURN, angle) : angle;
    const math::Angle half{static_cast<std::uint16_t>(turned / 2)};
    return {.x = x, .y = y, .dx = math::sine(half).raw(), .dy = math::cosine(half).raw()};
}

// The crosshair's base: 14 pixels out along the shown angle.
Ray crosshair_ray(const CrosshairScene& worm, std::int32_t shown_angle) {
    constexpr std::int32_t OUT = 14;
    Ray ray = along(shown_angle, worm.facing, worm.x.raw(), worm.y.raw());
    ray.x = wrapping_add(ray.x, wrapping_mul(OUT, ray.dx));
    ray.y = wrapping_add(ray.y, wrapping_mul(OUT, ray.dy));
    return ray;
}

void step_out(Ray& ray, std::int32_t pixels) {
    ray.x = wrapping_add(ray.x, wrapping_mul(pixels, ray.dx));
    ray.y = wrapping_add(ray.y, wrapping_mul(pixels, ray.dy));
}

// Where an aimed weapon's shot leaves, without its waver, by the weapon's type.
Ray launch_ray(const CrosshairScene& worm, const LandProbe& land) {
    constexpr std::int32_t LAUNCHER_OUT = 14;
    constexpr std::int32_t LONGBOW_OUT = 6;
    constexpr std::int32_t FLAME_AHEAD = 0x30000;
    constexpr std::int32_t FLAME_PROBES = 8;
    Ray ray = along(worm.aim_angle, worm.facing, worm.x.raw(), worm.y.raw());

    switch (static_cast<sim::AimedType>(worm.weapon.type)) {
    case sim::AimedType::BAZOOKA:
    case sim::AimedType::HOMING_PIGEON:
        step_out(ray, LAUNCHER_OUT);
        break;
    case sim::AimedType::FLAME_THROWER: {
        // Out of the landscape, a pixel at a time, at most 8.
        ray.x = wrapping_add(ray.x, wrapping_mul(FLAME_AHEAD, worm.facing));
        std::int32_t steps = 0;
        while (land.solid_at(wrapping_add(ray.x, wrapping_mul(steps, ray.dx)) >> Fixed::WHOLE_SHIFT,
                             wrapping_add(ray.y, wrapping_mul(steps, ray.dy)) >> Fixed::WHOLE_SHIFT) == 0) {
            if (++steps >= FLAME_PROBES) {
                break;
            }
        }

        step_out(ray, steps);
        break;
    }
    case sim::AimedType::LONGBOW:
        step_out(ray, LONGBOW_OUT);
        break;
    case sim::AimedType::MORTAR:
    case sim::AimedType::HOMING_MISSILE:
        if (sim::Rules{worm.logic_version}.launch_ahead_of_worm()) {
            step_out(ray, LAUNCHER_OUT);
        }

        break;
    default:
        break;
    }

    return ray;
}

// Where the laser sight starts and runs, for the weapons that have one.
std::optional<Ray> laser_ray(const CrosshairScene& worm, const LandProbe& land) {
    const auto firing = static_cast<sim::FiringMode>(worm.weapon.options);
    const bool from_worm = (worm.weapon.aim_style == sim::AimStyle::AIMED && firing == sim::FiringMode::GUNFIRE) ||
                           (worm.weapon.aim_style == sim::AimStyle::IN_PLACE &&
                            static_cast<sim::InPlaceType>(worm.weapon.type) == sim::InPlaceType::KAMIKAZE);
    if (from_worm) {
        return along(worm.shown_angle, worm.facing, worm.x.raw(), worm.y.raw());
    }

    if (worm.weapon.aim_style == sim::AimStyle::AIMED && firing == sim::FiringMode::FIXED_SPEED) {
        return launch_ray(worm, land);
    }

    return std::nullopt;
}

// The laser sight: a dot every 20 pixels from the frame's place in the cycle,
// out to 400 or the water.
void draw_laser(const CrosshairScene& worm, const Ray& ray, renderer::DrawList& list) {
    constexpr std::uint32_t CYCLE = 20;
    constexpr std::int32_t REACH = 400;
    constexpr std::int32_t KEY = 0x160000;
    const auto water = Fixed::from_int(worm.water_level).raw();

    for (auto step = static_cast<std::int32_t>(worm.frame % CYCLE); step <= REACH;
         step += static_cast<std::int32_t>(CYCLE)) {
        const std::int32_t y = wrapping_add(ray.y, wrapping_mul(step, ray.dy));
        if (y >= water) {
            return;
        }

        static_cast<void>(
            list.push(renderer::OutlinedDot{.key = renderer::SortKey{KEY},
                                            .fill_colour = worm.dot_fill,
                                            .outline_colour = worm.dot_outline,
                                            .x = Fixed::from_raw(wrapping_add(ray.x, wrapping_mul(step, ray.dx))),
                                            .y = Fixed::from_raw(y)}));
    }
}

// One sprite every 1.05 of the distance per whole unit of power, from its
// fraction.
void draw_power_trail(std::int32_t power, const Ray& base, std::int32_t reach_x, std::int32_t reach_y,
                      renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0xC0001;
    constexpr std::uint32_t SPRITE = std::to_underlying(ids::Sprite::BLOB);
    constexpr std::int32_t SPACING = 68812;  // 1.05
    constexpr std::int32_t SIXTEENTHS = 16;
    constexpr std::int32_t COUNT_SHIFT = 12;
    constexpr std::int32_t FRACTION_BITS = 0xFFF;
    const std::int32_t count = static_cast<std::int16_t>(power >> COUNT_SHIFT);
    const std::int32_t fraction = power & FRACTION_BITS;
    for (std::int32_t index = 0; index < count; ++index) {
        const std::int32_t along = wrapping_add(fraction, wrapping_mul(index, SPACING) / SIXTEENTHS);
        static_cast<void>(
            list.push(renderer::WorldSprite{.key = renderer::SortKey{wrapping_add(FIRST_KEY, index)},
                                            .x = Fixed::from_raw(rounded(wrapping_add(scaled(along, reach_x), base.x))),
                                            .y = Fixed::from_raw(rounded(wrapping_add(scaled(along, reach_y), base.y))),
                                            .sprite = SPRITE,
                                            .phase = wrapping_mul(index, Fixed::ONE_RAW) / SIXTEENTHS},
                      true));
    }
}

}  // namespace

void keep_crosshair_look(CrosshairLook& look, std::int32_t ramp, std::int32_t shown_angle, std::int32_t facing,
                         std::uint8_t facing_right) {
    if (ramp == 0) {
        look.eased_from = Fixed::ONE_RAW;
    }

    look.last_facing_right = facing_right;
    look.last_facing = facing;
    look.last_ramp = ramp;
    look.last_angle = shown_angle;
}

void draw_crosshair(const CrosshairScene& worm, CrosshairLook& look, const LandProbe& land, renderer::DrawList& list) {
    constexpr std::int32_t EASE_KEEP = 0xCCCC;   // 0.8 of the last
    constexpr std::int32_t EASE_TAKE = 0x3333;   // 0.2 of the target
    constexpr std::int32_t REACH = 80;           // pixels at full ramp
    constexpr std::int32_t KEY = 0x10000;
    constexpr std::uint32_t CROSSHAIRS = 0x2000002;
    constexpr std::uint32_t UNFLIPPED = 0x40000;
    constexpr std::uint32_t PHASE_BITS = 0xFFFF;

    if (!worm.holds_weapon || !worm.aiming || (worm.state != sim::WormState::AIMING && !worm.turn_active)) {
        return;
    }

    std::int32_t ramp = worm.ramp;
    std::int32_t angle = worm.shown_angle;
    std::int32_t eased_angle = worm.shown_angle;
    bool mirrored = false;
    if (ramp != 0) {
        if (look.eased_from == Fixed::ONE_RAW) {
            look.eased_from = worm.between_frames;
        }

        std::int32_t elapsed = wrapping_sub(worm.between_frames, look.eased_from);
        std::int32_t target = worm.aim_angle;
        if (elapsed < 0) {
            ramp = look.last_ramp;
            angle = look.last_angle;
            elapsed = wrapping_add(elapsed, Fixed::ONE_RAW);

            if (worm.facing != look.last_facing && look.last_facing_right != worm.facing_right) {
                angle = wrapping_sub(HALF_TURN, angle);
                mirrored = true;

                if (wrapping_sub(angle, target) >= Fixed::ONE_RAW) {
                    target = wrapping_add(target, HALF_TURN);
                }
            }
        }

        ramp =
            wrapping_add(ramp, scaled(elapsed, wrapping_add(wrapping_sub(scaled(EASE_KEEP, ramp), ramp), EASE_TAKE)));
        angle = wrapping_add(angle, scaled(elapsed, wrapping_add(wrapping_sub(scaled(EASE_KEEP, angle), angle),
                                                                 scaled(EASE_TAKE, target))));
        eased_angle = angle;

        if (mirrored) {
            angle = wrapping_sub(HALF_TURN, angle);
        }
    }

    const Ray ray = crosshair_ray(worm, eased_angle);
    const std::int32_t out = wrapping_mul(REACH, ramp);
    const std::int32_t reach_x = scaled(out, ray.dx);
    const std::int32_t reach_y = scaled(out, ray.dy);
    const std::int32_t phase = wrapping_add(angle, wrapping_mul(2, wrapping_sub(Fixed::ONE_RAW, ramp)));

    if (worm.state == sim::WormState::CHARGING) {
        draw_power_trail(worm.power, ray, reach_x, reach_y, list);
    }

    Ray base = ray;
    const bool current_logic = sim::Rules{worm.logic_version}.laser_sight_during_turn();
    if (worm.laser_sight && (current_logic || !worm.turn_active)) {
        if (const auto laser = laser_ray(worm, land)) {
            if ((current_logic || !worm.laser_sight_held_off) && worm.team_shown) {
                draw_laser(worm, *laser, list);
                return;
            }

            // Before logic version 484 the crosshair moves to where the laser
            // would have started.
            if (!current_logic) {
                base = *laser;
            }
        }
    }

    if (ramp == 0) {
        return;
    }

    const bool flipped = (worm.facing < 0) != mirrored;
    static_cast<void>(list.push(
        renderer::WorldSprite{
            .key = renderer::SortKey{KEY},
            .x = Fixed::from_raw(rounded(wrapping_add(reach_x, base.x))),
            .y = Fixed::from_raw(rounded(wrapping_add(reach_y, base.y))),
            .sprite = static_cast<std::uint32_t>(wrapping_add(static_cast<std::int32_t>(CROSSHAIRS), worm.colour)) +
                      (flipped ? 0U : UNFLIPPED),
            .phase = static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapping_mul(phase, 2)) & PHASE_BITS)},
        true));
}

}  // namespace wh::renderer::match_view
