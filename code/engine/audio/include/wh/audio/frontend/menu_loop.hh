// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::frontend::MenuLoop -- WA.exe 3.8.1's menu music: the front
// end's start-up sample fesfx\menu-loop.wav (the 25th), played looped from
// its start when the main menu shows and again after a match, stopped and
// rewound as a match starts. Its level is the front end's effects volume
// (Options\VolumeFX), set as it starts and while it plays when the Options
// slider moves. It is the one front-end buffer never made
// DSBCAPS_GLOBALFOCUS, so it is silent while the window is in the
// background.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/voice_sink.hh>

#include <cstddef>
#include <cstdint>

namespace wh::audio::frontend {

// menu-loop.wav's place among the front end's start-up samples
// (wh-assets' frontend_sample_files).
inline constexpr std::size_t MENU_LOOP_ENTRY = 24;

class MenuLoop {
public:
    // Plays `sample` of the sink's bank (menu-loop.wav's frames) at `rate`,
    // the file's own (DirectSound's buffer frequency). `sink` must outlive
    // the loop.
    MenuLoop(VoiceSink& sink, SampleId sample, std::uint32_t rate);

    // Plays the loop from its start, looped (DSBPLAY_LOOPING), at the level
    // of `volume_percent` (0-100).
    void play(std::int32_t volume_percent);
    // Stops the loop, then rewinds it.
    void stop();
    // The Options slider: the level of `volume_percent`, at once while it
    // plays, and for the next play().
    void set_volume(std::int32_t volume_percent);
    // The window came to the front or went to the background.
    void set_focused(bool focused);

    [[nodiscard]] bool playing() const { return voice_ != NO_VOICE; }

private:
    // The level the voice plays at: the volume's, or silence in the
    // background.
    [[nodiscard]] std::int32_t heard_level() const;

    VoiceSink* sink_;
    SampleId sample_;
    std::uint32_t rate_;
    std::int32_t volume_percent_ = 100;
    bool focused_ = true;
    VoiceId voice_ = NO_VOICE;
};

}  // namespace wh::audio::frontend
