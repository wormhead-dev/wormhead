// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::LockedMixer -- the match's mixer, shared by the app's thread,
// which plays the voices and the music on it, and the stream's, which mixes
// it. Each call holds the mixer's own lock, so the stream waits for one call
// at most, never for a whole step's sounds nor for a track being read.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/mixer.hh>
#include <wh/audio/mixer/voice_sink.hh>
#include <wh/audio/music/music_sink.hh>

#include <cstdint>
#include <mutex>
#include <span>

namespace wh::sound {

class LockedMixer final : public audio::VoiceSink, public audio::MusicSink {
public:
    // Plays `bank`'s samples (which must outlive it) at `output_rate`.
    LockedMixer(const audio::SoundBank& bank, std::uint32_t output_rate) : mixer_(bank, output_rate) {}

    // A copy of `other`'s voices and music, taken with its lock held.
    LockedMixer(const LockedMixer& other);

    audio::VoiceId start(const audio::VoiceStart& voice) override;
    void stop(audio::VoiceId voice) override;
    void set_rate(audio::VoiceId voice, std::uint32_t rate) override;
    void set_level(audio::VoiceId voice, std::int32_t level) override;
    void set_pan(audio::VoiceId voice, std::int32_t pan) override;
    [[nodiscard]] bool playing(audio::VoiceId voice) const override;

    void play(const audio::MusicStart& music) override;
    void stop() override;
    void set_music_level(std::int32_t level) override;
    [[nodiscard]] bool music_playing() const override;

    // The next frames, as the mixer renders them.
    void render(std::span<std::int16_t> stereo);

private:
    mutable std::mutex mutex_;
    audio::Mixer mixer_;
};

}  // namespace wh::sound
