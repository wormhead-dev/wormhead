// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's drawing of the weapons' entities that show one
// sprite, each from its message-3 handler: the arrow, the prop a dropped weapon
// leaves (spawned for aim style 2 option 3) and the creature a cluster drop
// lets fall (its sub-kind 1), which wears the worm's sprites; with the cluster
// drop's carrier and a level flyer, two visual effects of one sprite. The
// entities are drawn at their place between steps, which a scene holds; the
// effects work out theirs themselves.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer::match_view {

struct ArrowScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;   // its draw order (the handle registry's)
    bool under_water = false;  // underwater_sprite's arrow
    std::int32_t angle = 0;    // the sprite's phase
};

// Arrow.spr turned to its flight.
void draw_arrow(const ArrowScene& arrow, renderer::DrawList& list);

struct DroppedPropScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;
    // While it settles, its own spin and sprite; after, the share of its life
    // gone (its life less what is left, over its life) and its sprite.
    std::int32_t settling = 0;
    std::int32_t spin = 0;
    std::uint32_t settling_sprite = 0;
    std::int32_t lifetime = 0;       // its whole life
    std::int32_t lifetime_left = 0;
    std::uint32_t sprite = 0;
    bool under_water = false;  // drowned, or its impulse halved
};

enum class WeaponEntityError : std::uint8_t {
    // A zero lifetime, or a share past 32 bits: WA.exe's division faults there.
    LIFETIME_DIVIDE_FAULT,
};

// The prop, with its parameters.
[[nodiscard]] std::expected<void, WeaponEntityError> draw_dropped_prop(const DroppedPropScene& prop,
                                                                       renderer::DrawList& list);

struct CreatureScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;
    // Its animation's sprite and phase.
    std::uint32_t sprite = 0;
    std::int32_t phase = 0;
    std::int32_t facing = 0;  // positive mirrors it
    std::int32_t slope = 0;   // the worm sprites that lean take its sign
};

// The worm sprites lean with the slope (a shorter list than the worm's own),
// wfly.spr takes its frame from where the creature is, and the sprite mirrors
// as it faces.
void draw_creature(const CreatureScene& creature, renderer::DrawList& list);

// The cluster drop's carrier (its message RENDER), drawn ahead of its place by the
// share of a step gone.
struct ClusterDropScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t time = 0;      // the sprite's phase
    std::uint32_t sprite = 0;
    std::int32_t spacing = 0;   // how far it moves a step, by its heading
    std::int32_t heading = 0;   // positive mirrors it
    std::int32_t between_frames = 0;
};

void draw_cluster_drop(const ClusterDropScene& carrier, renderer::DrawList& list);

// The Dragon Ball (family 26, its message RENDER), spawned for aim style 4 weapon 3:
// it flies level, six times its speed a step, spinning, until it meets land.
struct LevelFlyerScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t spin = 0;      // the sprite's phase, 0x1999 a step
    std::uint32_t sprite = 0;
    std::int32_t speed = 0;     // negative mirrors it
    std::int32_t between_frames = 0;
};

void draw_level_flyer(const LevelFlyerScene& flyer, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
