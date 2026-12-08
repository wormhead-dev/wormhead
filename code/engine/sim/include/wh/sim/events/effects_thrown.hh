// SPDX-License-Identifier: GPL-3.0-or-later
// What an explosion, a shot that misses or a worm's death throws out that
// only a frontend keeps: embers and rings of smoke (the visual-effect
// listener's children), the flashes and the word over the explosion and the
// particles a hit worm sheds (the particle pool at registry keys (0, 26)).
// WA.exe draws their looks from the match's generators (and one more for the
// particles); each event carries the generator as it was before the throw's
// first draw, so a frontend makes the same picks from its own copy, and the
// one shuffle-bag draw a frontend cannot make.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/messages/blast_message.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// `count` embers from (x, y), their speeds scaled by `scale` (16.16);
// four draws each.
struct EmbersThrown {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t count = 0;
    std::int32_t scale = 0;
    std::uint32_t secondary_random = 0;
    friend bool operator==(const EmbersThrown&, const EmbersThrown&) = default;
};

// Two rings of smoke round (x, y) as big as
// `size`, a draw a puff; by its kind the flashes, and for a plain explosion
// from a size of 40 the word, a draw from the generator picking it from the
// shuffle bags 8 and 9.
struct SmokeThrown {
    BlastKind kind = BlastKind::PUFF;
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t size = 0;
    static constexpr std::int32_t NO_WORD = -1;
    std::uint32_t secondary_random = 0;
    std::int32_t word = NO_WORD;  // the bag's token: the word is sprite 596 + word
    friend bool operator==(const SmokeThrown&, const SmokeThrown&) = default;
};

// A worm hit by `hit` at (x, y) sheds 2 * spread + 1 particles across the
// line from the explosion, (dx, dy) the line's unit vector; three draws each
// from the match's generator (the frame mixed in), two more for their speeds'
// jitter from logic version -2.
struct ParticlesShed {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed dx{};
    math::Fixed dy{};
    std::int32_t hit = 0;
    std::int32_t spread = 0;
    bool jitter = true;
    bool second_sprite = false;  // Sprite 119 rather than 118
    std::int32_t gravity = 0;  // How fast they fall
    std::uint32_t match_random = 0;
    std::uint32_t frame = 0;  // the frame the draws mix in
    friend bool operator==(const ParticlesShed&, const ParticlesShed&) = default;
};

// The dust a walking or running worm kicks up at its feet, at (x, y): a
// puff each time its count passes 1.0, for the particle pool. A walking
// puff lasts and ages by the walking rate as it puffs.
struct DustPuffed {
    bool running = false;
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t rate = 0;
    friend bool operator==(const DustPuffed&, const DustPuffed&) = default;
};

// A worm landing hard enough to hurt (its fall's damage 1 or more, whether
// or not the match lets it be spent) puffs at its feet, at (x, y), for the
// particle pool.
struct ImpactPuffed {
    math::Fixed x{};
    math::Fixed y{};
    bool second_sprite = false;  // Sprite 119 rather than 118
    friend bool operator==(const ImpactPuffed&, const ImpactPuffed&) = default;
};

// A rain of projectiles' shot puffs where it starts, at (x, y), for the
// particle pool: sprite 600, its whole animation a fifth at a step, at the
// sort key 0x10000.
struct RainPuffed {
    math::Fixed x{};
    math::Fixed y{};
    friend bool operator==(const RainPuffed&, const RainPuffed&) = default;
};

// A worm placed by the Teleport pops in with a sparkle at its target, at
// (x, y), for the particle pool: sprite 600, its whole animation a tenth at
// a step, at the sort key 0x80000.
struct PlacementSparkled {
    math::Fixed x{};
    math::Fixed y{};
    friend bool operator==(const PlacementSparkled&, const PlacementSparkled&) = default;
};

// A target the team placed sparkles: the Teleport's where the worm fits,
// a girder's where it fits, a target for no weapon or the Donkey, or any
// below logic version -1, at (x, y), in the team's colour (:
// spangler.spr and its five colours from sprite 8).
struct TargetSparkled {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t colour = 0;
    friend bool operator==(const TargetSparkled&, const TargetSparkled&) = default;
};

// A flying shot's trail at (x, y), each time its trail passes
// 1.0: above the water a puff of its smoke (`sprite`, ageing by `scale`)
// for the particle pool, two draws; in the water a bubble for the
// effects, one draw.
struct TrailLeft {
    bool bubble = false;
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t sprite = 0;
    std::int32_t scale = 0;
    std::int32_t water_line = 0;  // A bubble starts only at or below it
    std::uint32_t secondary_random = 0;
    friend bool operator==(const TrailLeft&, const TrailLeft&) = default;
};

