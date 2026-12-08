// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds every entity asks for (docs/design/audio.md, section 5.1),
// told as cues from the delivering entity: a sound queued for the step's
// end where it is, the one sound it keeps in, and the splashes the water
// makes.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/entity_base.hh>

#include <cstdint>

namespace wh::sim {

inline constexpr std::int32_t UNIT_SOUND = 0x10000;  // a pitch or volume of 1, 16.16

// Heard from the entity, which it follows.
[[nodiscard]] SoundSource heard_from(ObjectId self, const EntityBlock& entity);

// The camera's focus (misnamed: the step's sound queue then the
// entity's place): `sound` for the step's end, heard from the entity.
void queue_sound_at(MatchDelivery& delivery, const EntityBlock& entity, ids::Sound sound, std::int32_t priority,
                    std::int32_t volume = UNIT_SOUND, std::int32_t pitch = UNIT_SOUND);

// The step's sound queue with the queued sound's point written in (or inline as does):
// `sound` for the step's end, heard from (x, y).
void queue_sound_at_point(MatchDelivery& delivery, math::Fixed x, math::Fixed y, ids::Sound sound,
                          std::int32_t priority);

// The same for an entity other than the delivery's own (one just built).
void queue_sound_of(MatchDelivery& delivery, ObjectId object, const EntityBlock& entity, ids::Sound sound,
                    std::int32_t priority);

// The entity's own sound stopped and `sound` started there at priority 0,
// following it. A bounce thud passes `boing`.
void restart_own_sound(MatchDelivery& delivery, const EntityBlock& entity, ids::Sound sound, std::int32_t volume,
                       bool boing = false);

// An object's message FRAME, shared by every kind: its own sound let go once
// finished.
void release_own_sound(MatchDelivery& delivery);

// Its own sound stopped.
void stop_own_sound(MatchDelivery& delivery);

// The base's: it went into or out of the water: a splash as loud as
// half a volume and a fifth of its speed.
void splash_sound(MatchDelivery& delivery, const EntityBlock& entity);
// That splash's volume, 16.16: (|vx| + |vy|) / 5 + 0.5.
[[nodiscard]] std::int32_t splash_volume(const EntityBlock& entity);

// The base's: it skimmed off the water.
void skim_sound(MatchDelivery& delivery, const EntityBlock& entity);

}  // namespace wh::sim
