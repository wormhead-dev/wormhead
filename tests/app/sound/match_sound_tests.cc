// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::MatchSound: a match's sounds from the game's files, heard once
// their step ends, at the match's volume, silent in the background and faded
// out with the round, heard from where the camera is, and stopped with the
// objects the instant replay's reload takes away, or by Space in the replay;
// silent while a recording plays fast, its shots' loops starting past the
// mark; and the match's music from DATA\Streams, its playlist drawn as WA's front
// end draws it, heard at its share of the match's volume, or started once
// the match is shown; the loading screen's ticks; all of it mixed on the
// stream's own thread, which never waits for a track being read.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/audio/director/listener.hh>
#include <wh/audio/mixer/levels.hh>
#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/volume.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using wh::assets::SpeechBankPlace;
using wh::audio::test::Folder;
using wh::ids::EffectSample;
using wh::math::Fixed;
using wh::sim::MatchState;
using wh::sim::MusicTrackLooped;
using wh::sim::MusicTurnStarted;
using wh::sim::SoundStarted;
using wh::sound::FULL_VOLUME;
using wh::sound::MatchSound;

namespace {

// The file's own rate, so a frame mixed is a frame of the file.
constexpr std::uint32_t RATE = 44100;
// The explosion's frames, all at one level: long enough to hear for a while.
constexpr std::size_t FRAMES = 4410;
constexpr std::int16_t LEVEL = 8000;
// More frames than the mix takes at a time, and fewer than the explosion's.
constexpr std::size_t MANY_FRAMES = 1500;

const SpeechBankPlace ENGLISH{.base = "Data\\user\\speech", .bank = "English"};

// The game's files with the first explosion's sound.
Folder explosion_folder() {
    Folder folder;
    const std::vector<std::int16_t> frames(FRAMES, LEVEL);
    folder.add(
        wh::assets::effect_path(EffectSample::EXPLOSION1).value(),
        wh::audio::test::wave({.channels = 1, .rate = RATE, .bits = 16, .data = wh::audio::test::samples16(frames)}));
    return folder;
}

std::shared_ptr<MatchSound> loaded(const Folder& folder) {
    auto sound = MatchSound::load(folder.source(), {}, ENGLISH, RATE);
    REQUIRE(sound.has_value());
    return *sound;
}

// A match past its first step, its manager at the root.
MatchState stepped() {
    MatchState match{};
    match.data.frame.frame = 1;
    match.objects.add_root(wh::sim::Manager{});
    return match;
}

// The step's end plays the explosion, told by the step.
void explode(MatchSound& sound, const MatchState& match,
             const SoundStarted& cue = {.sound = EffectSample::EXPLOSION1}) {
    sound.on_event(cue);
    sound.end_step(match);
}

// The next frame mixed onto silence: left, right.
std::array<std::int16_t, 2> next_frame(MatchSound& sound) {
    std::array<std::int16_t, 2> frame{};
    sound.mix_into(frame);
    return frame;
}

// The music's tracks, stereo, each all at one level and long enough to hear
// past the end of a stream that never plays; the short one ends soon.
constexpr std::size_t TRACK_FRAMES = 2000;
constexpr std::size_t SHORT_TRACK_FRAMES = 200;
constexpr std::int16_t TRACK_LEVEL = 4000;
constexpr std::int16_t SECOND_TRACK_LEVEL = 2000;
// How near the mixer's rounding comes to a level.
constexpr int LEVEL_SLACK = 2;
constexpr std::array<std::int32_t, 2> PLAYLIST{1, 2};

// The game's files with `track` of the match's music, `frames` at `level`.
void add_track(Folder& folder, std::int32_t track, std::size_t frames, std::int16_t level) {
    const std::vector<std::int16_t> values(2 * frames, level);
    folder.add(
        "DATA\\Streams\\" + std::string(wh::assets::match_track_file(track).value()),
        wh::audio::test::wave({.channels = 2, .rate = RATE, .bits = 16, .data = wh::audio::test::samples16(values)}));
}

Folder music_folder() {
    Folder folder;
    add_track(folder, 1, TRACK_FRAMES, TRACK_LEVEL);
    add_track(folder, 2, TRACK_FRAMES, SECOND_TRACK_LEVEL);
    return folder;
}

std::shared_ptr<MatchSound> with_music(const Folder& folder) {
    auto sound = MatchSound::load(folder.source(), {}, ENGLISH, RATE, PLAYLIST);
    REQUIRE(sound.has_value());
    return *sound;
}

// A track at `level` heard at `volume` (16.16) of the match's: the music's
// share of it, 75% unless set, through WA's millibels.
std::int16_t music_level(std::int16_t level, std::int32_t volume = Fixed::ONE_RAW,
                         std::int32_t music_volume = wh::sound::MATCH_MUSIC_VOLUME) {
    const std::int32_t share = volume * music_volume / FULL_VOLUME;
    const std::int32_t gain = wh::audio::linear_gain(wh::audio::classic::volume_millibels(share));
    return static_cast<std::int16_t>(level * gain / wh::audio::UNITY_GAIN);
}

bool near(std::int16_t heard, std::int16_t level) { return std::abs(heard - level) <= LEVEL_SLACK; }

}  // namespace

