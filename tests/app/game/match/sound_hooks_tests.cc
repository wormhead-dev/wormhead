// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::tell_sound: what a match's engine tells the match's sound, after
// what its hooks tell the rest, and nothing once the match has ended. And
// wh::game::hear_keys and hear_panel: what the frame's keys and the weapon
// panel tell it.
#include <match/sound_hooks.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/sound_rate.hh>
#include <wh/sound/volume.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using wh::audio::test::Folder;
using wh::controls::ChatCue;
using wh::controls::ChatRefused;
using wh::controls::ChatSound;
using wh::controls::EndReplaySlowdown;
using wh::controls::LocalAction;
using wh::controls::PanelCue;
using wh::controls::ReplayAgain;
using wh::game::hear_keys;
using wh::game::hear_panel;
using wh::game::tell_sound;
using wh::ids::EffectSample;
using wh::match_engine::EngineOptions;
using wh::match_engine::TakenStep;
using wh::sim::MatchState;
using wh::sim::SoundStarted;
using wh::sound::MatchSound;
using Told = std::vector<std::string>;

namespace {

// A tenth of a second of each sound, all at one level.
constexpr std::size_t FRAMES = wh::sound::SOUND_RATE / 10;
constexpr std::int16_t LEVEL = 8000;
// The display ticks the underwater gurgle takes to be heard.
constexpr std::size_t TICKS = 10;

// The game's files with `effects`.
Folder files(std::initializer_list<EffectSample> effects) {
    Folder folder;
    const std::vector<std::int16_t> frames(FRAMES, LEVEL);
    for (const EffectSample effect : effects) {
        folder.add(wh::assets::effect_path(effect).value(),
                   wh::audio::test::wave({.channels = 1,
                                          .rate = wh::sound::SOUND_RATE,
                                          .bits = 16,
                                          .data = wh::audio::test::samples16(frames)}));
    }

    return folder;
}

std::shared_ptr<MatchSound> loaded(const Folder& folder) {
    const wh::assets::SpeechBankPlace no_speech{.base = "Data\\user\\speech", .bank = "English"};
    auto sound = MatchSound::load(folder.source(), {}, no_speech, wh::sound::SOUND_RATE);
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

// Whether the next frame mixed isn't silence.
bool heard(MatchSound& sound) {
    std::array<std::int16_t, 2> frame{};
    sound.mix_into(frame);
    return frame[0] != 0;
}

// Hooks that say they were told, for the sound's to follow.
EngineOptions telling(Told& told) {
    return {
        .after_step = [&told](const MatchState& /*state*/, const TakenStep& /*step*/) { told.emplace_back("step"); },
        .after_reload = [&told](const MatchState& /*state*/) { told.emplace_back("reload"); },
        .display_tick = [&told](const MatchState& /*state*/) { told.emplace_back("tick"); }};
}

}  // namespace

TEST_CASE("each step's end plays the step's sounds, after the engine's other hook", "[sound hooks]") {
    const Folder folder = files({EffectSample::EXPLOSION1});
    const auto sound = loaded(folder);
    MatchSound* told_sound = sound.get();
    Told told;
    EngineOptions options = telling(told);
    tell_sound(options, told_sound);

    const MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION1});
    CHECK_FALSE(heard(*sound));
    options.after_step(match, {});
    CHECK(told == Told{"step"});
    CHECK(heard(*sound));
}

TEST_CASE("the instant replay's reload stops the sounds of the objects it took away", "[sound hooks]") {
    const Folder folder = files({EffectSample::EXPLOSION1});
    const auto sound = loaded(folder);
    MatchSound* told_sound = sound.get();
    Told told;
    EngineOptions options = telling(told);
    tell_sound(options, told_sound);

    const MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(
        SoundStarted{.sound = EffectSample::EXPLOSION1, .slot = {.owner = match.objects.root(), .field = 1}});
    options.after_step(match, {});
    REQUIRE(heard(*sound));
    options.after_reload(match);
    CHECK(told == Told{"step", "reload"});
    CHECK_FALSE(heard(*sound));
}

TEST_CASE("a fast replay's display ticks play the ambience the match asks for", "[sound hooks]") {
    const Folder folder = files({EffectSample::UNDER_WATER_LOOP});
    const auto sound = loaded(folder);
    MatchSound* told_sound = sound.get();
    Told told;
    EngineOptions options = telling(told);
    tell_sound(options, told_sound);

    MatchState match = stepped();
    match.transient.drowning_worms = 1;
    sound->frame(match, {});
    for (std::size_t tick = 0; tick < TICKS; ++tick) {
        options.display_tick(match);
    }

    CHECK(told == Told(TICKS, "tick"));
    CHECK(heard(*sound));
}

TEST_CASE("hooks with none of their own tell the sound alone, and nothing once the match has ended", "[sound hooks]") {
    const Folder folder = files({EffectSample::EXPLOSION1, EffectSample::UNDER_WATER_LOOP});
    const auto sound = loaded(folder);
    MatchSound* told_sound = sound.get();
    EngineOptions options;
    tell_sound(options, told_sound);

    MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(
        SoundStarted{.sound = EffectSample::EXPLOSION1, .slot = {.owner = match.objects.root(), .field = 1}});
    options.after_step(match, {});
    REQUIRE(heard(*sound));
    options.after_reload(match);
    CHECK_FALSE(heard(*sound));

    told_sound = nullptr;
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION1});
    options.after_step(match, {});
    options.after_reload(match);
    match.transient.drowning_worms = 1;
    for (std::size_t tick = 0; tick < TICKS; ++tick) {
        options.display_tick(match);
    }

    CHECK_FALSE(heard(*sound));
}

