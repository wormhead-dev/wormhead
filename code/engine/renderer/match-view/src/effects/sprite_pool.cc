// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/sprite_pool.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

}  // namespace

// The sprite pool's message SPAWN_PARTICLE.
bool SpritePool::add(const PoolSprite& sprite) {
    if (count_ >= CAPACITY) {
        return false;
    }

    sprites_[count_++] = sprite;
    return true;
}

// Message PRESENTATION.
void SpritePool::tick() {
    for (PoolSprite& sprite : std::span(sprites_).first(count_)) {
        sprite.frame = wrapping_add(sprite.frame, sprite.frame_step);
        sprite.x += sprite.speed_x;
        sprite.y += sprite.speed_y;
        sprite.speed_x += sprite.accel_x;
        sprite.speed_y += sprite.accel_y;
    }

    for (std::size_t index = 0; index < count_;) {
        if (sprites_[index].frame >= sprites_[index].last_frame) {
            sprites_[index] = sprites_[--count_];
        } else {
            ++index;
        }
    }
}

// Message RENDER.
void SpritePool::draw(std::int32_t between_steps, renderer::DrawList& list) const {
    for (const PoolSprite& sprite : sprites()) {
        const std::int32_t frame = wrapping_add(scaled(sprite.frame_step, between_steps), sprite.frame);
        if (frame >= sprite.last_frame) {
            continue;
        }

        list.push(
            renderer::WorldSprite{
                .key = sprite.key,
                .x = Fixed::from_raw(wrapping_add(scaled(sprite.speed_x.raw(), between_steps), sprite.x.raw())),
                .y = Fixed::from_raw(wrapping_add(scaled(sprite.speed_y.raw(), between_steps), sprite.y.raw())),
                .sprite = sprite.sprite,
                .phase = frame},
            sprite.readable);
    }
}

}  // namespace wh::renderer::match_view
