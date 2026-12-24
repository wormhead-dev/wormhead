// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/music/music_player.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/wav.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/math/fixed.hh>

#include <algorithm>
#include <utility>

namespace wh::audio {

namespace {

constexpr std::uint32_t LOWEST_RATE = 100;     // DSBFREQUENCY_MIN
constexpr std::uint32_t HIGHEST_RATE = 200000;  // DSBFREQUENCY_MAX

// What IDirectSound::CreateSoundBuffer takes for the stream's buffer, by
// DirectSound's documented rules, as wh-assets applies them to samples.
bool streamable(const assets::WaveFormat& format) {
    return (format.channels == 1 || format.channels == 2) &&
           (format.bits_per_sample == 8 || format.bits_per_sample == 16) && format.samples_per_second >= LOWEST_RATE &&
           format.samples_per_second <= HIGHEST_RATE &&
           format.block_align == format.channels * format.bits_per_sample / 8;
}

}  // namespace

MusicPlayer::MusicPlayer(FileSource files, std::string folder, MusicSink& sink)
    : files_(std::move(files))
    , folder_(std::move(folder))
    , sink_(&sink) {}

MusicPlayer::MusicPlayer(const MusicPlayer& other, MusicSink& sink)
    : files_(other.files_)
    , folder_(other.folder_)
    , sink_(&sink)
    , playlist_(other.playlist_)
    , cursor_(other.cursor_)
    , pcm_(other.pcm_)
    , track_(other.track_) {}

MusicPlayer::~MusicPlayer() {
    if (pcm_) {
        sink_->stop();
    }
}

void MusicPlayer::start(std::span<const std::int32_t> tracks) {
    if (tracks.empty()) {
        return;
    }

    playlist_.assign(tracks.begin(),
                     tracks.begin() + static_cast<std::ptrdiff_t>(std::min(tracks.size(), PLAYLIST_CAPACITY)));
    cursor_ = 0;
    open(playlist_.front(), false);
}

void MusicPlayer::turn_started() {
    if (playlist_.empty() || sink_->music_playing()) {
        return;
    }

    cursor_ = (cursor_ + 1) % playlist_.size();
    open(playlist_[cursor_], false);
}

void MusicPlayer::play_looped(std::int32_t track) {
    playlist_.clear();
    open(track, true);
}

// It closes only a stream that still plays; a finished one stays open, its
// level still set.
void MusicPlayer::stop() {
    if (!sink_->music_playing()) {
        return;
    }

    sink_->stop();
    pcm_.reset();
    track_ = 0;
}

void MusicPlayer::set_volume(std::int32_t volume) {
    if (!pcm_) {
        return;
    }

    sink_->set_music_level(classic::volume_millibels(std::clamp(volume, 0, math::Fixed::ONE_RAW)));
}

// The track's file in the folder, read with the game's stream rules; the
// stream before it closes first, and a new stream starts at full level
// until the next set_volume.
void MusicPlayer::open(std::int32_t track, bool loop) {
    if (pcm_) {
        sink_->stop();
        pcm_.reset();
        track_ = 0;
    }

    const auto file = assets::match_track_file(track);
    if (!file) {
        return;
    }

    const auto bytes = files_(folder_ + "\\" + std::string(*file));
    if (!bytes) {
        return;
    }

    const auto wav = assets::read_wav(*bytes, assets::WavReader::STREAM);
    if (!wav) {
        return;
    }

    if (!streamable(wav->format)) {
        return;
    }

    const std::size_t block = wav->format.block_align;
    pcm_ = std::make_shared<const Pcm>(pcm_from_wav(*wav));
    track_ = track;
    sink_->play({.pcm = pcm_.get(),
                 .end = (wav->data_size - assets::STREAM_UNPLAYED_TAIL) / block,
                 .loop = loop,
                 .loop_start = assets::STREAM_LOOP_START / block,
                 .level = 0});
}

}  // namespace wh::audio
