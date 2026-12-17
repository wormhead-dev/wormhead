// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::MatchSound -- a match's sounds: its effects and its teams'
// speech from the game's files (wh-audio's ClassicBank), played as WA plays
// them (ClassicDirector), and its music from DATA\Streams (MusicPlayer), on
// a mixer of their own that the app's audio stream pulls from. The app's
// thread tells it of the match's steps and frames, each call holding one
// lock, and the stream's thread pulls the frames holding only the mixer's,
// so it never waits for a step's sounds nor for a track being read.
#pragma once

#include <wh/assets/load_step.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/director/listener.hh>
#include <wh/audio/director/rollback_sounds.hh>
#include <wh/audio/music/music_player.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sound/locked_mixer.hh>
#include <wh/sound/volume.hh>

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::sound {

// The music's playlist as WA's front end draws it: 16 tracks, each `draw()` %
// 11 + 1, with the game's rand(), never the match's own draws.
[[nodiscard]] std::vector<std::int32_t> music_playlist(const std::function<std::uint32_t()>& draw);

class MatchSound {
public:
    // The effects, and the speech of `teams` (WA's order, at most six) with
    // `common` the bank of the lines theirs lack, from `files`, mixed for
    // `output_rate` frames a second, and the music of `playlist`, its first
    // track at once; no music without one. A file missing, or one that isn't
    // a WAV WA reads, is a sound not heard; only names WA's banks can't hold
    // fail. `files` is kept, for the music's next tracks. Shared, as the match
    // tells it and the stream pulls from it.
    // `step` is called for each step of the loading WA.exe's loading screen
    // counts (audio::ClassicBank::load), on the thread that loads.
    [[nodiscard]] static std::expected<std::shared_ptr<MatchSound>, std::string> load(
        const audio::FileSource& files, std::span<const assets::SpeechBankPlace> teams,
        const assets::SpeechBankPlace& common, std::uint32_t output_rate, std::span<const std::int32_t> playlist = {},
        const assets::LoadStep& step = {});

    MatchSound(audio::ClassicBank&& bank, const audio::FileSource& files, std::uint32_t output_rate,
               std::span<const std::int32_t> playlist);

    // The mixer and the director keep the bank's address.
    MatchSound(const MatchSound&) = delete;
    MatchSound& operator=(const MatchSound&) = delete;
    MatchSound(MatchSound&&) = delete;
    MatchSound& operator=(MatchSound&&) = delete;
    ~MatchSound() = default;

    // A cue of the step in progress, or one the world's display ticks queued
    // between the steps (an ember's sizzle), heard once the next step has
    // ended.
    void on_event(const sim::MatchEvent& event);
    // The step has ended: its sounds play, as `match` is now.
    void end_step(const sim::MatchState& match);
    // A frame is shown, its camera `listener`: the sounds heard from points
    // follow it, and the voices that finished are let go.
    void frame(const sim::MatchState& match, const audio::Listener& listener);
    // A tick of the display: the ambience `match` asks for.
    void presentation(const sim::MatchState& match);
    // The match was rebuilt from its snapshot for the instant replay: the
    // sounds of the objects it had stop.
    void reload();
    // A round whose steps taken ahead can be taken back (WORMHEAD's realtime
    // rule over a network): from now on what the director hears is kept
    // (wh::audio::RollbackSounds), to be set right after a rollback.
    void follow_rollbacks();
    // A step is the match's for good (EngineOptions::step_final).
    void step_final(const sim::MatchState& after, std::span<const sim::MatchEvent> events);
    // The match went back and took the steps now ahead again, quietly
    // (EngineOptions::after_rollback): the director hears the cues that set
    // it right, as a step of their own.
    void rolled_back(const sim::MatchState& match, std::span<const audio::AheadSounds> ahead);
    // Space cut the instant replay's slow motion short: the sounds no object
    // keeps stop.
    void end_replay_slowdown();
    // A sound played at once, kept by nobody, whatever the match's silence,
    // as the weapon panel plays its clicks.
    void play_one_shot(const audio::classic::ScreenSound& sound);
    // The loading screen's tick as the loading reaches `percent`
    // (ClassicDirector::loading_tick). WA.exe plays it at the match's volume
    // while its master volume is still whole; here the master is the match's
    // volume from the start, so the tick is played whole and heard as loud.
    void loading_tick(std::int32_t percent);
    // The music of `playlist` starts, its first track at once, for a match
    // loaded without one, once its loading screen is gone.
    void start_music(std::span<const std::int32_t> playlist);
    // The match is over, and its sounds with it: every one still playing stops,
    // and the music.
    void end();

    // The match's volume, 0 to FULL_VOLUME and held to that, heard at once.
    // FULL_VOLUME at first.
    void set_volume(std::int32_t percent);
    // The match's volume, as held.
    [[nodiscard]] std::int32_t volume() const;
    // The music's share of the match's volume, 0 to FULL_VOLUME and held to
    // that, as WA's music volume is, heard at once. MATCH_MUSIC_VOLUME at
    // first.
    void set_music_volume(std::int32_t percent);
    // The window is in front, or in the background, where the match is
    // silent, as WA's is. In front at first.
    void set_in_front(bool in_front);
    // The round's end has faded the screen this far, 16.16: the match is
    // heard at 1 - fade at most, at once, so it is silent once faded out.
    void set_fade(std::int32_t fade);
    // A recording plays fast: Space played it to its end (`skipped`), or it
    // plays to the frame M marked (`mark`, 0 for none). WA's sounds are silent
    // while it does, from the next frame on; a shot's loop started meanwhile
    // waits, and starts once the mark is past. Neither at first.
    void set_silence(bool skipped, std::uint32_t mark);

    // The next frames of the match (left, right, left, ...) added to those
    // `stereo` holds, each held to 16 bits as the mixer holds its own, for
    // the audio stream, on its thread.
    void mix_into(std::span<std::int16_t> stereo);

private:
    // WA's master volume: the smaller of the volume and 1 - the fade, and 0 in
    // the background.
    [[nodiscard]] std::int32_t master() const;
    // The master volume told to the director, and the music at its share of
    // it.
    void hear_master();
    // What a frame tells the director: the master volume, the stereo
    // separation, the music's share and the silence.
    [[nodiscard]] audio::AudioOptions options() const;

    mutable std::mutex mutex_;
    audio::ClassicBank bank_;
    LockedMixer mixer_;
    // Before the director, which plays the music's cues on it.
    audio::MusicPlayer music_;
    audio::classic::ClassicDirector director_;
    // Under the realtime rule, what the director heard of the steps taken
    // ahead.
    std::optional<audio::RollbackSounds> rollback_;
    std::int32_t volume_ = FULL_VOLUME;
    std::int32_t music_volume_ = MATCH_MUSIC_VOLUME;
    std::int32_t fade_ = 0;
    bool in_front_ = true;
    bool skipped_ = false;
    std::uint32_t mark_ = 0;
};

}  // namespace wh::sound
