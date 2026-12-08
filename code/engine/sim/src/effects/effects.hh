// SPDX-License-Identifier: GPL-3.0-or-later
// What an explosion throws out: debris, rings of smoke and the particles a
// hit worm sheds. WA.exe keeps these in pools the stream does not hold (the
// visual-effect listener's children, whose serializers write nothing, and the
// particle pool at registry key (0, 26)), and moves them between steps with
// a generator of their own. All the simulation sees of them is the draws
// from its generators made when they are thrown, and one shuffle-bag draw.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>

#include <cstdint>

namespace wh::sim {

// `count` embers from (x, y), their speeds scaled by `scale` (16.16), four
// secondary draws each; at most 24 live ones are kept, which changes
// nothing the simulation holds. Told as EmbersThrown.
void throw_embers(MatchDelivery& delivery, math::Fixed x, math::Fixed y, std::int32_t count, std::int32_t scale);

// Two rings of size / 10 + 3 puffs round (x, y),
// one secondary draw each. PLAIN adds two particles, and for a size of 40 or
// more the word drawn over the explosion: a secondary draw picks it from the
// shuffle bags 8 and 9. The guns' kinds add particles only. Told as
// SmokeThrown, with the word drawn.
void throw_rings(MatchDelivery& delivery, BlastKind kind, math::Fixed x, math::Fixed y, std::int32_t size);

// Chips of the landscape thrown where something struck it at (x, y) going
// in `direction` (0x10000 to a turn): six tries across `spread`, each at
// `reach` (16.16) along its own direction. A try that finds a landscape
// pixel there makes two draws from the match's generator (the chip's
// speed); the chip itself goes to the debris pool at registry keys (0,
// 19), whose stream record is empty. Told as ChipThrown, a chip each.
void throw_chips(MatchDelivery& delivery, math::Fixed x, math::Fixed y, std::int32_t direction, std::int32_t spread,
                 std::int32_t reach);

// A worm hit by `hit` sheds
// particles across the line from the explosion at (from_x, from_y) to
// itself at (x, y): 2 * (hit * percent / 500) + 1 of them, five draws from
// the match's generator each (three below logic version -2, and the count
// is then hit / 20 a side). Nothing for a hit of 2 or less, or when the
// worm is at the explosion's centre. Told as ParticlesShed.
void shed_particles(MatchDelivery& delivery, std::int32_t hit, math::Fixed x, math::Fixed y, math::Fixed from_x,
                    math::Fixed from_y);

// A strike worm's copy: the particles as shed_particles sheds them below
// logic version -2, at every version: hit / 20 a side, three draws each.
void shed_plain_particles(MatchDelivery& delivery, std::int32_t hit, math::Fixed x, math::Fixed y, math::Fixed from_x,
                          math::Fixed from_y);

}  // namespace wh::sim
