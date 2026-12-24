// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sound/locked_mixer.hh>

namespace wh::sound {

LockedMixer::LockedMixer(const LockedMixer& other)
    : mixer_([&other] {
        const std::scoped_lock lock(other.mutex_);
        return other.mixer_;
    }()) {}

audio::VoiceId LockedMixer::start(const audio::VoiceStart& voice) {
    const std::scoped_lock lock(mutex_);
    return mixer_.start(voice);
}

void LockedMixer::stop(audio::VoiceId voice) {
    const std::scoped_lock lock(mutex_);
    mixer_.stop(voice);
}

void LockedMixer::set_rate(audio::VoiceId voice, std::uint32_t rate) {
    const std::scoped_lock lock(mutex_);
    mixer_.set_rate(voice, rate);
}

void LockedMixer::set_level(audio::VoiceId voice, std::int32_t level) {
    const std::scoped_lock lock(mutex_);
    mixer_.set_level(voice, level);
}

void LockedMixer::set_pan(audio::VoiceId voice, std::int32_t pan) {
    const std::scoped_lock lock(mutex_);
    mixer_.set_pan(voice, pan);
}

bool LockedMixer::playing(audio::VoiceId voice) const {
    const std::scoped_lock lock(mutex_);
    return mixer_.playing(voice);
}

void LockedMixer::play(const audio::MusicStart& music) {
    const std::scoped_lock lock(mutex_);
    mixer_.play(music);
}

void LockedMixer::stop() {
    const std::scoped_lock lock(mutex_);
    mixer_.stop();
}

void LockedMixer::set_music_level(std::int32_t level) {
    const std::scoped_lock lock(mutex_);
    mixer_.set_music_level(level);
}

bool LockedMixer::music_playing() const {
    const std::scoped_lock lock(mutex_);
    return mixer_.music_playing();
}

void LockedMixer::render(std::span<std::int16_t> stereo) {
    const std::scoped_lock lock(mutex_);
    mixer_.render(stereo);
}

}  // namespace wh::sound
