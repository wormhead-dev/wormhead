// SPDX-License-Identifier: GPL-3.0-or-later
// A projectile's sounds (docs/design/audio.md, section 5.1): the loops it
// keeps besides every entity's own sound, the sound ids its weapon's table
// names, and the line a worm near a ticking fuse calls out.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/sound.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/entity_base.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

// The fields a projectile keeps a sound in, as slot numbers.
enum class ProjectileSound : std::uint8_t {
    OWN = ENTITY_SOUND_FIELD,  // Its bounces' and jumps' sounds
    FLIGHT = 1,                // Its loop in flight, or a walking shot's in the air
    DIGGING = 2,               // A burrowing shot's loop
};
static_assert(std::to_underlying(ProjectileSound::DIGGING) < HOME_RUN_FIELD);

[[nodiscard]] SoundSlot projectile_slot(ObjectId projectile, ProjectileSound field);

// A sound a weapon's table names: the sample, and with bit 16 set a loop
// (the bit the manager's loop adds). The built-in definitions set it only
// on the sounds a projectile keeps in a slot.
inline constexpr std::int32_t TABLE_SOUND_LOOP = 0x10000;

struct TableSound {
    ids::Sound sound{};
    bool loop = false;
};

[[nodiscard]] TableSound table_sound(std::int32_t id);

// A table's sound id: the sample, or the sample as a loop.
[[nodiscard]] constexpr std::int32_t table_sound_id(ids::EffectSample sample) { return std::to_underlying(sample); }

[[nodiscard]] constexpr std::int32_t looping_sound_id(ids::EffectSample sample) {
    return TABLE_SOUND_LOOP | std::to_underlying(sample);
}

// It (and the game's start): the flight slot's sound replaced by the table's
// `id`, heard from the shot at priority 4. Silenced, it waits in the slot
// until the silence ends (message REPLAY_OVER).
void start_flight_sound(MatchDelivery& delivery, const EntityBlock& entity, std::int32_t id);

// The loop's stop.
void stop_flight_sound(MatchDelivery& delivery);

// The flight slot let go once its sound has finished.
void release_flight_sound(MatchDelivery& delivery);

void stop_digging_sound(MatchDelivery& delivery);

// Every frame: a burrowing shot digging starts its digging loop (the word other
// shots keep their friction in) in the DIGGING slot, priority 4, while the slot
// is empty; out of the ground the loop stops. A loop silenced and kept for
// later is left alone either way.
void hold_digging_sound(MatchDelivery& delivery, const EntityBlock& entity, bool digging, std::int32_t id);

// It with the table's `id`: the shot's own sound replaced, at
// priority 0, following it.
void restart_own_table_sound(MatchDelivery& delivery, const EntityBlock& entity, std::int32_t id, std::int32_t volume);

// The worm nearest the shot within `reach` pixels (across plus down),
// standing or moving, makes its team call out `line` from the shot, at
// priority 3.
void call_out_near_shot(MatchDelivery& delivery, const EntityBlock& shot, ids::SpeechCategory line, std::int32_t reach);

}  // namespace wh::sim
