// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/audio.hh>

#include <SDL3/SDL_audio.h>

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace wh::sdl {

// Fills `stereo` (left, right, left, ...) with the next frames of sound; what
// it leaves is silence, and an empty source is silence too.
//
// SDL calls it on its audio thread, with the stream locked, each time the
// device needs more. So what it reads is behind a lock of its own, it is
// quick, since the device waits for it, and it never throws, since nothing
// on that thread could catch it. And nothing that holds a lock the source
// takes may call the stream or let it close: each would wait for the other.
using AudioSource = std::function<void(std::span<std::int16_t> stereo)>;

struct DestroyAudioStream {
    void operator()(SDL_AudioStream* stream) const { SDL_DestroyAudioStream(stream); }
};

// The default playback device, playing the 16-bit stereo frames it pulls from
// its source as it needs more. It holds SDL's audio for as long as it lives.
class AudioStream {
public:
    // The rates a stream opens for, in frames a second.
    static constexpr std::uint32_t LOWEST_RATE = 8000;
    static constexpr std::uint32_t HIGHEST_RATE = 192000;

    // Opens the device and starts to play `rate` frames a second of what
    // `source` gives; SDL turns them into the device's own rate. The source
    // is asked for one of the device's buffers at a time, whose size is the
    // driver's and the device's to choose, so nothing may count on it.
    [[nodiscard]] static std::expected<AudioStream, std::string> open(std::uint32_t rate, AudioSource&& source);

    // A stream moved from only closes: its pause and resume are errors, and
    // a source given to it is dropped.
    AudioStream(AudioStream&&) noexcept;
    // Assigning member by member would free the source before its stream.
    AudioStream& operator=(AudioStream&&) = delete;
    ~AudioStream();

    // A paused stream pulls nothing from its source, and the device plays
    // silence.
    [[nodiscard]] std::expected<void, std::string> pause();
    [[nodiscard]] std::expected<void, std::string> resume();
    [[nodiscard]] bool paused() const;

    // The frames a second the source gives, as the stream was opened.
    [[nodiscard]] std::uint32_t rate() const { return rate_; }

    // Another source from the next frames the device needs, at the same
    // rate: the one before is no longer called once this returns. Never
    // called from inside a source, which it would free while it runs.
    void set_source(AudioSource&& source);

private:
    struct Pull;

    AudioStream(Audio&& audio, std::unique_ptr<Pull>&& pull, SDL_AudioStream* stream, std::uint32_t rate);

    // First, so it goes last: when the last hold of SDL's audio goes, SDL
    // frees every stream itself.
    Audio audio_;
    // What SDL's callback reads, at an address a move doesn't change. Before
    // the stream, so the stream, and with it the callback, goes first.
    std::unique_ptr<Pull> pull_;
    std::unique_ptr<SDL_AudioStream, DestroyAudioStream> stream_;
    std::uint32_t rate_;
};

}  // namespace wh::sdl
