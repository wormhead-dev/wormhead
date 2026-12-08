// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::MusicSink -- where the match's music plays: one stream at a
// time, beside the voices. The mixer is one; a backend may stream instead.
#pragma once

#include <wh/audio/bank/pcm.hh>

#include <cstddef>
#include <cstdint>

namespace wh::audio {

struct MusicStart {
    const Pcm* pcm = nullptr;     // must outlive the stream
    std::size_t end = 0;          // frames played, from the first
    bool loop = false;
    std::size_t loop_start = 0;   // the frame a loop starts again from
    std::int32_t level = 0;       // millibels, levels.hh
};

class MusicSink {
public:
    virtual ~MusicSink() = default;

    // Starts a stream from its first frame, stopping the one before.
    virtual void play(const MusicStart& music) = 0;
    virtual void stop() = 0;
    virtual void set_music_level(std::int32_t level) = 0;
    // Whether a stream sounds: false once one that does not loop has played
    // its last frame, and when none was started.
    [[nodiscard]] virtual bool music_playing() const = 0;

protected:
    MusicSink() = default;
    MusicSink(const MusicSink&) = default;
    MusicSink(MusicSink&&) = default;
    MusicSink& operator=(const MusicSink&) = default;
    MusicSink& operator=(MusicSink&&) = default;
};

}  // namespace wh::audio
