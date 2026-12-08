// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's starts for what an explosion, a shot that misses
// or a worm's death throws out (wh::sim::EmbersThrown, SmokeThrown): the
// embers' and the puffs' starts for Effects, and the flashes and the word for
// the SpritePool. WA.exe picks their looks from the match's secondary
// generator; the event carries it as it was before the throw, and these pick
// from a copy of it, so the match's own generator is only ever read.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/effects/effects.hh>
#include <wh/renderer/match_view/effects/sprite_pool.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <vector>

namespace wh::renderer::match_view {

// The embers' starts, four draws each. Only the first 24 can be kept (fewer
// while others fly), so no more are made.
[[nodiscard]] std::vector<EmberStart> ember_starts(const sim::EmbersThrown& thrown);

// What an explosion's effect spawner makes.
struct SmokeStarts {
    // The two rings of puffs in order, the inner faster one first; each puff
    // draws how fast it ages.
    std::vector<PuffStart> puffs;
    // Message SPAWN_PARTICLE to the sprite pool: kind 1's two flashes and its word, kind
    // 2's spark, kinds 3 to 5's puff.
    std::vector<PoolSprite> sprites;
};

// `topmost_words`: the frontend draws the word over the explosion above the
// match (a frontend option).
[[nodiscard]] SmokeStarts smoke_starts(const sim::SmokeThrown& thrown, bool topmost_words);

// The hit worm's particles for the sprite pool (message SPAWN_PARTICLE), from the nearest
// across the line to the farthest. Only the first 64 can fly, so no more are
// made.
[[nodiscard]] std::vector<PoolSprite> shed_sprites(const sim::ParticlesShed& shed);

// The walking dust's puff (skdsmoke, 7 pixels below the worm, lasting and
// ageing by the walking rate) or the running dust's (sprite 132, 8 below, a
// 25th a step), for the sprite pool.
[[nodiscard]] PoolSprite dust_sprite(const sim::DustPuffed& puff);

// A hard landing's puff: the hit worm's sprite 7 pixels below it, a fifth a
// step, for the sprite pool.
[[nodiscard]] PoolSprite impact_sprite(const sim::ImpactPuffed& puff);

// A rain's shot's puff where it starts: sprite 600, a fifth a step, for the
// sprite pool.
[[nodiscard]] PoolSprite rain_sprite(const sim::RainPuffed& puff);

// A placed worm's sparkle at its target: sprite 600 at the sort key 0x80000, a
// tenth a step, for the sprite pool.
[[nodiscard]] PoolSprite placement_sprite(const sim::PlacementSparkled& sparkle);

// A placed target's sparkle: spangler.spr in the team's colour, in front of
// everything, a 20th a step, for the sprite pool.
[[nodiscard]] PoolSprite sparkle_sprite(const sim::TargetSparkled& sparkle);

// A flying shot's smoke puff: its sprite drifting up to half a pixel either way
// a step, ageing scale * 0x147A / 100 a step, for the sprite pool. (A bubble is
// bubble_start's.)
[[nodiscard]] PoolSprite trail_sprite(const sim::TrailLeft& trail);
// Its bubble under water: size 1 to 3, still.
[[nodiscard]] BubbleStart bubble_start(const sim::TrailLeft& trail);

// A sparkling shot's spark: kamismk.spr up to 2 pixels either way of the shot,
// drifting up to half a pixel a step, for the sprite pool.
[[nodiscard]] PoolSprite spark_sprite(const sim::SparkThrown& spark);

// The Kamikaze's flame: a spark at the sort key 0x80000, up to 4 pixels right
// of and below the worm, for the sprite pool.
[[nodiscard]] PoolSprite flame_sprite(const sim::FlameSparked& flame);

// A close-combat strike's puff: its sprite at the sort key 0x80000, a tenth a
// step, for the sprite pool.
[[nodiscard]] PoolSprite strike_sprite(const sim::StrikePuffed& puff);

// A gun's spent case: sprite 115 (the Shotgun's 117), mirrored facing right,
// thrown up and back at up to 1.5 pixels a step either way and falling by the
// world's gravity over ten turns of its animation, a fifth a step, for the
// sprite pool.
[[nodiscard]] PoolSprite case_sprite(const sim::CaseEjected& thrown);

// A fire's puffs: from where it is at the sort key 0x10FF00, each drifting up
// to half a pixel a step either way and ageing a 200th of a draw over 524 a
// step: smkdrk40 as it burns, smklt25 as it burns something, smklt50 as steam.
[[nodiscard]] std::vector<PuffStart> fire_puff_starts(const sim::FireSmoked& smoked);

// A dud mine's ten puffs: as a fire's, from where the mine is at the sort key
// 0x8FF00, all smkdrk40.
[[nodiscard]] std::vector<PuffStart> dud_puff_starts(const sim::DudSmoked& smoked);

// A sunk object's bubble: its place and speed, and its size by the object's
// sizing of the draw.
[[nodiscard]] BubbleStart bubble_start(const sim::BubbleReleased& released);

// A chip of the landscape's start in the debris pool (message SPAWN_DEBRIS): where the
// landscape was struck, flying at twice each draw's low half less 1.0, less
// five times the direction's sine across and plus five times its cosine down.
// Its colour is the land's, which the frontend's land holds.
struct ChipStart {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};

    friend bool operator==(const ChipStart&, const ChipStart&) = default;
};

[[nodiscard]] ChipStart chip_start(const sim::ChipThrown& chip);

}  // namespace wh::renderer::match_view
