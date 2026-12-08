// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/audio_stream.hh>

#include <wh/sdl/messages.hh>

#include <cstddef>
#include <format>
#include <utility>
#include <vector>

namespace wh::sdl {

namespace {

constexpr int CHANNELS = 2;
constexpr std::size_t FRAME_BYTES = CHANNELS * sizeof(std::int16_t);

}  // namespace

struct AudioStream::Pull {
    AudioSource source;
    std::vector<std::int16_t> frames;

    // SDL's audio thread asks for at least `wanted` bytes more, which the
    // source gives in whole frames.
    static void SDLCALL more(void* user, SDL_AudioStream* stream, int wanted, int /*total*/) {
        if (wanted <= 0) {
            return;
        }

        auto& pull = *static_cast<Pull*>(user);
        const std::size_t count = (static_cast<std::size_t>(wanted) + FRAME_BYTES - 1) / FRAME_BYTES;
        pull.frames.assign(count * CHANNELS, 0);
        // An empty source leaves the silence.
        if (pull.source) {
            pull.source(pull.frames);
        }

        // A failure here has nobody to tell on this thread: the device plays
        // a gap and asks again.
        SDL_PutAudioStreamData(stream, pull.frames.data(), static_cast<int>(count * FRAME_BYTES));
    }
};

AudioStream::AudioStream(Audio&& audio, std::unique_ptr<Pull>&& pull, SDL_AudioStream* stream, std::uint32_t rate)
    : audio_(std::move(audio))
    , pull_(std::move(pull))
    , stream_(stream)
    , rate_(rate) {}

AudioStream::AudioStream(AudioStream&&) noexcept = default;

AudioStream::~AudioStream() = default;

std::expected<AudioStream, std::string> AudioStream::open(std::uint32_t rate, AudioSource&& source) {
    if (rate < LOWEST_RATE || rate > HIGHEST_RATE) {
        return std::unexpected(std::format("an audio stream of {} frames a second: the rate is {} to {}", rate,
                                           LOWEST_RATE, HIGHEST_RATE));
    }

    // The stream's own hold of SDL's audio, so no other's going frees the
    // stream under it.
    Audio audio;
    if (!audio.held()) {
        return std::unexpected(last_error());
    }

    auto pull = std::make_unique<Pull>(std::move(source));
    const SDL_AudioSpec spec{.format = SDL_AUDIO_S16, .channels = CHANNELS, .freq = static_cast<int>(rate)};
    SDL_AudioStream* opened =
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Pull::more, pull.get());
    if (opened == nullptr) {
        return std::unexpected(last_error());
    }

    AudioStream stream(std::move(audio), std::move(pull), opened, rate);
    // SDL opens the device paused.
    if (const auto playing = stream.resume(); !playing) {
        return std::unexpected(playing.error());
    }

    return stream;
}

std::expected<void, std::string> AudioStream::pause() {
    if (!SDL_PauseAudioStreamDevice(stream_.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::string> AudioStream::resume() {
    if (!SDL_ResumeAudioStreamDevice(stream_.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

bool AudioStream::paused() const { return stream_ != nullptr && SDL_AudioStreamDevicePaused(stream_.get()); }

void AudioStream::set_source(AudioSource&& source) {
    if (stream_ == nullptr) {
        return;
    }

    // SDL calls for more with the stream locked, so the sources change
    // between two calls. The one before is freed after, unlocked.
    AudioSource before = std::move(source);
    SDL_LockAudioStream(stream_.get());
    std::swap(pull_->source, before);
    SDL_UnlockAudioStream(stream_.get());
}

}  // namespace wh::sdl
