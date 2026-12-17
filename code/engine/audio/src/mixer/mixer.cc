// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/mixer/mixer.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace wh::audio {

namespace {

constexpr unsigned POSITION_BITS = 32;
constexpr std::uint64_t FRACTION_MASK = (std::uint64_t{1} << POSITION_BITS) - 1;
// The interpolation weight keeps the top 15 bits of the position's fraction.
constexpr unsigned WEIGHT_BITS = 15;
constexpr unsigned WEIGHT_SHIFT = POSITION_BITS - WEIGHT_BITS;
constexpr unsigned GAIN_SHIFT = 15;

// The value between two frames, `weight` (0..32767) of the way to `next`.
std::int32_t interpolate(std::int32_t current, std::int32_t next, std::int32_t weight) {
    return current + (((next - current) * weight) >> WEIGHT_BITS);
}

std::int16_t clip(std::int32_t value) {
    return static_cast<std::int16_t>(std::clamp<std::int32_t>(value, std::numeric_limits<std::int16_t>::min(),
                                                              std::numeric_limits<std::int16_t>::max()));
}

}  // namespace

Mixer::Mixer(const SoundBank& bank, std::uint32_t output_rate) : bank_(&bank), output_rate_(output_rate) {}

VoiceId Mixer::start(const VoiceStart& voice) {
    const Pcm* pcm = bank_->pcm(voice.sample);
    if (pcm == nullptr) {
        return NO_VOICE;
    }

    Voice& added = voices_.emplace_back();
    added.id = next_id_++;
    added.pcm = pcm;
    added.end = pcm->frames;
    added.step = step_for(voice.rate);
    added.loop = voice.loop;
    added.finished = pcm->frames == 0;
    added.level = voice.level;
    added.pan = voice.pan;
    added.gain = stereo_gain(voice.level, voice.pan);
    return added.id;
}

void Mixer::stop(VoiceId voice) {
    std::erase_if(voices_, [voice](const Voice& playing) { return playing.id == voice; });
}

void Mixer::set_rate(VoiceId voice, std::uint32_t rate) {
    if (Voice* found = find(voice)) {
        found->step = step_for(rate);
    }
}

void Mixer::set_level(VoiceId voice, std::int32_t level) {
    if (Voice* found = find(voice)) {
        found->level = level;
        found->gain = stereo_gain(level, found->pan);
    }
}

void Mixer::set_pan(VoiceId voice, std::int32_t pan) {
    if (Voice* found = find(voice)) {
        found->pan = pan;
        found->gain = stereo_gain(found->level, pan);
    }
}

bool Mixer::playing(VoiceId voice) const {
    const Voice* found = find(voice);
    return found != nullptr && !found->finished;
}

std::optional<std::size_t> Mixer::position(VoiceId voice) const {
    const Voice* found = find(voice);
    if (found == nullptr) {
        return std::nullopt;
    }

    const std::uint64_t whole = found->position >> POSITION_BITS;
    return static_cast<std::size_t>(whole);
}

void Mixer::set_position(VoiceId voice, std::size_t frame) {
    Voice* found = find(voice);
    if (found == nullptr) {
        return;
    }

    const std::size_t at = std::min(frame, found->end);
    found->position = static_cast<std::uint64_t>(at) << POSITION_BITS;
    found->finished = at == found->end && (!found->loop || found->end == 0);

    if (found->loop && at == found->end) {
        found->position = static_cast<std::uint64_t>(found->loop_start) << POSITION_BITS;
    }
}

void Mixer::render(std::span<std::int16_t> stereo) {
    for (std::size_t index = 0; index + 1 < stereo.size(); index += 2) {
        std::int32_t left = 0;
        std::int32_t right = 0;

        for (Voice& voice : voices_) {
            mix_frame(voice, left, right);
        }

        if (music_) {
            mix_frame(*music_, left, right);
        }

        stereo[index] = clip(left);
        stereo[index + 1] = clip(right);
    }

    if (stereo.size() % 2 != 0) {
        stereo.back() = 0;
    }
}

void Mixer::mix_frame(Voice& voice, std::int32_t& left, std::int32_t& right) {
    if (voice.finished) {
        return;
    }

    const Pcm& pcm = *voice.pcm;
    // Named first, so GCC sees no useless cast where std::size_t is 64 bits
    // and MSVC no narrowing where it is 32.
    const std::uint64_t whole = voice.position >> POSITION_BITS;
    const auto frame = static_cast<std::size_t>(whole);
    // The frame after the last is the loop's first again for a loop,
    // silence else.
    const std::size_t next = frame + 1 < voice.end ? frame + 1 : voice.loop_start;
    const bool next_sounds = frame + 1 < voice.end || voice.loop;
    const auto weight = static_cast<std::int32_t>((voice.position & FRACTION_MASK) >> WEIGHT_SHIFT);

    for (std::size_t channel = 0; channel < 2; ++channel) {
        const std::int32_t current = pcm.at(frame, channel);
        const std::int32_t following = next_sounds ? pcm.at(next, channel) : 0;
        const std::int32_t value = interpolate(current, following, weight);
        std::int32_t& sum = channel == 0 ? left : right;
        sum += (value * (channel == 0 ? voice.gain.left : voice.gain.right)) >> GAIN_SHIFT;
    }

    voice.position += voice.step;
    const std::uint64_t length = static_cast<std::uint64_t>(voice.end) << POSITION_BITS;
    if (voice.position < length) {
        return;
    }

    if (!voice.loop) {
        voice.finished = true;
        return;
    }

    const std::uint64_t start = static_cast<std::uint64_t>(voice.loop_start) << POSITION_BITS;
    voice.position = start + (voice.position - length) % (length - start);
}

// A loop that would start at or past its end starts at the first frame.
void Mixer::play(const MusicStart& music) {
    music_ = std::make_unique<Voice>();
    Voice& stream = *music_;
    stream.pcm = music.pcm;
    stream.end = std::min(music.end, music.pcm->frames);
    stream.loop = music.loop;
    stream.loop_start = music.loop_start < stream.end ? music.loop_start : 0;
    stream.step = step_for(music.pcm->rate);
    stream.finished = stream.end == 0;
    stream.level = music.level;
    stream.gain = stereo_gain(music.level, 0);
}

void Mixer::stop() { music_.reset(); }

void Mixer::set_music_level(std::int32_t level) {
    if (!music_) {
        return;
    }

    music_->level = level;
    music_->gain = stereo_gain(level, 0);
}

bool Mixer::music_playing() const { return music_ && !music_->finished; }

Mixer::Voice* Mixer::find(VoiceId voice) {
    const auto found = std::ranges::find(voices_, voice, &Voice::id);
    return found == voices_.end() ? nullptr : &*found;
}

const Mixer::Voice* Mixer::find(VoiceId voice) const {
    const auto found = std::ranges::find(voices_, voice, &Voice::id);
    return found == voices_.end() ? nullptr : &*found;
}

std::uint64_t Mixer::step_for(std::uint32_t rate) const {
    return (static_cast<std::uint64_t>(rate) << POSITION_BITS) / output_rate_;
}

}  // namespace wh::audio
