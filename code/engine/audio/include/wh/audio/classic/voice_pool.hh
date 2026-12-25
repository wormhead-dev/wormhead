// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::VoicePool -- WA.exe 3.8.1's match voices on a
// VoiceSink: eight playing slots taken by priority, 64 handles for the
// sounds the match keeps track of, a master volume, a rate scale for the
// instant replay's slow motion, and DirectSound's levels from WA.exe's own
// millibel table.
//
// Levels, pans and pitches are WA.exe's 16.16 numbers; what reaches the sink
// is what DirectSound would play: the frequency, and millibels.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/voice_sink.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace wh::audio::classic {

inline constexpr std::size_t PLAYING_SLOTS = 8;
inline constexpr std::int32_t HANDLE_COUNT = 64;
inline constexpr std::int32_t UNIT_VOLUME = 0x10000;  // 16.16 one

// What a sound to play holds: the sample number with its flags (bit 16
// loop, bit 17 full volume) split out, and the 16.16 numbers.
struct PlayRequest {
    SampleId sample = 0;
    bool loop = false;
    bool full_volume = false;  // the master volume is not applied
    std::int32_t priority = 0;
    std::int32_t pitch = UNIT_VOLUME;
    std::int32_t volume = UNIT_VOLUME;
    std::int32_t pan = 0;
    friend bool operator==(const PlayRequest&, const PlayRequest&) = default;
};

// WA.exe's millibels for a 16.16 volume (0..1): table[volume >> 10]. A
// volume outside 0..1 counts as the nearer end.
[[nodiscard]] std::int32_t volume_millibels(std::int32_t volume);
// WA.exe's millibels for a 16.16 pan (-1..1): the volume table read from
// its top by the pan's size, negated for a pan to the right. A pan outside
// -1..1 counts as the nearer end.
[[nodiscard]] std::int32_t pan_millibels(std::int32_t pan);

class VoicePool {
public:
    // `bank` gives each sample's recorded rate; both must outlive the pool.
    VoicePool(const SoundBank& bank, VoiceSink& sink);

    // A copy of `other`'s state reading samples from `bank` and playing voices
    // on `sink`.
    VoicePool(const VoicePool& other, const SoundBank& bank, VoiceSink& sink);

    // Plays without a handle (the loop flag is dropped); whether it plays.
    bool play_untracked(PlayRequest request);
    // Plays and returns its handle, 1-64, or 0 when nothing plays or every
    // handle is taken.
    [[nodiscard]] std::int32_t play_tracked(const PlayRequest& request);

    // Whether a handle's sound has stopped, lost its slot, or never played;
    // false for a handle outside 1-64.
    [[nodiscard]] bool is_free(std::int32_t handle) const;
    // Stops the handle's sound and gives the handle back; whether it was in
    // use. WA.exe gives a handle back even when it was not in use (and may
    // crash past 64 handles); here only a handle in use goes back.
    bool stop(std::int32_t handle);
    // Sets the handle's pan.
    bool set_pan(std::int32_t handle, std::int32_t pan);
    // Sets the volume without the 3/4 a start applies.
    bool set_volume(std::int32_t handle, std::int32_t volume);
    // Sets the master volume; the playing voices take it at once.
    void set_master_volume(std::int32_t volume);

    [[nodiscard]] std::int32_t master_volume() const { return master_volume_; }

    // Every rate times `multiplier` / `divisor` (not 0), playing sounds
    // retuned.
    void set_rate_scale(std::int32_t divisor, std::int32_t multiplier);
    // Frees the slots of untracked sounds that have stopped.
    void release_finished();
    // Frees the slots of untracked sounds still playing, which silences
    // them; how many.
    std::int32_t release_untracked_playing();
    // As the sound system is destroyed: every slot's sound stops, playing or
    // finished, tracked or not, slot by slot.
    void release_all();

    // The sink's voice in a playing slot (for the tests).
    [[nodiscard]] VoiceId slot_voice(std::size_t slot) const { return slots_.at(slot).voice; }

private:
    struct Slot {
        VoiceId voice = NO_VOICE;
        std::int32_t handle = -1;  // the logical handle (0-63) tracking it, or -1
        std::int32_t priority = -1;
        std::int32_t base_rate = 0;       // the sample's rate times the pitch
        std::uint32_t rate = 0;           // what the voice plays at now
        std::uint32_t original_rate = 0;  // the sample's own rate
        bool full_volume = false;
        std::int32_t volume = 0;  // 16.16, before the master volume
    };

    [[nodiscard]] std::int32_t play(const PlayRequest& request);
    [[nodiscard]] std::int32_t select_slot(std::int32_t priority);
    [[nodiscard]] std::int32_t scaled_rate(std::int32_t base_rate) const;
    [[nodiscard]] std::int32_t heard_volume(const Slot& slot) const;
    void free_slot(Slot& slot);
    // The playing slot of a handle 1-64, or -1.
    [[nodiscard]] std::int32_t slot_of(std::int32_t handle) const;

    const SoundBank* bank_;
    VoiceSink* sink_;
    std::array<Slot, PLAYING_SLOTS> slots_{};
    std::array<std::int32_t, HANDLE_COUNT> handle_slot_{};  // the slot of each logical handle, or -1
    std::vector<std::int32_t> free_handles_;                // a stack: the next handle is the last
    std::vector<std::int32_t> used_handles_;
    std::int32_t master_volume_ = UNIT_VOLUME;
    std::int32_t rate_divisor_ = 1;
    std::int32_t rate_multiplier_ = 1;
};

}  // namespace wh::audio::classic
