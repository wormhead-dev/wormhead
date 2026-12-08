// SPDX-License-Identifier: GPL-3.0-or-later
// A homing shot (delivery 1: the Homing Missile, the Homing Pigeon, the Magic
// Bullet): after a delay it turns toward its target for a time, and the
// pigeon's kind steers round the landscape on the way (it and the functions
// under it).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

// How a homing shot reads the three words a bouncing shot reads as its
// bounce's explosion.
enum class Homing : std::int32_t {
    NONE = 0,
    STRAIGHT = 1,  // turns toward the target
    AROUND_LAND = 2,  // and then steers round the landscape ahead
};

[[nodiscard]] constexpr Homing homing_of(const ShotConfig& shot) {
    return static_cast<Homing>(shot.bounce_explosion_push);
}

[[nodiscard]] constexpr std::int32_t& homing_delay_ms(ShotConfig& shot) {
    return shot.bounce_explosion_size;  // Before it starts homing
}

[[nodiscard]] constexpr std::int32_t& homing_left_ms(ShotConfig& shot) {
    return shot.bounce_explosion_variance;  // How long it homes
}

// How it homes, after how long, and for how long.
struct HomingSettings {
    Homing homing = Homing::NONE;
    std::int32_t delay_ms = 0;
    std::int32_t left_ms = 0;
};

constexpr void set_homing(ShotConfig& shot, const HomingSettings& settings) {
    shot.bounce_explosion_push = std::to_underlying(settings.homing);
    homing_delay_ms(shot) = settings.delay_ms;
    homing_left_ms(shot) = settings.left_ms;
}

// The trail a homing shot leaves once it starts homing, in the four words
// a bouncing shot reads as its bounce settings.
struct SecondTrail {
    std::int32_t kind = 0;  // a sprite
    std::int32_t rate = 0;
    std::int32_t scale = 0;
    std::int32_t bubble_rate = 0;
};

[[nodiscard]] constexpr SecondTrail second_trail(const ShotConfig& shot) {
    return {.kind = shot.unknown_1,
            .rate = static_cast<std::int32_t>(shot.bounce_directions),
            .scale = shot.reflect_percent,
            .bubble_rate = shot.unknown_2};
}

constexpr void set_second_trail(ShotConfig& shot, const SecondTrail& trail) {
    shot.unknown_1 = trail.kind;
    shot.bounce_directions = static_cast<std::uint32_t>(trail.rate);
    shot.reflect_percent = trail.scale;
    shot.unknown_2 = trail.bubble_rate;
}

// A homing shot's frame after its physics.
void home(Projectile& projectile, MatchDelivery& delivery);

}  // namespace wh::sim