TEST_CASE("a sound the step starts is heard once the step ends, added to what plays", "[match sound]") {
    const Folder folder = explosion_folder();
    const auto sound = loaded(folder);
    const MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION1});
    CHECK(next_frame(*sound) == std::array<std::int16_t, 2>{});
    sound->end_step(match);
    const std::array<std::int16_t, 2> heard = next_frame(*sound);
    CHECK(heard[0] > 0);
    CHECK(heard[0] == heard[1]);

    // Onto the menu's frames, held to 16 bits; an odd value left at the end
    // of the frames asked for is left as it was.
    std::array<std::int16_t, 3> onto{100, std::numeric_limits<std::int16_t>::max(), 7};
    sound->mix_into(onto);
    CHECK(onto == std::array<std::int16_t, 3>{static_cast<std::int16_t>(100 + heard[0]),
                                              std::numeric_limits<std::int16_t>::max(), 7});

    // More frames than the mix takes at a time, every one of them heard.
    std::vector<std::int16_t> many(2 * MANY_FRAMES);
    sound->mix_into(many);
    CHECK(many.front() == heard[0]);
    CHECK(many.back() == heard[0]);

    // And half a frame past them: nothing is added to it.
    std::vector<std::int16_t> past(2 * MANY_FRAMES + 1, 7);
    sound->mix_into(past);
    CHECK(past[past.size() - 2] == 7 + heard[0]);
    CHECK(past.back() == 7);
}

TEST_CASE("a realtime rollback plays the one-shots only the steps taken again raised, once", "[match sound]") {
    const Folder folder = explosion_folder();
    const auto sound = loaded(folder);
    const MatchState match = stepped();
    sound->frame(match, {});
    // Without follow_rollbacks, the rollback calls touch nothing.
    sound->step_final(match, {});
    sound->rolled_back(match, {});

    sound->follow_rollbacks();
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION2});
    sound->end_step(match);
    // An empty rollback leaves the director as it was.
    sound->rolled_back(match, {});
    CHECK(next_frame(*sound) == std::array<std::int16_t, 2>{});

    // A step taken again queued a shot the guess never heard: it plays now.
    constexpr wh::sim::SoundQueued LATE{.sound = EffectSample::EXPLOSION1,
                                        .priority = 8,
                                        .pitch = Fixed::from_raw(0x10000),
                                        .volume = Fixed::from_raw(0x10000),
                                        .source = {}};
    const std::array<wh::sim::MatchEvent, 1> events{wh::sim::MatchEvent{LATE}};
    const wh::audio::SimView view(match);
    const std::array<wh::audio::AheadSounds, 1> ahead{wh::audio::AheadSounds{.events = events, .after = &view}};
    sound->rolled_back(match, ahead);
    CHECK(next_frame(*sound)[0] > 0);
    // Once the steps taken again are heard, the same rollback raises nothing
    // new; the sound already queued goes on.
    sound->rolled_back(match, ahead);
    CHECK(next_frame(*sound)[0] > 0);

    // A final step, and a reload that forgets what the rollback heard.
    sound->step_final(match, events);
    sound->reload();
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION2});
    sound->end_step(match);
    std::array<std::int16_t, 2> drained{};
    sound->mix_into(drained);
}

