// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::Mixer -- voices to interleaved 16-bit stereo, at the output's
// rate. Each voice steps through its sample at its own rate with linear
// interpolation between frames on a 32.32 position, is scaled by its stereo
// gain (levels.hh) and summed; the sum is clipped to 16 bits. All integer, so
// the same voices render the same bytes everywhere.
//
// The mixer keeps no clock of its own: a voice advances only as frames are
// rendered, so the app's audio callback (or a test) is its clock.
#pragma once

#include <wh/audio/mixer/levels.hh>
#include <wh/audio/mixer/voice_sink.hh>
#include <wh/audio/music/music_sink.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace wh::audio {

class Mixer final : public VoiceSink, public MusicSink {
public:
    // Plays `bank`'s samples (which must outlive the mixer) at `output_rate`
    // frames per second (not 0).
    Mixer(const SoundBank& bank, std::uint32_t output_rate);

    VoiceId start(const VoiceStart& voice) override;
    void stop(VoiceId voice) override;
    void set_rate(VoiceId voice, std::uint32_t rate) override;
    void set_level(VoiceId voice, std::int32_t level) override;
    void set_pan(VoiceId voice, std::int32_t pan) override;
    [[nodiscard]] bool playing(VoiceId voice) const override;

    // The frame a voice plays next (a DirectSound buffer's play cursor), or
    // nothing for a voice not known; moving it to `frame` (past the sample's
    // end: its end, where it has finished unless it loops).
    [[nodiscard]] std::optional<std::size_t> position(VoiceId voice) const;
    void set_position(VoiceId voice, std::size_t frame);

    // The music: one stream, mixed after the voices.
    void play(const MusicStart& music) override;
    void stop() override;
    void set_music_level(std::int32_t level) override;
    [[nodiscard]] bool music_playing() const override;

    // Fills `stereo` (left, right, left, ...; an odd last value is left as
    // silence) with the next frames of every voice, and moves them on.
    void render(std::span<std::int16_t> stereo);

    // The voices started and not yet stopped, sounding or finished.
    [[nodiscard]] std::size_t voices() const { return voices_.size(); }

private:
    struct Voice {
        VoiceId id = NO_VOICE;
        const Pcm* pcm = nullptr;
        std::size_t end = 0;         // frames played
        std::size_t loop_start = 0;  // where a loop starts again
        std::uint64_t position = 0;  // frames, 32.32
        std::uint64_t step = 0;      // frames per output frame, 32.32
        bool loop = false;
        bool finished = false;
        std::int32_t level = 0;
        std::int32_t pan = 0;
        StereoGain gain;
    };

    [[nodiscard]] Voice* find(VoiceId voice);
    [[nodiscard]] const Voice* find(VoiceId voice) const;
    [[nodiscard]] std::uint64_t step_for(std::uint32_t rate) const;
    static void mix_frame(Voice& voice, std::int32_t& left, std::int32_t& right);

    const SoundBank* bank_;
    std::uint32_t output_rate_;
    VoiceId next_id_ = 1;
    std::vector<Voice> voices_;
    std::unique_ptr<Voice> music_;
};

}  // namespace wh::audio