TEST_CASE("Space in the instant replay stops the sounds no object keeps", "[sound hooks]") {
    const Folder folder = files({EffectSample::EXPLOSION1});
    const auto sound = loaded(folder);
    const MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(SoundStarted{.sound = EffectSample::EXPLOSION1});
    sound->end_step(match);

    // The frame's other keys stop nothing.
    hear_keys(std::array<LocalAction, 1>{ReplayAgain{}}, sound.get());
    REQUIRE(heard(*sound));
    hear_keys(std::array<LocalAction, 2>{ReplayAgain{}, EndReplaySlowdown{}}, sound.get());
    CHECK_FALSE(heard(*sound));
}

TEST_CASE("a sound an object keeps plays on through Space in the instant replay", "[sound hooks]") {
    const Folder folder = files({EffectSample::EXPLOSION1});
    const auto sound = loaded(folder);
    const MatchState match = stepped();
    sound->frame(match, {});
    sound->on_event(
        SoundStarted{.sound = EffectSample::EXPLOSION1, .slot = {.owner = match.objects.root(), .field = 1}});
    sound->end_step(match);

    const std::array<LocalAction, 1> space{EndReplaySlowdown{}};
    hear_keys(space, sound.get());
    CHECK(heard(*sound));
    // Once the match has ended there is no sound to tell.
    hear_keys(space, nullptr);
}

TEST_CASE("a weapon picked in the panel clicks at once", "[sound hooks]") {
    const Folder folder = files({EffectSample::CURSOR_SELECT});
    const auto sound = loaded(folder);
    sound->frame(stepped(), {});

    // No cue plays nothing, and a refusal something else.
    hear_panel(std::array<PanelCue, 2>{PanelCue::NONE, PanelCue::REFUSED}, sound.get());
    REQUIRE_FALSE(heard(*sound));
    hear_panel(std::array<PanelCue, 1>{PanelCue::TAKEN}, sound.get());
    CHECK(heard(*sound));
}

TEST_CASE("a refused pick in the panel beeps at once", "[sound hooks]") {
    const Folder folder = files({EffectSample::WARNING_BEEP});
    const auto sound = loaded(folder);
    sound->frame(stepped(), {});

    const std::array<PanelCue, 1> refused{PanelCue::REFUSED};
    hear_panel(std::array<PanelCue, 2>{PanelCue::NONE, PanelCue::TAKEN}, sound.get());
    REQUIRE_FALSE(heard(*sound));
    hear_panel(refused, sound.get());
    CHECK(heard(*sound));
    // Once the match has ended there is no sound to tell.
    hear_panel(refused, nullptr);
}

TEST_CASE("the chat line clicks as it takes a key, and as it loses a character", "[sound hooks]") {
    for (const auto& [cue, effect] :
         {std::pair{ChatCue::TYPED, EffectSample::KEY_CLICK}, std::pair{ChatCue::DELETED, EffectSample::KEY_ERASE}}) {
        // Each sound alone in the files: the other cue plays nothing.
        const Folder folder = files({effect});
        const auto sound = loaded(folder);
        sound->frame(stepped(), {});
        const ChatCue other = cue == ChatCue::TYPED ? ChatCue::DELETED : ChatCue::TYPED;
        hear_keys(std::array<LocalAction, 1>{ChatSound{.cue = other}}, sound.get());
        REQUIRE_FALSE(heard(*sound));
        hear_keys(std::array<LocalAction, 1>{ChatSound{.cue = cue}}, sound.get());
        CHECK(heard(*sound));
    }
}

TEST_CASE("the chat line's clicks play at full volume, whatever the match's volume", "[sound hooks]") {
    const auto level = [](std::int32_t volume) {
        const Folder folder = files({EffectSample::KEY_CLICK});
        const auto sound = loaded(folder);
        sound->set_volume(volume);
        sound->frame(stepped(), {});
        hear_keys(std::array<LocalAction, 1>{ChatSound{.cue = ChatCue::TYPED}}, sound.get());
        std::array<std::int16_t, 2> frame{};
        sound->mix_into(frame);
        return frame[0];
    };
    constexpr std::int32_t HALF_VOLUME = wh::sound::FULL_VOLUME / 2;
    CHECK(level(wh::sound::FULL_VOLUME) != 0);
    CHECK(level(HALF_VOLUME) == level(wh::sound::FULL_VOLUME));
}

TEST_CASE("the chat line refused beeps", "[sound hooks]") {
    const Folder folder = files({EffectSample::WARNING_BEEP});
    const auto sound = loaded(folder);
    sound->frame(stepped(), {});
    hear_keys(std::array<LocalAction, 1>{ChatSound{}}, sound.get());
    REQUIRE_FALSE(heard(*sound));
    hear_keys(std::array<LocalAction, 1>{ChatRefused{}}, sound.get());
    CHECK(heard(*sound));
}