TEST_CASE("the match is heard at its volume, and silent at none or in the background", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto at = [&folder, &match](std::int32_t percent) {
        const auto sound = loaded(folder);
        sound->set_volume(percent);
        sound->frame(match, {});
        explode(*sound, match);
        return next_frame(*sound)[0];
    };
    const std::int16_t full = at(FULL_VOLUME);
    CHECK(at(FULL_VOLUME + 1) == full);
    CHECK(at(FULL_VOLUME / 2) > 0);
    CHECK(at(FULL_VOLUME / 2) < full);
    CHECK(at(0) == 0);
    CHECK(at(-1) == 0);

    // Heard at once, the sound playing on meanwhile.
    const auto sound = loaded(folder);
    sound->frame(match, {});
    explode(*sound, match);
    CHECK(next_frame(*sound)[0] == full);
    sound->set_in_front(false);
    CHECK(next_frame(*sound)[0] == 0);
    sound->frame(match, {});
    CHECK(next_frame(*sound)[0] == 0);
    sound->set_in_front(true);
    CHECK(next_frame(*sound)[0] == full);
    sound->set_volume(0);
    CHECK(next_frame(*sound)[0] == 0);
}

TEST_CASE("the match's volume is held to 0 to FULL_VOLUME, and kept", "[match sound]") {
    const Folder folder = explosion_folder();
    const auto sound = loaded(folder);
    CHECK(sound->volume() == FULL_VOLUME);
    sound->set_volume(FULL_VOLUME / 4);
    CHECK(sound->volume() == FULL_VOLUME / 4);
    sound->set_volume(FULL_VOLUME + 1);
    CHECK(sound->volume() == FULL_VOLUME);
    sound->set_volume(-1);
    CHECK(sound->volume() == 0);
}

TEST_CASE("the round's end fades the match out", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->frame(match, {});
    explode(*sound, match);
    const std::int16_t full = next_frame(*sound)[0];
    sound->set_fade(Fixed::ONE_RAW / 2);
    const std::int16_t half = next_frame(*sound)[0];
    CHECK(half > 0);
    CHECK(half < full);
    // Half the volume is quieter than half faded: the smaller one is heard.
    sound->set_volume(FULL_VOLUME / 4);
    CHECK(next_frame(*sound)[0] < half);
    sound->set_volume(FULL_VOLUME);
    sound->set_fade(Fixed::ONE_RAW);
    CHECK(next_frame(*sound)[0] == 0);
    sound->set_fade(Fixed::ONE_RAW + 1);
    CHECK(next_frame(*sound)[0] == 0);
    sound->set_fade(-1);
    CHECK(next_frame(*sound)[0] == full);
}

TEST_CASE("a sound from a point is heard from where the camera is", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->frame(match, {.camera = {.x = 0, .y = 0}, .view_width = 640});
    // Right of the camera, half a screen away.
    explode(*sound, match,
            {.sound = EffectSample::EXPLOSION1,
             .source = {.from = wh::sim::Heard::POINT, .x = Fixed::from_int(320), .y = Fixed::from_int(0)}});
    const std::array<std::int16_t, 2> heard = next_frame(*sound);
    CHECK(heard[1] > heard[0]);
}

