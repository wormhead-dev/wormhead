// SPDX-License-Identifier: GPL-3.0-or-later
// What the match wants heard, told where WA.exe calls its sound system
// (docs/design/audio.md, section 5). The match keeps no sound state: the
// handles WA.exe's objects keep in their fields are wh-audio's, which knows
// them by the owning object and a slot number, and every decision WA.exe's
// sound system makes (whether a voice is free, which one is stolen, how loud
// a point is from the camera, the end-of-step queue's limit, the replay's
// silence) is wh-audio's too. A random draw that picks a sound is the
// match's; its result is in the cue.
#pragma once

#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/stage/object_id.hh>

#include <cstdint>

namespace wh::sim {

// Where a sound is heard from: the screen (no position), a point of the
// landscape, an object it follows while it plays, or the input cursor
// where it is as the cue is told: WA.exe's callers read the
// cursor then and pass it on as the point.
enum class Heard : std::uint8_t {
    SCREEN,
    POINT,
    OBJECT,
    CURSOR,
};

struct SoundSource {
    Heard from = Heard::SCREEN;
    math::Fixed x{};  // POINT and CURSOR; for OBJECT, where the object was when the cue was told
    math::Fixed y{};
    ObjectId object{};  // OBJECT
    friend bool operator==(const SoundSource&, const SoundSource&) = default;
};

// A sound an object keeps track of, as WA.exe keeps a handle in one of the
// object's fields: the object, and which field (numbered per kind as its
// sounds are ported). A cue without a slot is a sound nobody keeps.
struct SoundSlot {
    ObjectId owner{};
    std::uint8_t field = 0;
    friend bool operator==(const SoundSlot&, const SoundSlot&) = default;
};

inline constexpr SoundSlot NO_SLOT{};
// The field every entity has: its sound is stopped when the entity is
// destroyed.
inline constexpr std::uint8_t ENTITY_SOUND_FIELD = 0;
// The manager's slot for the match's home-run jingle, a field WA.exe keeps
// in the match's data rather than in an object: the one sound the
// reload's destruction of the objects leaves playing. No object numbers a
// field of its own this high.
inline constexpr std::uint8_t HOME_RUN_FIELD = 5;

// A sound for the end of the step (the step's sound queue; at an object, at a
// point, at another object). Pitch and volume are 16.16; a sound heard from a point
// or an object loses its pitch.
struct SoundQueued {
    ids::Sound sound{};
    std::int32_t priority = 0;
    math::Fixed pitch = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    math::Fixed volume = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    SoundSource source{};
    friend bool operator==(const SoundQueued&, const SoundQueued&) = default;
};

// A sound played at once. With a slot, whatever the slot held is stopped
// first and the new sound is kept there (it following an object, at a
// point, on the screen); without one it is nobody's (it at a point, on the
// screen).
struct SoundStarted {
    ids::Sound sound{};
    bool loop = false;
    bool full_volume = false;  // the master volume is not applied
    // Silenced when it starts, the slot keeps it and it starts as soon as
    // the silence ends (a projectile's flight loops:).
    bool retry_while_silent = false;
    // The scheme's bounce thud, which the /boing console command turns
    // off: with it off nothing happens at all.
    bool boing = false;
    std::int32_t priority = 0;
    math::Fixed volume = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    SoundSource source{};
    SoundSlot slot{};
    // Nothing happens while the slot still holds a sound, silenced or not
    // (the guns' and the Blow Torch's loops).
    bool unless_held = false;
    // Nothing happens while this other slot holds a sound, silenced or not
    // (the Flame Thrower's line waits on the worm's ACTION slot).
    SoundSlot unless_held_in{};
    friend bool operator==(const SoundStarted&, const SoundStarted&) = default;
};

// A slot's sound held at `volume` while the object wants it, the way WA.exe
// ticks its looping sounds: an empty
// slot starts it when the volume is not 0, a held one takes the volume, and
// a volume of 0 stops it.
struct SoundHeld {
    ids::Sound sound{};
    bool loop = true;
    std::int32_t priority = 0;
    math::Fixed volume{};
    SoundSource source{};
    SoundSlot slot{};
    friend bool operator==(const SoundHeld&, const SoundHeld&) = default;
};

// A slot's sound to a new volume.
struct SoundLevelSet {
    SoundSlot slot{};
    math::Fixed volume{};
    friend bool operator==(const SoundLevelSet&, const SoundLevelSet&) = default;
};

// A slot's sound stopped (the object's sound stop,
// the sound's stop and the stops written inline).
struct SoundStopped {
    SoundSlot slot{};
    // A loop silenced and kept for later stays kept (it passes over a field
    // holding a looped sample's -id).
    bool keep_waiting = false;
    friend bool operator==(const SoundStopped&, const SoundStopped&) = default;
};

// A slot's sound stopped if it has finished playing, as an object checks
// its slots (the sound slot test then a stop, for example
// the worm's finished sounds).
struct SoundSlotReleased {
    SoundSlot slot{};
    friend bool operator==(const SoundSlotReleased&, const SoundSlotReleased&) = default;
};

// The match's music (the speech player, misnamed): at each turn's start its
// playlist moves on to the next track if the last one has ended
// (the speech player's frame, from the turn's start).
struct MusicTurnStarted {
    friend bool operator==(const MusicTurnStarted&, const MusicTurnStarted&) = default;
};

// Sudden death leaves the playlist for one track played over and over
// (the speech track,): 13, or 12 when sudden death ends the round.
struct MusicTrackLooped {
    std::int32_t track = 0;
    friend bool operator==(const MusicTrackLooped&, const MusicTrackLooped&) = default;
};

}  // namespace wh::sim
