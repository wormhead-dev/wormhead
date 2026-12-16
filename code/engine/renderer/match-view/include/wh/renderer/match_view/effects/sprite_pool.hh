// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::SpritePool -- the match's 64 animated sprites that
// fly a set course: explosion flashes, the words over big explosions, footstep
// dust. WA.exe keeps them in one listener object (registry key (0, 26)), adds
// one per message SPAWN_PARTICLE, moves them all on its message PRESENTATION and draws them on its
// message RENDER.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

// One sprite.
struct PoolSprite {
    renderer::SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};    // per step
    math::Fixed speed_y{};
    math::Fixed accel_x{};    // added to the speed every step
    math::Fixed accel_y{};
    std::int32_t frame = 0;   // the animation's place, 16.16
    std::int32_t last_frame = 0;  // the sprite goes once its frame reaches this
    std::int32_t frame_step = 0;  // per step
    std::uint32_t sprite = 0;
    bool readable = false;  // the word over an explosion, not a flash or dust

    friend constexpr bool operator==(const PoolSprite&, const PoolSprite&) = default;
};

class SpritePool {
public:
    static constexpr std::size_t CAPACITY = 64;

    // Message SPAWN_PARTICLE: the sprite joins while fewer than 64 fly; false when full.
    bool add(const PoolSprite& sprite);
    // Message PRESENTATION: every sprite moves on a step, its animation too; then a
    // sprite whose frame reached its last is replaced by the last sprite,
    // which is looked at again.
    void tick();
    // Message RENDER: each sprite whose frame between steps is before its last.
    void draw(std::int32_t between_steps, renderer::DrawList& list) const;

    [[nodiscard]] std::span<const PoolSprite> sprites() const { return std::span(sprites_).first(count_); }

private:
    std::array<PoolSprite, CAPACITY> sprites_{};
    std::size_t count_ = 0;
};

}  // namespace wh::renderer::match_view