TEST_CASE("the instant replay's reload stops the sounds of the match's objects", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->frame(match, {});
    explode(*sound, match, {.sound = EffectSample::EXPLOSION1, .slot = {.owner = match.objects.root(), .field = 1}});
    CHECK(next_frame(*sound)[0] > 0);
    sound->presentation(match);
    sound->reload();
    CHECK(next_frame(*sound)[0] == 0);
}

TEST_CASE("Space in the instant replay stops the sounds no object keeps", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto kept = loaded(folder);
    kept->frame(match, {});
    explode(*kept, match, {.sound = EffectSample::EXPLOSION1, .slot = {.owner = match.objects.root(), .field = 1}});
    const auto untracked = loaded(folder);
    untracked->frame(match, {});
    explode(*untracked, match);
    REQUIRE(next_frame(*kept)[0] > 0);
    REQUIRE(next_frame(*untracked)[0] > 0);
    kept->end_replay_slowdown();
    untracked->end_replay_slowdown();
    CHECK(next_frame(*kept)[0] > 0);
    CHECK(next_frame(*untracked)[0] == 0);
}

namespace {

// The frame M marked, which the recording plays fast to.
constexpr std::uint32_t MARK = 10;

// A shot's flight loop, kept in a field of the match's root, which a
// silence keeps for later.
SoundStarted flight_loop(const MatchState& match) {
    return {.sound = EffectSample::EXPLOSION1,
            .loop = true,
            .retry_while_silent = true,
            .slot = {.owner = match.objects.root(), .field = 1}};
}

}  // namespace

TEST_CASE("a recording played fast to the mark is silent until the mark, and a shot's loop starts past it",
          "[match sound]") {
    const Folder folder = explosion_folder();
    MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->set_silence(false, MARK);
    sound->frame(match, {});
    explode(*sound, match);
    explode(*sound, match, flight_loop(match));
    CHECK(next_frame(*sound)[0] == 0);

    // The step that reaches the mark was a fast one.
    match.data.frame.frame = MARK;
    sound->end_step(match);
    CHECK(next_frame(*sound)[0] == 0);

    // The next one is not: the loop starts, from where its object is.
    match.data.frame.frame = MARK + 1;
    sound->end_step(match);
    CHECK(next_frame(*sound)[0] > 0);
}

TEST_CASE("the silence is told with the next frame", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->frame(match, {});
    sound->set_silence(false, MARK);
    explode(*sound, match);
    CHECK(next_frame(*sound)[0] > 0);
}

TEST_CASE("a recording Space plays to its end is silent, a shot's loop too", "[match sound]") {
    constexpr std::uint32_t LATER = 1000;
    const Folder folder = explosion_folder();
    MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->set_silence(true, 0);
    sound->frame(match, {});
    explode(*sound, match);
    explode(*sound, match, flight_loop(match));
    match.data.frame.frame = LATER;
    sound->end_step(match);
    CHECK(next_frame(*sound)[0] == 0);

    // Kept for later: heard once the silence ends.
    sound->set_silence(false, 0);
    sound->frame(match, {});
    sound->end_step(match);
    CHECK(next_frame(*sound)[0] > 0);
}

TEST_CASE("the match's end stops its sounds", "[match sound]") {
    const Folder folder = explosion_folder();
    const MatchState match = stepped();
    const auto sound = loaded(folder);
    sound->frame(match, {});
    explode(*sound, match);
    CHECK(next_frame(*sound)[0] > 0);
    sound->end();
    CHECK(next_frame(*sound)[0] == 0);
}

