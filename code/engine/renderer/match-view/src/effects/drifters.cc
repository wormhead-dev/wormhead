// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/drifters.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;

constexpr std::uint32_t WHOLE_PART = 0xFFFF0000;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

}  // namespace

void draw_scatter_ring(const ScatterRing& ring, std::int32_t between_frames, renderer::DrawList& list) {
    const std::int32_t speed_y =
        ring.lift_first ? wrapping_add(ring.lift.raw(), ring.speed_y.raw()) : ring.speed_y.raw();

    if (static_cast<std::int32_t>(static_cast<std::uint32_t>(ring.age) & WHOLE_PART) >= Fixed::ONE_RAW) {
        return;
    }

    static_cast<void>(list.push(renderer::WorldSprite{
        .key = ring.key,
        .x = Fixed::from_raw(wrapping_add(scaled(ring.speed_x.raw(), between_frames), ring.x.raw())),
        .y = Fixed::from_raw(wrapping_add(scaled(speed_y, between_frames), ring.y.raw())),
        .sprite = ring.sprite,
        .phase = wrapping_add(scaled(ring.age_step, between_frames), ring.age)}));
}

void draw_decor(const Decor& decor, std::int32_t between_frames, std::int32_t detail, renderer::DrawList& list) {
    constexpr std::int32_t VISIBLE_DETAIL = 5;
    constexpr std::int32_t WIND_GAIN = 10;

    if (detail != VISIBLE_DETAIL) {
        return;
    }

    const std::int32_t speed = wrapping_add(decor.drift.raw(), wrapping_mul(decor.wind.raw(), WIND_GAIN));
    static_cast<void>(list.push(
        renderer::WorldSprite{.key = decor.key,
                              .x = Fixed::from_raw(wrapping_add(scaled(speed, between_frames), decor.x.raw())),
                              .y = decor.y,
                              .sprite = decor.sprite,
                              .phase = decor.phase}));
}

}  // namespace wh::renderer::match_view
