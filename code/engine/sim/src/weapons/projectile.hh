// SPDX-License-Identifier: GPL-3.0-or-later
// A projectile (the projectile, class tag 11): a weapon's shot in flight.
// a projectile's construction builds it under the object with registry keys (0,
// 25); its handler flies it, and it explodes when it hits what its shot
// explodes on, when its fuse runs out, or when it stops on some flights.
#pragma once

#include <match/handlers.hh>
#include <weapons/weapon_settings.hh>
#include <world/collision.hh>

#include <wh/sim/state/projectile.hh>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

// A bouncing shot's bounce sound, in the word other shots read otherwise.
[[nodiscard]] constexpr std::int32_t bounce_sound(const ShotConfig& shot) { return shot.unknown_1; }

constexpr void set_bounce_sound(ShotConfig& shot, std::int32_t sound) { shot.unknown_1 = sound; }

// A burrowing shot's digging loop, in the word other shots keep their
// friction in.
[[nodiscard]] constexpr std::int32_t digging_sound(const ShotConfig& shot) { return shot.friction_percent; }

constexpr void set_digging_sound(ShotConfig& shot, std::int32_t sound) { shot.friction_percent = sound; }

// A projectile's entity state: it flies; it explodes at its next frame; or, for
// a shot whose fragments wait, it explodes then with its fragments held back.
enum class ProjectileState : std::int32_t {
    FLYING = 0,
    EXPLODING = 1,
    WAITED = 2,
};

[[nodiscard]] inline ProjectileState shot_state(const EntityBlock& entity) {
    return static_cast<ProjectileState>(entity.state);
}

inline void set_shot_state(EntityBlock& entity, ProjectileState state) { entity.state = std::to_underlying(state); }

// The shot of `weapon`, unless the weapons already flying weigh too much
// (past 700). The delivering object fired it.
void launch_projectile(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

// A projectile's construction under `owner` with `shots`, unless the weapons already flying weigh too much
// (before logic version 60 the match then shows a message).
void drop_projectile(MatchDelivery& delivery, ObjectId owner, const ShotSet& shots, const LaunchParams& launch);

// Set at the match's start, clear from logic version 266, set from 52, and
// below it as the participants' builds say; while clear, a shot that
// explodes where it is launched holds the physics.
[[nodiscard]] bool launch_explosion_holds_physics(const MatchState& match);

// When it runs into something: the physics moved it into `other`. It explodes on what
// its shot hits, bounces off the sides its shot names, and otherwise
// collides as any entity; the hit always counts.
bool projectile_confirm_hit(Projectile& projectile, ObjectId other, HitSide direction, MatchDelivery& delivery);

// In or out of the water: it started or stopped floating. Only the camera
// follows, once its skip has been cleared.
void projectile_floating_changed(Projectile& projectile);

}  // namespace wh::sim