TEST_CASE("speech WA's banks can't hold doesn't load", "[match sound]") {
    const Folder folder = explosion_folder();
    const std::vector<SpeechBankPlace> seven(wh::assets::MAX_SPEECH_TEAMS + 1, ENGLISH);
    const auto too_many = MatchSound::load(folder.source(), seven, ENGLISH, RATE);
    REQUIRE_FALSE(too_many.has_value());
    CHECK(too_many.error() == "more teams than WA's six");
    const std::vector<SpeechBankPlace> long_name{{.base = "Data\\user\\speech", .bank = std::string(65, 'x')}};
    const auto too_long = MatchSound::load(folder.source(), long_name, ENGLISH, RATE);
    REQUIRE_FALSE(too_long.has_value());
    CHECK(too_long.error() == "a speech bank's name is too long for WA");
}

TEST_CASE("the match's music plays its playlist's first track from DATA\\Streams, at 75% of the match's volume",
          "[match sound]") {
    const Folder folder = music_folder();
    const MatchState match = stepped();
    // At its share before the first frame too.
    const auto sound = with_music(folder);
    const std::array<std::int16_t, 2> heard = next_frame(*sound);
    CHECK(near(heard[0], music_level(TRACK_LEVEL)));
    CHECK(heard[0] == heard[1]);
    sound->frame(match, {});
    CHECK(next_frame(*sound) == heard);

    // No playlist, no music.
    const auto unplayed = loaded(folder);
    unplayed->frame(match, {});
    CHECK(next_frame(*unplayed)[0] == 0);
}

TEST_CASE("the match's music is heard at the share of the match's volume it is set to, at once and through the frames",
          "[match sound]") {
    const Folder folder = music_folder();
    const MatchState match = stepped();
    // Set before the first frame, and kept by the frames after it.
    const auto sound = with_music(folder);
    sound->set_music_volume(FULL_VOLUME);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW, FULL_VOLUME)));
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW, FULL_VOLUME)));

    // A share of the match's volume, which the music follows at the share
    // set between two frames too.
    sound->set_music_volume(FULL_VOLUME / 2);
    sound->set_volume(FULL_VOLUME / 2);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2, FULL_VOLUME / 2)));
    sound->set_in_front(false);
    sound->set_in_front(true);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2, FULL_VOLUME / 2)));
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2, FULL_VOLUME / 2)));

    // Held to silent and full.
    sound->set_music_volume(-1);
    CHECK(next_frame(*sound)[0] == 0);
    sound->frame(match, {});
    CHECK(next_frame(*sound)[0] == 0);
    sound->set_music_volume(FULL_VOLUME + 1);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2, FULL_VOLUME)));
}

TEST_CASE("a playlist is sixteen of the front end's picks, 1 to 11", "[match sound]") {
    std::size_t next = 0;
    const std::array<std::uint32_t, 4> draws{0, 10, 11, 21};
    const auto tracks = wh::sound::music_playlist([&next, &draws] { return draws.at(next++ % draws.size()); });
    REQUIRE(tracks.size() == 16);
    CHECK(std::ranges::equal(std::span(tracks).first(4), std::array{1, 11, 1, 11}));
}

TEST_CASE("the match's music follows its volume, the background and the round's end at once", "[match sound]") {
    const Folder folder = music_folder();
    const MatchState match = stepped();
    // A volume set before the first frame is the music's too.
    const auto sound = with_music(folder);
    sound->set_volume(FULL_VOLUME / 2);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2)));
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2)));
    sound->set_volume(FULL_VOLUME);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL)));

    sound->set_in_front(false);
    CHECK(next_frame(*sound)[0] == 0);
    sound->set_in_front(true);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL)));

    sound->set_fade(Fixed::ONE_RAW / 2);
    CHECK(near(next_frame(*sound)[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW / 2)));
    sound->set_fade(Fixed::ONE_RAW);
    CHECK(next_frame(*sound)[0] == 0);
}

