// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sound/menu_sound.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/bank/pcm.hh>
#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/frontend/previews.hh>
#include <wh/audio/mixer/voice_sink.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::sound {

namespace {

using audio::frontend::ButtonSound;
using audio::frontend::MenuLoop;

// Where the bank holds the Team editor's sample: past the front end's
// start-up samples.
audio::SampleId sample_place() { return static_cast<audio::SampleId>(assets::frontend_sample_files().size()); }

constexpr std::array BUTTON_SOUNDS{ButtonSound::HOVER, ButtonSound::CLICK, ButtonSound::REFUSED, ButtonSound::YES,
                                   ButtonSound::NO};
static_assert(BUTTON_SOUNDS.size() == audio::frontend::BUTTON_SOUND_COUNT);

// Reads each of the buttons' sounds into `bank`, and says how many it read.
std::size_t load_buttons(FrontendBank& bank, const audio::FileSource& files) {
    return static_cast<std::size_t>(std::ranges::count_if(BUTTON_SOUNDS, [&bank, &files](ButtonSound sound) {
        return bank.load(files, audio::frontend::button_sound_entry(sound));
    }));
}

// Reads menu-loop.wav into `bank`, and gives the music that plays it on
// `sink` at the file's own rate; none when it wasn't read.
std::optional<MenuLoop> load_loop(FrontendBank& bank, const audio::FileSource& files, audio::VoiceSink& sink) {
    if (!bank.load(files, audio::frontend::MENU_LOOP_ENTRY)) {
        return std::nullopt;
    }

    const auto sample = static_cast<audio::SampleId>(audio::frontend::MENU_LOOP_ENTRY);
    const audio::Pcm* frames = bank.pcm(sample);
    // The bank has just read it, so it is there; the check keeps a bank
    // that drops a sample from ever being read through a null.
    if (frames == nullptr) {
        return std::nullopt;
    }

    return MenuLoop(sink, sample, frames->rate);
}

}  // namespace

MenuSound::MenuSound(const audio::FileSource& files, std::uint32_t output_rate)
    : sounds_read_(load_buttons(bank_, files))
    , mixer_(bank_, output_rate)
    , buttons_(mixer_, bank_)
    , loop_(load_loop(bank_, files, mixer_)) {}

void MenuSound::play(ButtonSound sound) {
    const std::scoped_lock lock(mutex_);
    buttons_.play(sound, sounds_volume_);
}

bool MenuSound::play_sample(std::span<const std::uint8_t> wav) {
    const std::scoped_lock lock(mutex_);
    // The voice goes before the frames it plays are replaced.
    stop_sample_locked();

    const audio::SampleId sample = sample_place();
    if (!bank_.load_wav(wav, sample)) {
        return false;
    }

    const audio::Pcm* frames = bank_.pcm(sample);
    if (frames == nullptr) {
        return false;
    }

    sample_ = mixer_.start({.sample = sample,
                            .loop = false,
                            .rate = frames->rate,
                            .level = audio::frontend::frontend_level(sounds_volume_),
                            .pan = 0});
    return sample_ != audio::NO_VOICE;
}

void MenuSound::stop_sample() {
    const std::scoped_lock lock(mutex_);
    stop_sample_locked();
}

bool MenuSound::sample_playing() const {
    const std::scoped_lock lock(mutex_);
    return sample_ != audio::NO_VOICE && mixer_.playing(sample_);
}

void MenuSound::stop_sample_locked() {
    if (sample_ != audio::NO_VOICE) {
        mixer_.stop(std::exchange(sample_, audio::NO_VOICE));
    }
}

void MenuSound::play_music() {
    const std::scoped_lock lock(mutex_);
    if (loop_) {
        loop_->play(music_volume_);
    }
}

void MenuSound::stop_music() {
    const std::scoped_lock lock(mutex_);
    if (loop_) {
        loop_->stop();
    }
}

void MenuSound::set_focused(bool focused) {
    const std::scoped_lock lock(mutex_);
    if (loop_) {
        loop_->set_focused(focused);
    }
}

void MenuSound::set_sounds_volume(std::int32_t percent) {
    const std::scoped_lock lock(mutex_);
    sounds_volume_ = std::clamp(percent, 0, FULL_VOLUME);
}

std::int32_t MenuSound::sounds_volume() const {
    const std::scoped_lock lock(mutex_);
    return sounds_volume_;
}

void MenuSound::set_music_volume(std::int32_t percent) {
    const std::scoped_lock lock(mutex_);
    music_volume_ = std::clamp(percent, 0, FULL_VOLUME);
    if (loop_) {
        loop_->set_volume(music_volume_);
    }
}

std::int32_t MenuSound::music_volume() const {
    const std::scoped_lock lock(mutex_);
    return music_volume_;
}

void MenuSound::render(std::span<std::int16_t> stereo) {
    const std::scoped_lock lock(mutex_);
    mixer_.render(stereo);
}

}  // namespace wh::sound
