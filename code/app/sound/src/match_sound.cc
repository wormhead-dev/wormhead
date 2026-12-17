// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sound/match_sound.hh>

#include <wh/audio/director/listener.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sound/volume.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::sound {

namespace {

// WA's default stereo separation.
constexpr std::int32_t STEREO_SEPARATION = 0x10000;
// Where the match's music is, as WA's front end sets it.
constexpr std::string_view MUSIC_FOLDER = "DATA\\Streams";
// The playlist's length, and the tracks the front end picks from.
constexpr std::size_t PLAYLIST_LENGTH = 16;
constexpr std::uint32_t PICKED_TRACKS = 11;
// What each frame tells the director but the master volume and the music's
// share, from before the first: a volume set before it is the music's at its
// share too.
constexpr audio::AudioOptions MATCH_OPTIONS{.stereo = STEREO_SEPARATION, .music_percent = MATCH_MUSIC_VOLUME};

// The music's share is a percent of the master volume, as a volume is of
// full.
static_assert(FULL_VOLUME == 100);

// The frames the stream asks for are mixed this many values at a time, on a
// buffer of the call's own, so its thread allocates nothing. Even, so every
// piece but the last is whole frames.
constexpr std::size_t MIX_VALUES = 1024;

std::string load_error(assets::SpeechBankError error) {
    switch (error) {
    case assets::SpeechBankError::TOO_MANY_TEAMS:
        return "more teams than WA's six";
    case assets::SpeechBankError::NAME_TOO_LONG:
        return "a speech bank's name is too long for WA";
    }

    return std::format("speech bank error {}", std::to_underlying(error));
}

std::int16_t held_sum(std::int16_t first, std::int16_t second) {
    constexpr std::int32_t LEAST = std::numeric_limits<std::int16_t>::min();
    constexpr std::int32_t MOST = std::numeric_limits<std::int16_t>::max();
    return static_cast<std::int16_t>(std::clamp(first + second, LEAST, MOST));
}

}  // namespace

std::vector<std::int32_t> music_playlist(const std::function<std::uint32_t()>& draw) {
    std::vector<std::int32_t> tracks(PLAYLIST_LENGTH);
    for (std::int32_t& track : tracks) {
        track = static_cast<std::int32_t>(draw() % PICKED_TRACKS) + 1;
    }

    return tracks;
}

std::expected<std::shared_ptr<MatchSound>, std::string> MatchSound::load(const audio::FileSource& files,
                                                                         std::span<const assets::SpeechBankPlace> teams,
                                                                         const assets::SpeechBankPlace& common,
                                                                         std::uint32_t output_rate,
                                                                         std::span<const std::int32_t> playlist,
                                                                         const assets::LoadStep& step) {
    auto bank = audio::ClassicBank::load(files, teams, common, step);
    if (!bank) {
        return std::unexpected(load_error(bank.error()));
    }

    return std::make_shared<MatchSound>(*std::move(bank), files, output_rate, playlist);
}

MatchSound::MatchSound(audio::ClassicBank&& bank, const audio::FileSource& files, std::uint32_t output_rate,
                       std::span<const std::int32_t> playlist)
    : bank_(std::move(bank))
    , mixer_(bank_, output_rate)
    , music_(files, std::string(MUSIC_FOLDER), mixer_)
    , director_(bank_, mixer_, &music_, MATCH_OPTIONS) {
    music_.start(playlist);
    // The first track is heard at its share from the start, not at the full
    // level a stream opens at.
    hear_master();
}

void MatchSound::on_event(const sim::MatchEvent& event) {
    const std::scoped_lock lock(mutex_);
    director_.on_event(event);
    if (rollback_) {
        rollback_->on_event(event);
    }
}

void MatchSound::end_step(const sim::MatchState& match) {
    const std::scoped_lock lock(mutex_);
    const audio::SimView view(match);
    director_.end_step(view);
    if (rollback_) {
        rollback_->end_step(view);
    }
}

void MatchSound::frame(const sim::MatchState& match, const audio::Listener& listener) {
    const std::scoped_lock lock(mutex_);
    director_.frame(audio::SimView(match), listener, options());
}

void MatchSound::presentation(const sim::MatchState& match) {
    const std::scoped_lock lock(mutex_);
    director_.presentation(audio::SimView(match));
}

