// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::frontend::ButtonSounds -- the samples WA.exe 3.8.1's front end
// plays for its buttons, each one of its start-up samples (wh-assets'
// frontend_sample_files):
//
//   HOVER    softclick.wav (23): the pointer comes onto a graphic button
//            (from normal to hovered or pressed)
//   CLICK    increaseiconnumber.wav (12): a graphic button pressed with
//            the left or the right button
//   REFUSED  cantclickhere.wav (27): a graphic button pressed while it is
//            disabled
//   YES      positive.wav (26): a message box's OK or Yes, played on
//            WM_LBUTTONDOWN
//   NO       negative-soft.wav (25): a message box's No or Cancel
//
// Each sample is one DirectSound buffer played from its start at the front
// end's effects level: played again, it starts over. They are made
// DSBCAPS_GLOBALFOCUS, heard in the background too.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/voice_sink.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::audio::frontend {

enum class ButtonSound : std::uint8_t {
    HOVER,
    CLICK,
    REFUSED,
    YES,
    NO,
};

inline constexpr std::size_t BUTTON_SOUND_COUNT = 5;

// The sound's place among the front end's start-up samples.
[[nodiscard]] std::size_t button_sound_entry(ButtonSound sound);

class ButtonSounds {
public:
    // Plays the samples of `bank` on `sink`; the bank holds the start-up
    // samples under their places as sample ids. Both must outlive this.
    ButtonSounds(VoiceSink& sink, const SoundBank& bank);

    // Plays `sample` from its start, once, at the level of `volume_percent`
    // (0-100); nothing for a sample the bank does not hold.
    void play(ButtonSound sound, std::int32_t volume_percent);

private:
    VoiceSink* sink_;
    const SoundBank* bank_;
    std::array<VoiceId, BUTTON_SOUND_COUNT> voices_{};
};

}  // namespace wh::audio::frontend
