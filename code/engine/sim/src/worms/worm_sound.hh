// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds a worm asks for (docs/design/audio.md, section 5.1): the
// fields WA.exe keeps their handles in, which wh-sim names as slots and
// never fills, and the helpers its sound calls go through.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/worm.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

// The worm's sound fields.
enum class WormSound : std::uint8_t {
    OWN = ENTITY_SOUND_FIELD,  // every entity's; stopped when it is destroyed
    THRUST_LOW = 1,            // A held loop at the volume in thrust_x
    THRUST_HIGH = 2,           // A held loop at the volume in thrust_y
    ACTION = 3,  // The worm's sound
    VOICE = 4,  // The worm's second sound
};
static_assert(std::to_underlying(WormSound::VOICE) < HOME_RUN_FIELD);

[[nodiscard]] SoundSlot worm_slot(ObjectId worm, WormSound field);

// One of the worm's team's lines (from its speech bank).
[[nodiscard]] ids::Sound team_line(const Worm& worm, ids::SpeechCategory line);

// The priority WA starts a worm's VOICE slot sound at: 3, but for a fall's
// thud (worm_physics.cc's arc_thud_priority).
inline constexpr std::int32_t WORM_VOICE_PRIORITY = 3;

// The VOICE slot's sound stopped
// and `sound` started there, following the worm; a worm pop (54) of a
// worm above y = -10000 is heard from its target point instead. With
// `unless_held_in`, nothing while that slot holds a sound.
void restart_voice(const Worm& worm, MatchDelivery& delivery, ids::Sound sound, std::int32_t volume,
                   std::int32_t priority, SoundSlot unless_held_in = NO_SLOT);

// The ACTION slot's sound stopped and
// `sound` started there at priority 3 and `volume` (16.16), following the
// worm; with `unless_held`, nothing while the slot holds one.
void restart_action(const Worm& worm, MatchDelivery& delivery, ids::Sound sound, bool loop = false,
                    bool unless_held = false, std::int32_t volume = math::Fixed::ONE_RAW);

// The worm's sound stop.
void stop_action(MatchDelivery& delivery);

// The warning beep (WARNING_BEEP, priority 8), kept by nobody: at a point
// or following the worm (it).
void warning_beep(MatchDelivery& delivery, const SoundSource& source);

// The jet pack's two loops held at the
// flame sizes, every frame.
void hold_thrust_sounds(const Worm& worm, MatchDelivery& delivery);

// The action sound stopped unless the
// worm keeps a weapon out, then only once finished; the voice let go once
// finished. Every frame.
void release_worm_sounds(const Worm& worm, MatchDelivery& delivery);

// The worm's removal's the worm's sounds' stop and the object's removal: every sound the
// worm keeps stopped.
void stop_worm_sounds(MatchDelivery& delivery);

}  // namespace wh::sim