// How a sunk object's bubble takes its size (1..4, sprites 0x26F..0x272)
// from its draw: the low or the high word's two low bits, or the high
// word's remainder by 3.
enum class BubbleSizing : std::uint8_t {
    LOW_QUARTER,   // a worm, a crate, a gravestone
    HIGH_QUARTER,  // a mine, an oil drum
    HIGH_THIRD,    // an arrow
};

// A bubble a sunk object lets go at (x, y), moving `speed_x` across, for the
// effects; one draw.
struct BubbleReleased {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    BubbleSizing sizing = BubbleSizing::LOW_QUARTER;
    std::int32_t water_line = 0;  // A bubble starts only at or below it
    std::uint32_t secondary_random = 0;
    friend bool operator==(const BubbleReleased&, const BubbleReleased&) = default;
};

// A drowned worm's damage figure (the worm's physics, into and
// the score popup): from (x, y), below the worm at the map's
// bottom, it rises to the water line in the colour of the worm's damage
// figures, its records sorted by `handle`, for the effects.
struct DamageFigureRises {
    math::Fixed x{};
    math::Fixed y{};
    std::array<char, 16> text{};  // as strncpy copies it
    std::int32_t colour = 0;
    std::int32_t handle = 0;      // the worm's draw handle as it held it
    friend bool operator==(const DamageFigureRises&, const DamageFigureRises&) = default;
};

// What a fire's smoke is (the game's sprite, a drawing): its own as it
// burns, the burning's as it burns a worm or a drum, or the steam as it
// goes out in the water.
enum class FireSmoke : std::uint8_t {
    BURNING,
    BURNING_SOMETHING,
    STEAM,
};

// A fire's puffs of smoke (into the smoke puff): `count` from
// (x, y), where the fire is, for the effects; three draws each.
struct FireSmoked {
    math::Fixed x{};
    math::Fixed y{};
    FireSmoke kind = FireSmoke::BURNING;
    std::int32_t count = 0;
    std::uint32_t secondary_random = 0;
    friend bool operator==(const FireSmoked&, const FireSmoked&) = default;
};

// A dud mine's puffs of smoke (the dud's smoke, into
// the smoke puff): ten from (x, y), where the mine is, for the
// effects; three draws each.
struct DudSmoked {
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t secondary_random = 0;
    friend bool operator==(const DudSmoked&, const DudSmoked&) = default;
};

// A gun's spent case: a shot of the Uzi, the Minigun, the Shotgun or the
// Handgun throws it from the worm at (x, y), back over the side it faces,
// two draws of the second generator; it falls by the world's gravity, for
// the particle pool.
struct CaseEjected {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t facing = 0;
    bool shotgun = false;      // the Shotgun's sprite 117 rather than 115
    std::int32_t gravity = 0;
    std::uint32_t secondary_random = 0;
    friend bool operator==(const CaseEjected&, const CaseEjected&) = default;
};

// A close-combat strike's puff where it strikes, at (x, y), for each
// entity it strikes, and a Dragon Ball's where it bursts, for the
// particle pool: the weapon's sprite (79 the Fire Punch's, the
// Kamikaze's and the Dragon Ball's, 81 the Baseball Bat's), its whole
// animation a tenth at a step, at the sort key 0x80000.
struct StrikePuffed {
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t sprite = 0;
    friend bool operator==(const StrikePuffed&, const StrikePuffed&) = default;
};

// The Kamikaze's flame each frame of its flight, from where it is, at (x,
// y), and a flying shot's above the water where it moves to, for the
// particle pool, four draws: a spark as a Fire Punch's, at the sort key
// 0x80000 and up to 4 pixels right of and below (x, y) rather than 2 either
// way.
struct FlameSparked {
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t secondary_random = 0;
    friend bool operator==(const FlameSparked&, const FlameSparked&) = default;
};

// The game's chip of the landscape for the debris pool at registry keys (0,
// 19) (message SPAWN_DEBRIS): from (x, y), where something struck the landscape going
// in `direction` (0x10000 to a turn), its speed from the two draws of the
// match's generator its try made, and its colour the landscape's at the
// pixel (pixel_x, pixel_y) the try found solid.
struct ChipThrown {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t direction = 0;
    std::uint32_t first_draw = 0;
    std::uint32_t second_draw = 0;
    std::int32_t pixel_x = 0;
    std::int32_t pixel_y = 0;
    friend bool operator==(const ChipThrown&, const ChipThrown&) = default;
};

// A spark from (x, y), for the particle pool, four draws: a sparkling
// shot's each time its sparkle passes 1.0, and a rising Fire Punch's
// every frame.
struct SparkThrown {
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t secondary_random = 0;
    friend bool operator==(const SparkThrown&, const SparkThrown&) = default;
};

}  // namespace wh::sim
