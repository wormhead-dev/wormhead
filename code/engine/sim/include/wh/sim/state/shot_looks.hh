// SPDX-License-Identifier: GPL-3.0-or-later
// The looks some flights keep in a shot's other settings: a homing shot's
// second look, a walking shot's flying sprites and lift, and a burrowing
// shot's digging sprites. The sim and the renderer both read them here.
#pragma once

#include <wh/sim/state/projectile.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// A homing shot's sprite and spin once it starts homing, in the words a
// bouncing shot keeps its bounce and friction in.
struct HomingLook {
    std::int32_t sprite = 0;
    std::int32_t spin = 0;  // a spin mode, as the shot's own
};

[[nodiscard]] constexpr HomingLook homing_look(const ShotConfig& shot) {
    return {.sprite = shot.bounce_percent, .spin = shot.friction_percent};
}

constexpr void set_homing_look(ShotConfig& shot, const HomingLook& look) {
    shot.bounce_percent = look.sprite;
    shot.friction_percent = look.spin;
}

// A walking shot's two sprites in the air, taken in turn. A shot with a
// first sprite is one the fire key takes into the air.
using WalkSprites = std::array<std::int32_t, 2>;

[[nodiscard]] constexpr WalkSprites walk_sprites(const ShotConfig& shot) {
    return {shot.air_sprite, shot.second_air_sprite};
}

constexpr void set_walk_sprites(ShotConfig& shot, const WalkSprites& sprites) {
    shot.air_sprite = sprites[0];
    shot.second_air_sprite = sprites[1];
}

[[nodiscard]] constexpr bool takes_to_the_air(const ShotConfig& shot) { return walk_sprites(shot)[0] != 0; }

// How far a walking shot is drawn above where it walks, in pixels (negative
// is up), in the word a bouncing shot counts its bounces in.
[[nodiscard]] constexpr std::int32_t walk_lift(const ShotConfig& shot) { return shot.bounces_left; }

constexpr void set_walk_lift(ShotConfig& shot, std::int32_t pixels) { shot.bounces_left = pixels; }

// A burrowing shot's sprite before it digs, then the three it digs through,
// in the four words a bouncing shot keeps its bounce settings in.
using DigSprites = std::array<std::int32_t, 4>;

[[nodiscard]] constexpr DigSprites dig_sprites(const ShotConfig& shot) {
    return {shot.unknown_1, static_cast<std::int32_t>(shot.bounce_directions), shot.reflect_percent, shot.unknown_2};
}

constexpr void set_dig_sprites(ShotConfig& shot, const DigSprites& sprites) {
    shot.unknown_1 = sprites[0];
    shot.bounce_directions = static_cast<std::uint32_t>(sprites[1]);
    shot.reflect_percent = sprites[2];
    shot.unknown_2 = sprites[3];
}

}  // namespace wh::sim
