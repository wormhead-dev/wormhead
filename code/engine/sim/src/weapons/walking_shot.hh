// SPDX-License-Identifier: GPL-3.0-or-later
// A walking shot (delivery 3: the sheep, the Super Sheep, the Mad Cow, the
// Old Woman): it walks along the ground, jumps at walls and drops, takes the
// crates it passes for the worm that fired it, and some take to the air on
// the fire key (it and the functions under it).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

#include <cstdint>

namespace wh::sim {

// How a walking shot reads the words a bouncing shot reads as its bounce
// settings.
[[nodiscard]] constexpr std::uint32_t flying_layers(const ShotConfig& shot) {
    return static_cast<std::uint32_t>(shot.bounce_percent);  // what it collides with in the air
}

[[nodiscard]] constexpr std::int32_t walk_speed_percent(const ShotConfig& shot) {
    return shot.friction_percent;  // of two pixels a frame
}

[[nodiscard]] constexpr std::int32_t climb_pixels(const ShotConfig& shot) {
    return shot.unknown_1;  // the most it steps up or down a frame
}

// Where the ground ends under it: it jumps at this angle in
// degrees when it is positive, explodes when it is negative.
[[nodiscard]] constexpr std::int32_t drop_jump_degrees(const ShotConfig& shot) {
    return static_cast<std::int32_t>(shot.bounce_directions);
}

[[nodiscard]] constexpr std::int32_t drop_jump_power(const ShotConfig& shot) { return shot.reflect_percent; }

[[nodiscard]] constexpr std::int32_t drop_jump_sound(const ShotConfig& shot) { return shot.unknown_2; }

// Where it is stuck: it jumps at this angle in degrees when it
// is positive, explodes when it is negative; at 1 it does not jump at drops.
[[nodiscard]] constexpr std::int32_t stuck_jump_degrees(const ShotConfig& shot) { return shot.bounce_explosion_push; }

[[nodiscard]] constexpr std::int32_t stuck_jump_power(const ShotConfig& shot) { return shot.bounce_explosion_size; }

[[nodiscard]] constexpr std::int32_t stuck_jump_sound(const ShotConfig& shot) { return shot.bounce_explosion_variance; }

// The same words written for a walking shot.
constexpr void set_flying_layers(ShotConfig& shot, std::uint32_t layers) {
    shot.bounce_percent = static_cast<std::int32_t>(layers);
}

constexpr void set_walk_speed_percent(ShotConfig& shot, std::int32_t percent) { shot.friction_percent = percent; }

constexpr void set_climb_pixels(ShotConfig& shot, std::int32_t pixels) { shot.unknown_1 = pixels; }

// A jump where the ground ends or where the shot is stuck: its angle in
// degrees, its power and the sound it makes.
struct ShotJump {
    std::int32_t degrees = 0;
    std::int32_t power = 0;
    std::int32_t sound = 0;
};

constexpr void set_drop_jump(ShotConfig& shot, const ShotJump& jump) {
    shot.bounce_directions = static_cast<std::uint32_t>(jump.degrees);
    shot.reflect_percent = jump.power;
    shot.unknown_2 = jump.sound;
}

constexpr void set_stuck_jump(ShotConfig& shot, const ShotJump& jump) {
    shot.bounce_explosion_push = jump.degrees;
    shot.bounce_explosion_size = jump.power;
    shot.bounce_explosion_variance = jump.sound;
}

// A walking shot's frame after its physics: it takes the crates it touches,
// flies when it is in the air and walks otherwise, and counts down to its
// gas.
void walk_frame(Projectile& projectile, MatchDelivery& delivery);

// It (and the whole frame of delivery 5): the shot takes the crates it
// touches for the worm that fired it; between logic versions 210 and 484 a
// Double Time it takes adds a share of its fuse.
void collect_crates_in_flight(Projectile& projectile, MatchDelivery& delivery);

// The fire key takes a shot that can
// fly into the air, where its team's turn keys steer it.
void take_off(Projectile& projectile, MatchDelivery& delivery);

// A flying shot lands, keeping a third of its speed, and walks on facing
// the way it flew.
void land(Projectile& projectile, MatchDelivery& delivery);

}  // namespace wh::sim