TEST_CASE("a turn that starts after the track has ended plays the playlist's next one", "[match sound]") {
    Folder folder;
    add_track(folder, 1, SHORT_TRACK_FRAMES, TRACK_LEVEL);
    add_track(folder, 2, TRACK_FRAMES, SECOND_TRACK_LEVEL);
    const MatchState match = stepped();
    const auto sound = with_music(folder);
    sound->frame(match, {});

    // Not while the first one plays.
    sound->on_event(MusicTurnStarted{});
    sound->end_step(match);
    REQUIRE(near(next_frame(*sound)[0], music_level(TRACK_LEVEL)));
    std::vector<std::int16_t> past_its_end(2 * SHORT_TRACK_FRAMES);
    sound->mix_into(past_its_end);
    REQUIRE(next_frame(*sound)[0] == 0);

    // The next one opens at full level, as WA's streams do, until the next
    // frame sets the music's share.
    sound->on_event(MusicTurnStarted{});
    sound->end_step(match);
    CHECK(near(next_frame(*sound)[0], SECOND_TRACK_LEVEL));
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(SECOND_TRACK_LEVEL)));
}

TEST_CASE("sudden death's track plays over the playlist's at the music's share", "[match sound]") {
    const Folder folder = music_folder();
    const MatchState match = stepped();
    const auto sound = with_music(folder);
    sound->frame(match, {});
    sound->on_event(MusicTrackLooped{.track = 2});
    sound->end_step(match);
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(SECOND_TRACK_LEVEL)));
}

TEST_CASE("the match's end stops its music", "[match sound]") {
    const Folder folder = music_folder();
    const auto sound = with_music(folder);
    sound->frame(stepped(), {});
    REQUIRE(next_frame(*sound)[0] != 0);
    sound->end();
    CHECK(next_frame(*sound)[0] == 0);
}

TEST_CASE("a sound played at once is heard before the step ends", "[match sound]") {
    const Folder folder = explosion_folder();
    const auto sound = loaded(folder);
    sound->frame(stepped(), {});
    sound->play_one_shot({.effect = EffectSample::EXPLOSION1});
    CHECK(next_frame(*sound)[0] > 0);
}

TEST_CASE("the loading screen's tick is heard at once, before the match's first frame, at the match's volume",
          "[match sound]") {
    Folder folder;
    const std::vector<std::int16_t> frames(FRAMES, LEVEL);
    folder.add(
        wh::assets::effect_path(EffectSample::LOADING_TICK).value(),
        wh::audio::test::wave({.channels = 1, .rate = RATE, .bits = 16, .data = wh::audio::test::samples16(frames)}));
    const auto at = [&folder](std::int32_t percent) {
        const auto sound = loaded(folder);
        sound->set_volume(percent);
        sound->loading_tick(0);
        return next_frame(*sound)[0];
    };
    const std::int16_t full = at(FULL_VOLUME);
    CHECK(full > 0);
    CHECK(at(FULL_VOLUME / 2) > 0);
    CHECK(at(FULL_VOLUME / 2) < full);
    CHECK(at(0) == 0);

    // As loud as the same sound played at once, whatever the percent.
    const auto played = loaded(folder);
    played->play_one_shot({.effect = EffectSample::LOADING_TICK});
    CHECK(next_frame(*played)[0] == full);
    const auto late = loaded(folder);
    late->loading_tick(100);
    CHECK(next_frame(*late)[0] == full);
}

TEST_CASE("a match loaded without music plays its playlist once it is started, at the music's share", "[match sound]") {
    const Folder folder = music_folder();
    const auto sound = loaded(folder);
    sound->frame(stepped(), {});
    CHECK(next_frame(*sound)[0] == 0);

    sound->set_music_volume(FULL_VOLUME / 2);
    sound->start_music(PLAYLIST);
    const std::array<std::int16_t, 2> heard = next_frame(*sound);
    CHECK(near(heard[0], music_level(TRACK_LEVEL, Fixed::ONE_RAW, FULL_VOLUME / 2)));
    CHECK(heard[0] == heard[1]);
}

