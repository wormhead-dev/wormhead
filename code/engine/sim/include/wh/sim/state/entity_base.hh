// SPDX-License-Identifier: GPL-3.0-or-later
// What every entity carries: the 0xA8 bytes the entity serializer writes
// first and the reload copies straight back. The comments say what reads
// each field.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/layer.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

struct EntityBlock {
    Layer layer;                   // its list in the world
    std::uint32_t collides_with;   // the world lists a collision test looks in, layer_bit()s
    std::uint32_t shape;           // which collision shape it has
    std::uint32_t targetable;      // zero keeps it out of the broad phase and the settle pass
    // Hitting a wall, it first tries to step a pixel up or down past
    // it; a jumping worm and a swimming one do not.
    std::int32_t steps_past_walls;
    std::int32_t state;            // a worm's state (100..139); other kinds leave it 0
    // A negative value holds explosion impulses back until it is reset to
    // 0; any nonzero value keeps the entity out of the settle pass.
    std::int32_t settle_hold;
    math::Fixed mass;              // impulses divide by it, collisions trade momentum by it
    std::int32_t roll_factor;      // how much its speed spins it; 0 for no roll
    math::Fixed buoyancy;          // multiplies the speed under water
    // The forces it feels, from the active shot's percentages:
    // every tick its speed is scaled by speed_scale, the wind pushes it by
    // wind_scale and gravity pulls it by gravity_scale.
    math::Fixed speed_scale;
    math::Fixed wind_scale;
    math::Fixed gravity_scale;
    std::int32_t unknown_1;     // 2.0 from the base constructor
    std::int32_t unknown_2;     // 0.95 from the base constructor
    math::Fixed bounce_x;          // kept of its x speed, reversed, when it hits a wall
    math::Fixed bounce_y;          // kept of its y speed, reversed, when it hits a floor or ceiling
    math::Fixed friction;          // kept of the other axis's speed on a hit
    math::Fixed air_resistance;    // multiplies the speed every substep of a projectile
    math::Fixed restitution;       // kept of its speed, reversed, when its arc hits something
    std::int32_t boost_angle;      // below this turn a resting projectile's speed gets the 1.9x boost
    math::Fixed x;
    math::Fixed y;
    std::uint32_t angle;           // in sine-table units, 0x10000 to a turn
    math::Fixed speed_x;
    math::Fixed speed_y;
    std::int32_t spin;             // added to the angle every tick
    std::int32_t unknown_3;     // 0.2 from the base constructor
    std::int32_t unknown_4;     // 0.3 from the base constructor
    std::int32_t halve_impulse;    // the worm's particle spawn halves the impulse while set
    math::Fixed splash_factor;     // scales the speed in the big-splash test
    std::int32_t resting;          // positive once it stops; the settle pass then skips it most frames
    std::uint32_t drowned;
    std::int32_t active_this_tick; // one of the inputs to "physically active"
    std::int32_t accelerated;      // a force moved it this tick; cleared at the top of every physics tick
    std::int32_t projectile_physics;  // nonzero walks the substep arc instead of plain physics
    math::Fixed arc_a;             // the planned arc's next point
    math::Fixed arc_b;
    std::int32_t arc_phase;
    math::Fixed impulse_scale;     // scales an explosion's impulse
    std::int32_t arc_steps;        // steps in the planned arc
    std::int32_t impulse_total;    // explosion impulses received
};

static_assert(sizeof(EntityBlock) == 0xA8);
static_assert(offsetof(EntityBlock, x) == 0x54);
static_assert(StreamBlock<EntityBlock>);

// One step of a projectile's planned arc (8 bytes each, builds them and walks
// them): a step whose flag is zero at the end of the arc is trimmed, and each
// step turns the arc by its angle.
struct ArcStep {
    std::int32_t flag;
    std::int32_t angle_change;
};

static_assert(StreamBlock<ArcStep>);

struct EntityBase {
    EntityBlock block;
    // Written only while block.projectile_physics is set: arc_steps of them.
    std::vector<ArcStep> arc;
    // Not in the stream: set by the collision test's broad phase on every
    // entity that already overlaps the entity being tested, which the test
    // then passes through.
    bool broadphase_overlap = false;
    // Not in the stream: the physics pass has moved it this frame.
    bool settled_this_pass = false;
};

}  // namespace wh::sim
