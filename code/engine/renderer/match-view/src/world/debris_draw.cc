// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/debris_draw.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/wrapping.hh>

#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;

// The first particle sorts at 0x19FFFF, each next one a step in front; the
// whole layer 0x10000 further back when its depth is 50 or more.
constexpr std::int32_t FIRST_KEY = 0x19FFFF;
constexpr std::int32_t DEEP_LAYER_SHIFT = 0x10000;
constexpr Fixed DEEP_LAYER = Fixed::from_int(50);
constexpr std::uint32_t DEBRIS_SPRITE = std::to_underlying(ids::Sprite::DEBRIS);
constexpr std::uint32_t MINE_DEBRIS_SPRITE = std::to_underlying(ids::Sprite::FALLOUT);

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> 16);
}

}  // namespace

// The landscape entity's debris.
void draw_debris(const DebrisScene& scene, renderer::DrawList& list) {
    const std::int32_t layer_shift = scene.parallax_depth >= DEEP_LAYER ? DEEP_LAYER_SHIFT : 0;
    std::int32_t key = FIRST_KEY;

    for (const DebrisParticle& particle : scene.particles) {
        const std::int32_t step_x =
            scaled(scaled(particle.x_velocity.raw(), particle.parallax_scale.raw()), scene.between_steps);
        const std::int32_t step_y = scaled(particle.y_velocity.raw(), scene.between_steps);
        list.push(renderer::LayerSprite{
            .key = renderer::SortKey{key + layer_shift},
            .projection = renderer::LayerSprite::OVERRIDE_X | renderer::LayerSprite::PARALLAX,
            .x = Fixed::from_raw(wrapping_add(particle.x.raw(), step_x)),
            .y = Fixed::from_raw(wrapping_add(particle.y.raw(), step_y)),
            .override_depth = scene.parallax_depth,
            .sprite = scene.sudden_death_mine ? MINE_DEBRIS_SPRITE : DEBRIS_SPRITE,
            .phase = wrapping_add(particle.phase, scaled(scene.between_steps, particle.fall_rate))});
        --key;
    }
}

}  // namespace wh::renderer::match_view
