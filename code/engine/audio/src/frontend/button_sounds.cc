// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/frontend/button_sounds.hh>

#include <wh/audio/bank/pcm.hh>
#include <wh/audio/frontend/previews.hh>

#include <array>
#include <cstddef>

namespace wh::audio::frontend {

namespace {

// The samples' places, in ButtonSound's order: softclick.wav,
// increaseiconnumber.wav, cantclickhere.wav, positive.wav and
// negative-soft.wav.
constexpr std::array<std::size_t, BUTTON_SOUND_COUNT> ENTRIES{23, 12, 27, 26, 25};

}  // namespace

std::size_t button_sound_entry(ButtonSound sound) { return ENTRIES.at(static_cast<std::size_t>(sound)); }

ButtonSounds::ButtonSounds(VoiceSink& sink, const SoundBank& bank) : sink_(&sink), bank_(&bank) {}

void ButtonSounds::play(ButtonSound sound, std::int32_t volume_percent) {
    const auto sample = static_cast<SampleId>(button_sound_entry(sound));
    const Pcm* const pcm = bank_->pcm(sample);
    if (pcm == nullptr) {
        return;
    }

    // One DirectSound buffer: playing it again starts it over.
    VoiceId& voice = voices_.at(static_cast<std::size_t>(sound));
    if (voice != NO_VOICE) {
        sink_->stop(voice);
    }

    voice = sink_->start(
        {.sample = sample, .loop = false, .rate = pcm->rate, .level = frontend_level(volume_percent), .pan = 0});
}

}  // namespace wh::audio::frontend
