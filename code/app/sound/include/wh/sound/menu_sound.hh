// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::MenuSound -- the menu's sounds: the samples Worms Armageddon's
// front end plays for its buttons (wh-audio's ButtonSounds) and its music,
// menu-loop.wav looped (wh-audio's MenuLoop), on a mixer of their own that
// the app's audio stream pulls from. The app's thread plays them and the
// stream's thread pulls the frames, so every call that reaches the mixer
// holds one lock.
#pragma once

#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/audio/frontend/menu_loop.hh>
#include <wh/audio/mixer/mixer.hh>
#include <wh/audio/mixer/voice_sink.hh>
#include <wh/sound/frontend_bank.hh>
#include <wh/sound/volume.hh>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace wh::sound {

class MenuSound {
public:
    // The buttons' sounds and the music from the game's files, mixed for
    // `output_rate` frames a second. One whose file is missing, or isn't a
    // WAV the front end reads, is not heard.
    MenuSound(const audio::FileSource& files, std::uint32_t output_rate);

    // The mixer and the sounds keep the bank's address.
    MenuSound(const MenuSound&) = delete;
    MenuSound& operator=(const MenuSound&) = delete;
    MenuSound(MenuSound&&) = delete;
    MenuSound& operator=(MenuSound&&) = delete;
    ~MenuSound() = default;

    // From its start at the sounds' volume; played again while it sounds, it
    // starts over.
    void play(audio::frontend::ButtonSound sound);

    // A sample of a team's voice or fanfare from the Team editor, `wav` as the
    // front end reads a WAV, from its start at the sounds' volume, as WA.exe
    // plays it. The sample before stops. Whether it plays: not for bytes that
    // aren't such a WAV.
    bool play_sample(std::span<const std::uint8_t> wav);
    // The Team editor's sample stops, if it plays.
    void stop_sample();
    // Whether the Team editor's sample plays: played, and neither over nor
    // stopped yet.
    [[nodiscard]] bool sample_playing() const;

    // The music from its start, looped, at the music's volume; played again,
    // it starts over.
    void play_music();
    // The music stopped and rewound.
    void stop_music();
    // The window came to the front, or went to the background, where the
    // music is silent while it plays on and the buttons' sounds are still
    // heard, as the front end has them.
    void set_focused(bool focused);

    // The volume of the buttons' sounds, 0 to FULL_VOLUME and held to that:
    // the sounds played from now on are at it. FULL_VOLUME at first.
    void set_sounds_volume(std::int32_t percent);
    [[nodiscard]] std::int32_t sounds_volume() const;
    // The music's volume, 0 to FULL_VOLUME and held to that, heard at once.
    // FULL_VOLUME at first.
    void set_music_volume(std::int32_t percent);
    [[nodiscard]] std::int32_t music_volume() const;

    // The next frames of what plays (left, right, left, ...), for the audio
    // stream, on its thread.
    void render(std::span<std::int16_t> stereo);

    // How many of the buttons' sounds were read: audio's BUTTON_SOUND_COUNT
    // from a whole game folder.
    [[nodiscard]] std::size_t sounds_read() const { return sounds_read_; }

    // Whether the music was read.
    [[nodiscard]] bool has_music() const { return loop_.has_value(); }

private:
    // stop_sample, with the lock held.
    void stop_sample_locked();

    // The volumes are read under it too, from const calls.
    mutable std::mutex mutex_;
    FrontendBank bank_;
    std::size_t sounds_read_;
    audio::Mixer mixer_;
    audio::frontend::ButtonSounds buttons_;
    std::optional<audio::frontend::MenuLoop> loop_;
    audio::VoiceId sample_ = audio::NO_VOICE;
    std::int32_t sounds_volume_ = FULL_VOLUME;
    std::int32_t music_volume_ = FULL_VOLUME;
};

}  // namespace wh::sound