TEST_CASE("the match's frames are mixed while it reads its next track", "[match sound]") {
    // Long enough for a lock the mix would wait on to show, not to hang.
    constexpr std::chrono::seconds PATIENCE{5};

    Folder folder;
    add_track(folder, 1, SHORT_TRACK_FRAMES, TRACK_LEVEL);
    add_track(folder, 2, TRACK_FRAMES, SECOND_TRACK_LEVEL);
    const std::string second = "DATA\\Streams\\" + std::string(wh::assets::match_track_file(2).value());
    std::mutex lock;
    std::condition_variable told;
    bool reading = false;
    bool mixed = false;
    bool waited_out = false;
    // The second track's read holds until a mix has gone through.
    const wh::audio::FileSource files = folder.source();
    const wh::audio::FileSource held = [&](std::string_view path) {
        if (path == second) {
            std::unique_lock waiting(lock);
            reading = true;
            told.notify_all();
            waited_out = !told.wait_for(waiting, PATIENCE, [&mixed] { return mixed; });
        }

        return files(path);
    };

    const auto sound = MatchSound::load(held, {}, ENGLISH, RATE, PLAYLIST).value();
    const MatchState match = stepped();
    sound->frame(match, {});
    std::vector<std::int16_t> past_its_end(2 * SHORT_TRACK_FRAMES);
    sound->mix_into(past_its_end);
    std::jthread step([&sound, &match] {
        sound->on_event(MusicTurnStarted{});
        sound->end_step(match);
    });
    {
        std::unique_lock waiting(lock);
        REQUIRE(told.wait_for(waiting, PATIENCE, [&reading] { return reading; }));
    }

    const std::array<std::int16_t, 2> between = next_frame(*sound);
    {
        const std::scoped_lock done(lock);
        mixed = true;
    }

    told.notify_all();
    step.join();
    CHECK_FALSE(waited_out);
    CHECK(between == std::array<std::int16_t, 2>{});
    sound->frame(match, {});
    CHECK(near(next_frame(*sound)[0], music_level(SECOND_TRACK_LEVEL)));
}

TEST_CASE("the match's frames are mixed on the stream's thread while the match plays its sounds and music on its own",
          "[match sound]") {
    // Enough of each for the two threads' calls to meet many times, few
    // enough to stay quick; the stream's mixes are its own size.
    constexpr int STEPS = 100;
    constexpr int MIXES = 100;
    constexpr std::size_t MIX_FRAMES = 64;

    Folder folder = explosion_folder();
    add_track(folder, 1, SHORT_TRACK_FRAMES, TRACK_LEVEL);
    add_track(folder, 2, SHORT_TRACK_FRAMES, SECOND_TRACK_LEVEL);
    const auto sound = with_music(folder);
    const MatchState match = stepped();
    sound->frame(match, {});
    explode(*sound, match);
    std::atomic<int> mixes = 0;
    std::atomic<bool> played = false;
    bool heard = false;
    std::jthread stream([&sound, &mixes, &played, &heard] {
        std::array<std::int16_t, 2 * MIX_FRAMES> frames{};
        while (!played) {
            frames.fill(0);
            sound->mix_into(frames);
            heard = heard || std::ranges::any_of(frames, [](std::int16_t value) { return value != 0; });
            ++mixes;
        }
    });

    // Each step plays an explosion and a click, opens the next track once the
    // short one has ended, and moves the volume, until the stream has mixed
    // its share alongside.
    for (int step = 0; step < STEPS || mixes < MIXES; ++step) {
        sound->frame(match, {});
        sound->set_volume(step % 2 == 0 ? FULL_VOLUME / 2 : FULL_VOLUME);
        sound->play_one_shot({.effect = EffectSample::EXPLOSION1});
        sound->on_event(MusicTurnStarted{});
        explode(*sound, match);
    }

    played = true;
    stream.join();
    CHECK(heard);
}
