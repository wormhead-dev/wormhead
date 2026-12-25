// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::MusicPlayer -- WA.exe 3.8.1's match music: DATA\Streams'
// tracks 1-13 (wh-assets' match_track_file), each read as the game reads a
// stream (wh-assets' STREAM reader: the last 256 bytes never play, a loop
// starts again 4 bytes in).
// A playlist plays its tracks in order, moving on only when a turn starts
// after the last one ended; sudden death loops one track instead. Opening a
// track stops the one before, and a track that cannot be read leaves
// silence.
#pragma once

#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/bank/pcm.hh>
#include <wh/audio/music/music_sink.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::audio {

// The game's playlist holds at most 32 tracks.
inline constexpr std::size_t PLAYLIST_CAPACITY = 32;

class MusicPlayer {
public:
    // `files` and `sink` must outlive the player; `folder` is where the
    // tracks are, as the game's settings name it.
    MusicPlayer(FileSource files, std::string folder, MusicSink& sink);
    // The sink plays from the open track's frames, which the player holds:
    // the player stops the stream as it goes, and is never copied or moved.
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;
    MusicPlayer(MusicPlayer&&) = delete;
    MusicPlayer& operator=(MusicPlayer&&) = delete;

    // A copy of `other`'s state playing on `sink`: the private recording
    // stage's music keeps the track and the same stream frames.
    MusicPlayer(const MusicPlayer& other, MusicSink& sink);

    // The playlist, at most 32 tracks, and its first track at once. An
    // empty list changes nothing.
    void start(std::span<const std::int32_t> tracks);
    // A turn starts.
    void turn_started();
    // `track` over and over, the playlist forgotten.
    void play_looped(std::int32_t track);
    // Stops the music.
    void stop();
    // 16.16, clamped to 0..1, as millibels through WA.exe's table (the
    // voices' own); nothing while no stream is open.
    void set_volume(std::int32_t volume);

    // The track open, 0 for none.
    [[nodiscard]] std::int32_t track() const { return track_; }

private:
    // Opens `track`, looped or not.
    void open(std::int32_t track, bool loop);

    FileSource files_;
    std::string folder_;
    MusicSink* sink_;
    std::vector<std::int32_t> playlist_;
    std::size_t cursor_ = 0;
    std::shared_ptr<const Pcm> pcm_;
    std::int32_t track_ = 0;
};

}  // namespace wh::audio
