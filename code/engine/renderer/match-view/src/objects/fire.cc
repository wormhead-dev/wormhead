// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <algorithm>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

// Where the fire is drawn: ahead by its speed and the wind (or twice the
// gravity), slowed to 0.9 and then 0.99945, for the frame's fraction.
std::int32_t ahead(std::int32_t place, std::int32_t speed, std::int32_t between_frames) {
    constexpr std::int32_t SLOWED = 0xE666;
    constexpr std::int32_t SETTLED = 0xFFDC;
    return wrapping_add(scaled(scaled(scaled(speed, SLOWED), SETTLED), between_frames), place);
}

}  // namespace

FirePlace fire_place(const FireScene& fire) {
    const std::int32_t x = ahead(fire.x.raw(), wrapping_add(fire.speed_x.raw(), fire.wind.raw()), fire.between_frames);
    const std::int32_t y = ahead(
        fire.y.raw(), wrapping_add(fire.speed_y.raw(), math::wrapping_mul(fire.gravity.raw(), 2)), fire.between_frames);
    if (fire.blown) {
        return {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)};
    }

    const std::int32_t jitter_x = fire.jitter_x.raw();
    const std::int32_t jitter_y = fire.jitter_y.raw();
    return {.x = Fixed::from_raw(wrapping_add(wrapping_sub(jitter_x, scaled(jitter_x, fire.between_frames)), x)),
            .y = Fixed::from_raw(wrapping_add(wrapping_sub(jitter_y, scaled(jitter_y, fire.between_frames)), y))};
}

// A fire's message RENDER. A blown fire flies as petrol-4.spr (123) to petrol-1.spr
// by a third of its speed, turned to its way; a resting one burns as
// petrol6.spr (129) to petrol3.spr as it cools, shaking toward its jitter.
void draw_fire(const FireScene& fire, FireLook& look, renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0x110000;
    constexpr std::int32_t FLYING_SPRITE = std::to_underlying(ids::Sprite::PETROL_4);
    constexpr std::int32_t BURNING_SPRITE = std::to_underlying(ids::Sprite::PETROL6);
    constexpr std::int32_t FASTEST = 0x30000;
    constexpr std::int32_t SPEED_SHARE = 3;
    constexpr std::int32_t HEAT_STEPS = 4;
    constexpr std::uint32_t ANGLE_BITS = 0xFFFF;
    const FirePlace place = fire_place(fire);
    const std::int32_t x = place.x.raw();
    const std::int32_t y = place.y.raw();
    const renderer::SortKey key{wrapping_add(fire.key, FIRST_KEY)};

    if (fire.blown) {
        if (fire.speed_x.raw() != 0 || fire.speed_y.raw() != 0) {
            look.angle = math::atan2(fire.speed_x, Fixed::from_raw(math::wrapping_neg(fire.speed_y.raw()))).units;
        }

        const std::int32_t speed =
            wrapping_add(math::wrapping_abs(fire.speed_y.raw()), math::wrapping_abs(fire.speed_x.raw())) / SPEED_SHARE;
        const std::int32_t step = speed < 0 ? 0 : std::min(speed, FASTEST);
        static_cast<void>(list.push(renderer::WorldSprite{
            .key = key,
            .x = Fixed::from_raw(x),
            .y = Fixed::from_raw(y),
            .sprite = static_cast<std::uint32_t>(FLYING_SPRITE - (step >> Fixed::WHOLE_SHIFT)),
            .phase = static_cast<std::int32_t>(static_cast<std::uint32_t>(look.angle) & ANGLE_BITS)}));
        return;
    }

    const std::int32_t cooled = math::wrapping_mul(fire.heat, HEAT_STEPS) >> Fixed::WHOLE_SHIFT;
    static_cast<void>(
        list.push(renderer::WorldSprite{.key = key,
                                        .x = place.x,
                                        .y = place.y,
                                        .sprite = static_cast<std::uint32_t>(wrapping_sub(BURNING_SPRITE, cooled)),
                                        .phase = fire.flicker}));
}

}  // namespace wh::renderer::match_view
