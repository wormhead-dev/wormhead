// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::VoiceSink -- where the director's decisions go: voices started,
// stopped and changed, the way a DirectSound buffer is (frequency, volume
// and pan in millibels, looping or not). The mixer is one sink; the tests
// record into another. No device, no platform.
#pragma once

#include <wh/audio/bank/sound_bank.hh>

#include <cstdint>

namespace wh::audio {

// A playing voice's name, never 0 for a voice that started.
using VoiceId = std::uint32_t;
inline constexpr VoiceId NO_VOICE = 0;

struct VoiceStart {
    SampleId sample = 0;
    bool loop = false;
    std::uint32_t rate = 0;    // frames per second it plays at (DirectSound's frequency)
    std::int32_t level = 0;    // millibels, levels.hh
    std::int32_t pan = 0;      // millibels, levels.hh
    friend bool operator==(const VoiceStart&, const VoiceStart&) = default;
};

class VoiceSink {
public:
    virtual ~VoiceSink() = default;

    // Starts a voice from the beginning of its sample; no_voice when the
    // sample is not held.
    virtual VoiceId start(const VoiceStart& voice) = 0;
    // Stops a voice and forgets it; its id is never used again.
    virtual void stop(VoiceId voice) = 0;
    virtual void set_rate(VoiceId voice, std::uint32_t rate) = 0;
    virtual void set_level(VoiceId voice, std::int32_t level) = 0;
    virtual void set_pan(VoiceId voice, std::int32_t pan) = 0;
    // Whether a started voice is still sounding: false once a voice that
    // does not loop has played its last frame, and for a voice not known.
    [[nodiscard]] virtual bool playing(VoiceId voice) const = 0;

protected:
    VoiceSink() = default;
    VoiceSink(const VoiceSink&) = default;
    VoiceSink(VoiceSink&&) = default;
    VoiceSink& operator=(const VoiceSink&) = default;
    VoiceSink& operator=(VoiceSink&&) = default;
};

}  // namespace wh::audio