void MatchSound::reload() {
    const std::scoped_lock lock(mutex_);
    director_.reload();
    if (rollback_) {
        rollback_->reload();
    }
}

void MatchSound::follow_rollbacks() {
    const std::scoped_lock lock(mutex_);
    rollback_.emplace();
}

void MatchSound::step_final(const sim::MatchState& after, std::span<const sim::MatchEvent> events) {
    const std::scoped_lock lock(mutex_);
    if (rollback_) {
        rollback_->step_final(events, audio::SimView(after));
    }
}

void MatchSound::rolled_back(const sim::MatchState& match, std::span<const audio::AheadSounds> ahead) {
    const std::scoped_lock lock(mutex_);
    if (!rollback_) {
        return;
    }

    const std::vector<sim::MatchEvent> cues = rollback_->rolled_back(ahead);
    if (cues.empty()) {
        return;
    }

    for (const sim::MatchEvent& cue : cues) {
        director_.on_event(cue);
    }

    director_.end_step(audio::SimView(match));
}

void MatchSound::end_replay_slowdown() {
    const std::scoped_lock lock(mutex_);
    director_.end_replay_slowdown();
}

void MatchSound::play_one_shot(const audio::classic::ScreenSound& sound) {
    const std::scoped_lock lock(mutex_);
    director_.play_one_shot(sound);
}

void MatchSound::loading_tick(std::int32_t percent) {
    const std::scoped_lock lock(mutex_);
    director_.loading_tick(percent, math::Fixed::ONE_RAW);
}

void MatchSound::start_music(std::span<const std::int32_t> playlist) {
    const std::scoped_lock lock(mutex_);
    music_.start(playlist);
    hear_master();
}

void MatchSound::end() {
    const std::scoped_lock lock(mutex_);
    director_.end();
    music_.stop();
}

void MatchSound::set_volume(std::int32_t percent) {
    const std::scoped_lock lock(mutex_);
    volume_ = std::clamp(percent, 0, FULL_VOLUME);
    hear_master();
}

std::int32_t MatchSound::volume() const {
    const std::scoped_lock lock(mutex_);
    return volume_;
}

void MatchSound::set_music_volume(std::int32_t percent) {
    const std::scoped_lock lock(mutex_);
    music_volume_ = std::clamp(percent, 0, FULL_VOLUME);
    hear_master();
}

void MatchSound::set_in_front(bool in_front) {
    const std::scoped_lock lock(mutex_);
    in_front_ = in_front;
    hear_master();
}

void MatchSound::set_fade(std::int32_t fade) {
    const std::scoped_lock lock(mutex_);
    fade_ = std::clamp(fade, 0, math::Fixed::ONE_RAW);
    hear_master();
}

void MatchSound::set_silence(bool skipped, std::uint32_t mark) {
    const std::scoped_lock lock(mutex_);
    skipped_ = skipped;
    mark_ = mark;
}

void MatchSound::mix_into(std::span<std::int16_t> stereo) {
    std::array<std::int16_t, MIX_VALUES> mixed{};
    for (std::size_t at = 0; at < stereo.size(); at += mixed.size()) {
        const auto part = stereo.subspan(at, std::min(mixed.size(), stereo.size() - at));
        const auto frames = std::span(mixed).first(part.size());
        mixer_.render(frames);
        std::ranges::transform(part, frames, part.begin(), held_sum);
    }
}

void MatchSound::hear_master() {
    director_.master_volume(master());
    // The director gives the music its share of the master volume as the
    // last frame's options had it; the share set since comes with the next.
    music_.set_volume(math::wrapping_mul(master(), music_volume_) / FULL_VOLUME);
}

std::int32_t MatchSound::master() const {
    if (!in_front_) {
        return 0;
    }

    return std::min(volume_ * math::Fixed::ONE_RAW / FULL_VOLUME, math::Fixed::ONE_RAW - fade_);
}

audio::AudioOptions MatchSound::options() const {
    audio::AudioOptions options = MATCH_OPTIONS;
    options.master_volume = master();
    options.music_percent = music_volume_;
    options.silent = skipped_;
    options.silent_until_frame = mark_;
    return options;
}

}  // namespace wh::sound
