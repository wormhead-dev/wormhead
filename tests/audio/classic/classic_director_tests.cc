// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::ClassicDirector: a step's cues played after the step,
// the end-of-step queue, the silence gates and the hurried replay, the
// fields objects keep their sounds in, and the frame's upkeep.
#include <wh/audio/classic/classic_director.hh>

#include <support/fake_view.hh>
#include <support/recording_sink.hh>
#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <string>
#include <type_traits>
#include <vector>

using wh::audio::AudioOptions;
using wh::audio::Listener;
using wh::audio::classic::ClassicDirector;
using wh::audio::classic::volume_millibels;
using wh::audio::test::FakeView;
using wh::audio::test::RatedBank;
using wh::audio::test::RecordingSink;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using wh::sim::Heard;
using wh::sim::ObjectId;
using wh::sim::SoundSlot;
using wh::sim::SoundSource;
using Log = std::vector<std::string>;

namespace {

constexpr Fixed ONE = Fixed::from_raw(0x10000);
constexpr Fixed HALF = Fixed::from_raw(0x8000);
constexpr SoundSlot WORM_WALK{.owner = ObjectId{7}, .field = 3};

wh::sim::SoundQueued queued(EffectSample effect, SoundSource source = {}) {
    return {.sound = effect, .priority = 8, .pitch = ONE, .volume = ONE, .source = source};
}

wh::sim::SoundStarted started(EffectSample effect, SoundSlot slot, SoundSource source = {}) {
    return {.sound = effect,
            .loop = false,
            .full_volume = false,
            .retry_while_silent = false,
            .boing = false,
            .priority = 3,
            .volume = ONE,
            .source = source,
            .slot = slot};
}

wh::sim::SoundHeld held(Fixed volume, SoundSource source = {}) {
    return {.sound = EffectSample::JET_PACK_LOOP1,
            .loop = true,
            .priority = 5,
            .volume = volume,
            .source = source,
            .slot = WORM_WALK};
}

SoundSource at_object(std::uint32_t object, std::int32_t x = 0) {
    return {.from = Heard::OBJECT, .x = Fixed::from_raw(x), .y = Fixed{}, .object = ObjectId{object}};
}

SoundSource at_point(std::int32_t x) {
    return {.from = Heard::POINT, .x = Fixed::from_raw(x), .y = Fixed{}, .object = ObjectId{}};
}

// A director on a recording sink, its view with the worm (7) at the origin.
struct Rig {
    RatedBank bank;
    RecordingSink sink;
    ClassicDirector director{bank, sink};
    FakeView view;

    Rig() { view.objects[7] = wh::audio::classic::Point{}; }

    void step(const std::vector<wh::sim::MatchEvent>& events) {
        for (const auto& event : events) {
            director.on_event(event);
        }

        director.end_step(view);
        ++view.frame_counter;
    }

    void frame(const AudioOptions& options = {}) { director.frame(view, Listener{}, options); }
};

std::string start(std::uint32_t voice, int sample, std::int32_t volume, bool loop = false, std::uint32_t rate = 22050) {
    return std::format("start {} sample={} loop={} rate={} level={} pan=0", voice, sample, loop ? 1 : 0, rate,
                       volume_millibels(3 * volume / 4));
}

// The starts among logged operations (the pool's eight slots also steal).
Log starts(const Log& log) {
    Log found;

    for (const std::string& line : log) {
        if (line.starts_with("start")) {
            found.push_back(line);
        }
    }

    return found;
}

}  // namespace

TEST_CASE("events that are not cues are ignored", "[classic_director]") {
    Rig rig;
    rig.step({wh::sim::Flash{}, wh::sim::Earthquake{}});
    CHECK(rig.sink.log.empty());
    CHECK(rig.director.queued() == 0);
}

TEST_CASE("a step's cues wait for the step's end", "[classic_director]") {
    Rig rig;
    rig.director.on_event(queued(EffectSample::TIMER_TICK));
    rig.director.on_event(started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT));
    CHECK(rig.sink.log.empty());
    rig.director.end_step(rig.view);
    CHECK(rig.sink.take() == Log{start(1, 118, 0x10000), start(2, 93, 0x10000)});
    CHECK(rig.director.queued() == 0);
}

TEST_CASE("the queue plays its pitch on the screen and drops a 17th sound", "[classic_director]") {
    Rig rig;
    std::vector<wh::sim::MatchEvent> events;
    events.reserve(17);

    for (int index = 0; index < 17; ++index) {
        events.emplace_back(queued(EffectSample::TIMER_TICK));
    }

    wh::sim::SoundQueued pitched = queued(EffectSample::PAUSE_TICK);
    pitched.pitch = HALF;
    events.front() = pitched;

    for (const auto& event : events) {
        rig.director.on_event(event);
    }

    CHECK(rig.director.dropped() == 0);
    rig.director.end_step(rig.view);
    CHECK(rig.director.dropped() == 1);
    const Log log = starts(rig.sink.take());
    REQUIRE(log.size() == 16);
    CHECK(log[0] == start(1, 92, 0x10000, false, 11025));
}

TEST_CASE("an unknown line still takes a place in the queue and plays nothing", "[classic_director]") {
    Rig rig;
    std::vector<wh::sim::MatchEvent> events;
    events.reserve(17);
    events.emplace_back(wh::sim::SoundQueued{.sound = SpeechLine{.team = 2, .line = SpeechCategory::OW1},
                                             .priority = 8,
                                             .pitch = ONE,
                                             .volume = ONE,
                                             .source = {}});

    for (int index = 0; index < 16; ++index) {
        events.emplace_back(queued(EffectSample::TIMER_TICK));
    }

    rig.step(events);
    CHECK(starts(rig.sink.take()).size() == 15);
}

TEST_CASE("a team's line plays its bank's sample", "[classic_director]") {
    Rig rig;
    rig.step({wh::sim::SoundQueued{.sound = SpeechLine{.team = 1, .line = SpeechCategory::OW1},
                                   .priority = 8,
                                   .pitch = ONE,
                                   .volume = ONE,
                                   .source = {}}});
    CHECK(rig.sink.take() == Log{start(1, 238, 0x10000)});
}

TEST_CASE("a queued sound at an object follows it from where it is after the step", "[classic_director]") {
    Rig rig;
    rig.frame({.stereo = 0x10000});
    rig.view.objects[7] = wh::audio::classic::Point{.x = 0x1400000, .y = 0};
    rig.step({queued(EffectSample::SPLASH, at_object(7, -0x1400000))});
    CHECK(rig.sink.take() == Log{std::format("start 1 sample=57 loop=0 rate=22050 level={} pan={}",
                                             volume_millibels(0xC000), wh::audio::classic::pan_millibels(37450))});
    // It follows: the object moves to the camera.
    rig.view.objects[7] = wh::audio::classic::Point{};
    rig.frame({.stereo = 0x10000});
    CHECK(rig.sink.take() == Log{std::format("level 1 {}", volume_millibels(49151)), "pan 1 0"});
}

TEST_CASE("a queued sound at an object that has left plays where it was told", "[classic_director]") {
    Rig rig;
    rig.frame({.stereo = 0x10000});
    rig.step({queued(EffectSample::SPLASH, at_object(9, 0x1400000)), queued(EffectSample::SPLISH, at_point(0))});
    const Log log = rig.sink.take();
    REQUIRE(log.size() == 2);
    CHECK(log[0].ends_with(std::format("pan={}", wh::audio::classic::pan_millibels(37450))));
    CHECK(log[1].ends_with("pan=0"));
}

TEST_CASE("the silence gate holds the step's own frame for cues and the next for the queue", "[classic_director]") {
    Rig rig;
    rig.view.frame_counter = 10;
    rig.frame({.silent_until_frame = 10});
    // The step ran as frame 9: its cue is silent; the queue sees frame 10.
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT), queued(EffectSample::TIMER_TICK)});
    CHECK(rig.sink.take() == Log{start(1, 93, 0x10000)});
    rig.frame({.silent = true});
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT), queued(EffectSample::TIMER_TICK)});
    CHECK(rig.sink.log.empty());
}

TEST_CASE("a sound played now starts at once on the screen, unless the silence gate holds", "[classic_director]") {
    Rig rig;
    const wh::audio::classic::ScreenSound beep{.effect = EffectSample::WARNING_BEEP, .priority = 8, .volume = 0x8000};
    rig.director.play_now(rig.view, beep);
    CHECK(rig.sink.take() == Log{start(1, 120, 0x8000)});
    // A full-volume sound keeps its level while the master volume is down;
    // with the master volume at nothing, nothing plays.
    const wh::audio::classic::ScreenSound select{
        .effect = EffectSample::CURSOR_SELECT, .full_volume = true, .priority = 8};
    rig.frame({.master_volume = 0x4000});
    static_cast<void>(rig.sink.take());
    rig.director.play_now(rig.view, select);
    CHECK(rig.sink.take() == Log{start(2, 119, 0x10000)});
    rig.frame({.master_volume = 0});
    static_cast<void>(rig.sink.take());
    rig.director.play_now(rig.view, select);
    CHECK(starts(rig.sink.take()).empty());
    rig.view.frame_counter = 9;
    rig.frame({.silent_until_frame = 10});
    static_cast<void>(rig.sink.take());
    rig.director.play_now(rig.view, beep);
    CHECK(rig.sink.log.empty());
    rig.view.frame_counter = 10;
    rig.director.play_now(rig.view, beep);
    CHECK(starts(rig.sink.take()) == Log{start(3, 120, 0x8000)});
}

TEST_CASE("a one-shot plays at once whatever the silence gate; only a silent master volume stops it",
          "[classic_director]") {
    Rig rig;
    const wh::audio::classic::ScreenSound select{.effect = EffectSample::CURSOR_SELECT, .priority = 8};
    rig.view.frame_counter = 9;
    rig.frame({.silent_until_frame = 10});
    static_cast<void>(rig.sink.take());
    rig.director.play_one_shot(select);
    CHECK(rig.sink.take() == Log{start(1, 119, 0x10000)});
    rig.frame({.silent = true});
    static_cast<void>(rig.sink.take());
    rig.director.play_one_shot(select);
    CHECK(rig.sink.take() == Log{start(2, 119, 0x10000)});
    rig.frame({.master_volume = 0});
    static_cast<void>(rig.sink.take());
    rig.director.play_one_shot(select);
    CHECK(starts(rig.sink.take()).empty());
}

TEST_CASE("the loading screen's ticks rise in pitch and hold their slots against the first turn's line",
          "[classic_director]") {
    Rig rig;
    rig.bank.set_rate(121, 20000);
    rig.director.loading_tick(0, 0x8000);
    rig.director.loading_tick(50, 0x8000);
    rig.director.loading_tick(104, 0x8000);
    CHECK(rig.sink.take() == Log{start(1, 121, 0x8000, false, 20000), start(2, 121, 0x8000, false, 30000),
                                 start(3, 121, 0x8000, false, 40000)});

    for (int tick = 0; tick < 5; ++tick) {
        rig.director.loading_tick(76 + 4 * tick, 0x8000);
    }

    static_cast<void>(rig.sink.take());
    // Eight ticks still playing: the opening line (priority 3) finds no
    // slot; a sound of the queue (priority 8) takes the last tick's.
    rig.frame();
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT), queued(EffectSample::TIMER_TICK)});
    CHECK(starts(rig.sink.take()) == Log{start(9, 93, 0x10000)});
    // A tick that has finished gives its slot back at the next frame.
    rig.sink.finish(1);
    rig.frame();
    static_cast<void>(rig.sink.take());
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT)});
    CHECK(starts(rig.sink.take()) == Log{start(10, 118, 0x10000)});
}

TEST_CASE("a step's master volume re-levels the voices as the step begins", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT)});
    static_cast<void>(rig.sink.take());
    rig.director.master_volume(0x8000);
    CHECK(rig.sink.take() == Log{std::format("level 1 {}", volume_millibels(3 * 0x10000 / 4 / 2))});
    // The same volume again changes nothing; the next sound starts at it.
    rig.director.master_volume(0x8000);
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT)});
    CHECK(rig.sink.take() == Log{std::format("start 2 sample=118 loop=0 rate=22050 level={} pan=0",
                                             volume_millibels(3 * 0x10000 / 4 / 2))});
}

TEST_CASE("the match's end stops the voices still in their slots", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT), queued(EffectSample::TIMER_TICK)});
    static_cast<void>(rig.sink.take());
    rig.director.end();
    CHECK(rig.sink.take() == Log{"stop 1", "stop 2"});
}

TEST_CASE("a hurried replay empties the queue, silences kept sounds and lets go of untracked voices",
          "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT)});
    static_cast<void>(rig.sink.take());
    rig.view.hurried = true;
    rig.step({queued(EffectSample::TIMER_TICK), started(EffectSample::WALK_COMPRESS, WORM_WALK),
              started(EffectSample::CURSOR_SELECT, wh::sim::NO_SLOT)});
    // The untracked voice goes first; the one-shot plays; the kept sound is silenced.
    CHECK(rig.sink.take() == Log{"stop 1", start(2, 119, 0x10000)});
    CHECK(rig.director.slots() == 1);
    // A silenced slot has nothing to re-level or stop, and counts as finished.
    rig.step(
        {wh::sim::SoundLevelSet{.slot = WORM_WALK, .volume = HALF}, wh::sim::SoundSlotReleased{.slot = WORM_WALK}});
    CHECK(rig.director.slots() == 0);
    rig.step({});
    CHECK(rig.sink.log.empty());
}

TEST_CASE("Space in the instant replay lets go of the untracked voices; the kept ones play on", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT), started(EffectSample::WALK_COMPRESS, WORM_WALK)});
    static_cast<void>(rig.sink.take());
    rig.director.end_replay_slowdown();
    CHECK(rig.sink.take() == Log{"stop 1"});
    CHECK(rig.director.slots() == 1);
}

TEST_CASE("a kept sound on the screen holds a voice handle", "[classic_director]") {
    Rig rig;
    const SoundSlot nuke{.owner = ObjectId{7}, .field = 1};
    rig.step({started(EffectSample::NUKE_PART1, nuke)});
    CHECK(rig.sink.take() == Log{start(1, 4, 0x10000)});
    // A restart stops what the slot held.
    rig.step({started(EffectSample::NUKE_PART2, nuke), wh::sim::SoundLevelSet{.slot = nuke, .volume = HALF}});
    CHECK(rig.sink.take() == Log{"stop 1", start(2, 5, 0x10000), std::format("level 2 {}", volume_millibels(0x8000))});
    // Not finished: released only once it is.
    rig.step({wh::sim::SoundSlotReleased{.slot = nuke}});
    CHECK(rig.sink.log.empty());
    rig.sink.finish(2);
    rig.step({wh::sim::SoundSlotReleased{.slot = nuke}, wh::sim::SoundSlotReleased{.slot = nuke}});
    CHECK(rig.sink.take() == Log{"stop 2"});
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("a kept sound at a point or an object is a followed serial", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK, at_object(7))});
    CHECK(rig.sink.take() == Log{start(1, 47, 0x10000)});
    rig.step(
        {wh::sim::SoundLevelSet{.slot = WORM_WALK, .volume = HALF}, wh::sim::SoundSlotReleased{.slot = WORM_WALK}});
    CHECK(rig.sink.log.empty());  // a followed level waits for the frame
    rig.frame();
    CHECK(rig.sink.take() == Log{std::format("level 1 {}", volume_millibels(0x8000)), "pan 1 0"});
    rig.step({wh::sim::SoundStopped{.slot = WORM_WALK}, wh::sim::SoundStopped{.slot = WORM_WALK}});
    CHECK(rig.sink.take() == Log{"stop 1"});
    // A followed sound is free once the frame has reaped it.
    rig.step({started(EffectSample::WALK_EXPAND, WORM_WALK, at_point(0))});
    rig.sink.finish(2);
    rig.frame();
    rig.step({wh::sim::SoundSlotReleased{.slot = WORM_WALK}});
    CHECK(rig.sink.take() == Log{start(2, 48, 0x10000), "stop 2"});
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("a start that finds no voice keeps nothing, at an object or on the screen", "[classic_director]") {
    Rig rig;
    rig.bank.leave_out(47);
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK, at_object(7))});
    CHECK(rig.director.slots() == 0);
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK)});
    CHECK(rig.director.slots() == 0);
    CHECK(rig.sink.log.empty());
}

TEST_CASE("a held loop no voice took is started again by the next tick that asks for it", "[classic_director]") {
    Rig rig;
    std::vector<wh::sim::MatchEvent> loud;

    for (int voice = 0; voice < 8; ++voice) {
        wh::sim::SoundStarted cue = started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT);
        cue.priority = 12;
        loud.emplace_back(cue);
    }

    rig.step(loud);
    static_cast<void>(rig.sink.take());
    rig.step({held(HALF, at_point(0))});
    CHECK(starts(rig.sink.take()).empty());
    CHECK(rig.director.slots() == 0);
    rig.sink.finish(1);
    rig.frame();
    static_cast<void>(rig.sink.take());
    rig.step({held(HALF, at_point(0))});
    CHECK(starts(rig.sink.take()).size() == 1);
    CHECK(rig.director.slots() == 1);
}

TEST_CASE("a silenced loop kept for later is let go when no voice takes it as the silence ends", "[classic_director]") {
    Rig rig;
    rig.frame({.silent = true});
    wh::sim::SoundStarted flight = started(EffectSample::SUPER_SHEEP_WHOOSH, WORM_WALK, at_object(7));
    flight.loop = true;
    flight.retry_while_silent = true;
    rig.step({flight});
    CHECK(rig.director.slots() == 1);
    rig.frame({.stereo = 0x10000});
    std::vector<wh::sim::MatchEvent> loud;

    for (int voice = 0; voice < 8; ++voice) {
        wh::sim::SoundStarted cue = started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT);
        cue.priority = 12;
        loud.emplace_back(cue);
    }

    // The step's own sounds take every voice before the loop is tried again.
    rig.step(loud);
    CHECK(starts(rig.sink.take()).size() == 8);
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("a held loop starts, takes its volume and stops at 0", "[classic_director]") {
    Rig rig;
    rig.step({held(Fixed{}, at_object(7))});
    CHECK(rig.sink.log.empty());
    rig.step({held(ONE, at_object(7))});
    CHECK(rig.sink.take() == Log{start(1, 36, 0x10000, true)});
    rig.step({held(HALF, at_object(7))});
    rig.frame();
    CHECK(rig.sink.take() == Log{std::format("level 1 {}", volume_millibels(0x8000)), "pan 1 0"});
    rig.step({held(Fixed{}, at_object(7))});
    CHECK(rig.sink.take() == Log{"stop 1"});
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("a held loop on the screen is re-levelled at once", "[classic_director]") {
    Rig rig;
    rig.step({held(ONE), held(HALF)});
    CHECK(rig.sink.take() == Log{start(1, 36, 0x10000, true), std::format("level 1 {}", volume_millibels(0x8000))});
}

TEST_CASE("a silenced loop kept for later starts when the silence ends", "[classic_director]") {
    Rig rig;
    rig.frame({.silent = true});
    // Told far to the left, it starts from where its object is then.
    wh::sim::SoundStarted flight = started(EffectSample::SUPER_SHEEP_WHOOSH, WORM_WALK, at_object(7, -0x1400000));
    flight.loop = true;
    flight.retry_while_silent = true;
    rig.step({flight, wh::sim::SoundSlotReleased{.slot = WORM_WALK}});
    CHECK(rig.sink.log.empty());
    CHECK(rig.director.slots() == 1);  // the release leaves the mark
    rig.step({});
    CHECK(rig.sink.log.empty());
    rig.frame({.stereo = 0x10000});
    rig.step({});
    const Log log = rig.sink.take();
    REQUIRE(log.size() == 1);
    CHECK(log[0].starts_with("start 1 sample=77 loop=1 "));
    CHECK(log[0].ends_with(" pan=0"));
}

TEST_CASE("a start unless held leaves a held slot alone and fills an empty one", "[classic_director]") {
    Rig rig;
    wh::sim::SoundStarted gun = started(EffectSample::UZI_FIRE, WORM_WALK, at_object(7));
    gun.loop = true;
    gun.unless_held = true;
    rig.step({gun});
    CHECK(rig.sink.take() == Log{start(1, 78, 0x10000, true)});
    rig.step({gun});
    CHECK(rig.sink.log.empty());
    CHECK(rig.director.slots() == 1);
}

TEST_CASE("a slot leaves with its object, and its voice plays on", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK)});
    rig.view.objects.erase(7);
    rig.step({});
    CHECK(rig.director.slots() == 0);
    CHECK(rig.sink.take() == Log{start(1, 47, 0x10000)});
}

TEST_CASE("a one-shot at a point or an object is followed but kept by nobody", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WARNING_BEEP, wh::sim::NO_SLOT, at_point(0)),
              started(EffectSample::WARNING_BEEP, wh::sim::NO_SLOT, at_object(7))});
    CHECK(rig.sink.take() == Log{start(1, 120, 0x10000), start(2, 120, 0x10000)});
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("the frame applies the master volume and the rate scale and lets finished voices go", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT)});
    static_cast<void>(rig.sink.take());
    rig.frame({.master_volume = 0x8000, .rate_divisor = 2, .rate_multiplier = 1});
    CHECK(rig.sink.take() == Log{std::format("level 1 {}", volume_millibels(0x6000)), "rate 1 11025"});
    CHECK(rig.director.voices().master_volume() == 0x8000);
    rig.sink.finish(1);
    rig.frame({.master_volume = 0x8000, .rate_divisor = 0, .rate_multiplier = 9});
    CHECK(rig.sink.take() == Log{"stop 1"});
}

TEST_CASE("a reload stops every object's sounds; the home-run jingle plays on, still held", "[classic_director]") {
    Rig rig;
    rig.view.objects[1] = wh::audio::classic::Point{};
    const SoundSlot own{.owner = ObjectId{7}, .field = wh::sim::ENTITY_SOUND_FIELD};
    const SoundSlot rumble{.owner = ObjectId{1}, .field = 1};
    const SoundSlot home_run{.owner = ObjectId{1}, .field = wh::sim::HOME_RUN_FIELD};
    rig.step({started(EffectSample::FUSE, own, at_object(7)), started(EffectSample::WALK_COMPRESS, WORM_WALK),
              started(EffectSample::NUKE_PART1, rumble), started(EffectSample::BASEBALL_BAT_JINGLE, home_run)});
    static_cast<void>(rig.sink.take());
    rig.director.reload();
    // Slot by slot: object 1's rumble, then object 7's own sound and its walk.
    CHECK(rig.sink.take() == Log{"stop 3", "stop 1", "stop 2"});
    CHECK(rig.director.slots() == 1);
    // The jingle is let go once it has played.
    rig.step({wh::sim::SoundSlotReleased{.slot = home_run}});
    CHECK(rig.sink.log.empty());
    rig.sink.finish(4);
    rig.step({wh::sim::SoundSlotReleased{.slot = home_run}});
    CHECK(rig.sink.take() == Log{"stop 4"});
    CHECK(rig.director.slots() == 0);
}

TEST_CASE("a reload stops the ambient loops in the manager's field order, before the objects' sounds",
          "[classic_director]") {
    Rig rig;
    rig.view.ambient = {.drowning_worms = 1, .replaying = true, .board_long_hold = true};
    rig.director.presentation(rig.view);
    const SoundSlot own{.owner = ObjectId{7}, .field = wh::sim::ENTITY_SOUND_FIELD};
    rig.step({started(EffectSample::FUSE, own, at_object(7))});
    const Log started_first = rig.sink.take();
    REQUIRE(started_first.size() == 5);
    CHECK(Log(started_first.begin(), started_first.begin() + 4) ==
          Log{start(1, 32, 1638, true), start(2, 2, 655, true), start(3, 3, 655, true), start(4, 1, 0x10000, true)});
    CHECK(started_first[4].starts_with("start 5 "));
    rig.director.reload();
    // The morse, the water, the crowd's two halves, then the object's own
    // sound.
    CHECK(rig.sink.take() == Log{"stop 4", "stop 1", "stop 2", "stop 3", "stop 5"});
    // The new objects start their loops again: the water and the morse at
    // the levels the match kept, the crowd from nothing.
    rig.director.presentation(rig.view);
    const Log again = rig.sink.take();
    REQUIRE(again.size() == 4);
    CHECK(again[0].starts_with("start 6 sample=32 loop=1"));
    CHECK(again[1] == start(7, 2, 655, true));
    CHECK(again[2] == start(8, 3, 655, true));
    CHECK(again[3] == start(9, 1, 0x10000, true));
}

TEST_CASE("a director is never copied or moved: its followed sounds play through its own voices",
          "[classic_director]") {
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<ClassicDirector>);
    STATIC_CHECK_FALSE(std::is_move_constructible_v<ClassicDirector>);
}

TEST_CASE("objects numbered anew keep their slots and their followed sounds", "[classic_director]") {
    constexpr std::int32_t LEFT = -0x1400000;
    // As heard from where the object is now, from the start.
    Rig heard_there;
    heard_there.view.objects[7] = wh::audio::classic::Point{.x = LEFT, .y = 0};
    heard_there.step({started(EffectSample::WALK_COMPRESS, WORM_WALK, at_object(7, LEFT))});
    static_cast<void>(heard_there.sink.take());
    heard_there.frame();
    const Log there = heard_there.sink.take();
    REQUIRE(there.size() == 2);

    Rig rig;
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK, at_object(7))});
    static_cast<void>(rig.sink.take());
    // Object 7 is 9 now, where `left` is; another object took number 7.
    rig.view.objects[9] = wh::audio::classic::Point{.x = LEFT, .y = 0};
    rig.director.renumber({{ObjectId{7}, ObjectId{9}}});
    rig.frame();
    CHECK(rig.sink.take() == there);
    // Its slot is the new number's.
    rig.step({wh::sim::SoundStopped{.slot = WORM_WALK}});
    CHECK(rig.sink.log.empty());
    rig.step({wh::sim::SoundStopped{.slot = SoundSlot{.owner = ObjectId{9}, .field = WORM_WALK.field}}});
    CHECK(rig.sink.take() == Log{"stop 1"});
}

TEST_CASE("a silenced loop kept for later starts from its object's new number", "[classic_director]") {
    constexpr std::int32_t LEFT = -0x1400000;
    constexpr std::int32_t RIGHT = 0x1400000;
    const SoundSlot flight{.owner = ObjectId{7}, .field = 1};
    wh::sim::SoundStarted loop = started(EffectSample::FUSE, flight, at_object(7, LEFT));
    loop.loop = true;
    loop.retry_while_silent = true;
    // As heard when nothing is numbered anew.
    Rig plain;
    plain.view.objects[7] = wh::audio::classic::Point{.x = LEFT, .y = 0};
    plain.frame({.stereo = 0x10000});
    plain.step({loop});
    const Log heard = plain.sink.take();
    REQUIRE(heard.size() == 1);

    Rig rig;
    rig.view.objects[7] = wh::audio::classic::Point{.x = LEFT, .y = 0};
    rig.frame({.stereo = 0x10000, .silent_until_frame = 100});
    rig.step({loop});
    CHECK(rig.sink.log.empty());
    // The shot is 9 now, on the left; another object took number 7, on the right.
    rig.view.objects = {{9U, wh::audio::classic::Point{.x = LEFT, .y = 0}},
                        {7U, wh::audio::classic::Point{.x = RIGHT, .y = 0}}};
    rig.director.renumber({{ObjectId{7}, ObjectId{9}}});
    rig.frame({.stereo = 0x10000});
    rig.step({});
    CHECK(rig.sink.take() == heard);
    // It follows the shot to the middle.
    rig.view.objects[9] = wh::audio::classic::Point{};
    rig.frame({.stereo = 0x10000});
    const Log followed = rig.sink.take();
    REQUIRE(followed.size() == 2);
    CHECK(followed[1] == "pan 1 0");
}

TEST_CASE("an object with no new number lets its slots go", "[classic_director]") {
    Rig rig;
    rig.step({started(EffectSample::WALK_COMPRESS, WORM_WALK, at_object(7))});
    static_cast<void>(rig.sink.take());
    rig.director.renumber({});
    CHECK(rig.director.slots() == 0);
    rig.step({wh::sim::SoundStopped{.slot = WORM_WALK}});
    CHECK(rig.sink.log.empty());
}

TEST_CASE("slots of different objects are kept apart; a level for an empty slot changes nothing",
          "[classic_director]") {
    Rig rig;
    rig.view.objects[8] = wh::audio::classic::Point{};
    const SoundSlot other{.owner = ObjectId{8}, .field = 3};
    rig.step({wh::sim::SoundLevelSet{.slot = other, .volume = HALF}, started(EffectSample::WALK_COMPRESS, WORM_WALK),
              started(EffectSample::WALK_EXPAND, other), wh::sim::SoundStopped{.slot = WORM_WALK}});
    CHECK(rig.sink.take() == Log{start(1, 47, 0x10000), start(2, 48, 0x10000), "stop 1"});
    CHECK(rig.director.slots() == 1);
}

TEST_CASE("a bounce thud plays only while /boing is on", "[classic_director]") {
    Rig rig;
    wh::sim::SoundStarted thud = started(EffectSample::BANANA_IMPACT, WORM_WALK, at_object(7));
    thud.boing = true;
    rig.frame({.boing = false});
    rig.step({thud});
    CHECK(rig.sink.log.empty());
    CHECK(rig.director.slots() == 0);
    rig.frame({.boing = true});
    rig.step({thud});
    CHECK(rig.sink.take() == Log{start(1, 111, 0x10000)});
}

TEST_CASE("a line said from the cursor is heard where the cursor was as it was told", "[classic_director]") {
    Rig rig;
    rig.director.frame(rig.view, Listener{}, {.stereo = 0x10000});
    rig.step({started(EffectSample::WARNING_BEEP, wh::sim::NO_SLOT,
                      SoundSource{.from = Heard::CURSOR, .x = Fixed::from_raw(0x1400000), .y = Fixed{}})});
    CHECK(rig.sink.take() == Log{std::format("start 1 sample=120 loop=0 rate=22050 level={} pan={}",
                                             volume_millibels(0xC000), wh::audio::classic::pan_millibels(37450))});
}

TEST_CASE("the ambience starts its loops, re-levels them and stops them at nothing", "[classic_director]") {
    Rig rig;
    rig.view.ambient = {.drowning_worms = 1, .crowd_called = true, .board_long_hold = true};
    rig.director.presentation(rig.view);
    CHECK(rig.sink.take() ==
          Log{start(1, 32, 1638, true), start(2, 2, 655, true), start(3, 3, 655, true), start(4, 1, 0x10000, true)});
    rig.view.ambient = {};
    rig.director.presentation(rig.view);
    const Log levels = rig.sink.take();
    REQUIRE(levels.size() == 4);
    CHECK(levels[0].starts_with("level 1 "));
    CHECK(levels[3] == std::format("level 4 {}", volume_millibels(0x10000 - 6553)));

    for (int frame = 0; frame < 300; ++frame) {
        rig.director.presentation(rig.view);
    }

    // Each faded out and stopped; none started again.
    CHECK(starts(rig.sink.take()).empty());
    CHECK(rig.sink.live() == 0);
}

TEST_CASE("an ambient loop the silence stopped stays stopped until it ends", "[classic_director]") {
    for (const bool hurried : {false, true}) {
        Rig rig;
        rig.frame({.silent = !hurried});
        rig.view.hurried = hurried;
        rig.view.ambient.board_long_hold = true;
        rig.director.presentation(rig.view);
        rig.frame();
        rig.view.hurried = false;
        rig.director.presentation(rig.view);
        rig.view.ambient.board_long_hold = false;
        rig.director.presentation(rig.view);
        CHECK(rig.sink.log.empty());

        // Faded to nothing, the field is empty and the next long line starts it.
        for (int frame = 0; frame < 100; ++frame) {
            rig.director.presentation(rig.view);
        }

        rig.view.ambient.board_long_hold = true;
        rig.director.presentation(rig.view);
        CHECK(rig.sink.take() == Log{start(1, 1, 0x10000, true)});
    }
}

TEST_CASE("an ambient loop no voice took is tried again the next frame", "[classic_director]") {
    Rig rig;
    std::vector<wh::sim::MatchEvent> loud;

    for (int voice = 0; voice < 8; ++voice) {
        wh::sim::SoundStarted cue = started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT);
        cue.priority = 12;
        loud.emplace_back(cue);
    }

    rig.step(loud);
    static_cast<void>(rig.sink.take());
    rig.view.ambient.board_long_hold = true;
    rig.director.presentation(rig.view);
    rig.director.presentation(rig.view);
    CHECK(rig.sink.log.empty());
    rig.sink.finish(1);
    rig.frame();
    static_cast<void>(rig.sink.take());
    rig.director.presentation(rig.view);
    CHECK(rig.sink.take() == Log{start(9, 1, 0x10000, true)});
}

TEST_CASE("the music's cues reach the player in order, and its level follows the master volume", "[classic_director]") {
    wh::audio::test::Folder files;
    const std::string folder = "Streams";

    for (const char* name : {"ingame-01-generic.wav", "ingame-02-cavern.wav", "suddendeath1-loop.wav"}) {
        files.add(folder + "\\" + name,
                  wh::audio::test::wave({.channels = 1, .rate = 22050, .data = wh::audio::test::Bytes(2000, 0)}));
    }

    struct Music final : wh::audio::MusicSink {
        int plays = 0;
        bool sounding = false;
        std::vector<std::int32_t> levels;

        void play(const wh::audio::MusicStart&) override {
            ++plays;
            sounding = true;
        }

        void stop() override { sounding = false; }

        void set_music_level(std::int32_t level) override { levels.push_back(level); }

        [[nodiscard]] bool music_playing() const override { return sounding; }
    } sink;

    wh::audio::MusicPlayer player(files.source(), folder, sink);
    RatedBank bank;
    RecordingSink voices;
    ClassicDirector director(bank, voices, &player);
    FakeView view;
    player.start(std::vector<std::int32_t>{1, 2});
    sink.sounding = false;
    director.on_event(wh::sim::MusicTurnStarted{});
    CHECK(player.track() == 1);  // only at the step's end
    director.end_step(view);
    CHECK(player.track() == 2);
    director.on_event(wh::sim::MusicTrackLooped{.track = 13});
    director.end_step(view);
    CHECK(player.track() == 13);
    director.frame(view, Listener{}, {.master_volume = 0x8000, .music_percent = 50});
    CHECK(sink.levels == std::vector<std::int32_t>{-2000});
    // Without a player the cues are dropped.
    ClassicDirector silent(bank, voices);
    silent.on_event(wh::sim::MusicTurnStarted{});
    silent.on_event(wh::sim::MusicTrackLooped{.track = 13});
    silent.end_step(view);
    silent.frame(view, Listener{}, {});
    CHECK(sink.plays == 3);
}

TEST_CASE("the music's share a director starts with is heard before its first frame", "[classic_director]") {
    wh::audio::test::Folder files;
    const std::string folder = "Streams";
    files.add(folder + "\\ingame-01-generic.wav",
              wh::audio::test::wave({.channels = 1, .rate = 22050, .data = wh::audio::test::Bytes(2000, 0)}));

    struct Music final : wh::audio::MusicSink {
        std::vector<std::int32_t> levels;

        void play(const wh::audio::MusicStart&) override {}

        void stop() override {}

        void set_music_level(std::int32_t level) override { levels.push_back(level); }

        [[nodiscard]] bool music_playing() const override { return true; }
    };

    // Half of half the volume, as the frame's share would give it; and the
    // whole of it without a share to start with.
    const auto level_at = [&files, &folder](const wh::audio::AudioOptions& options) {
        Music sink;
        wh::audio::MusicPlayer player(files.source(), folder, sink);
        RatedBank bank;
        RecordingSink voices;
        ClassicDirector director(bank, voices, &player, options);
        player.start(std::vector<std::int32_t>{1});
        director.master_volume(0x8000);
        return sink.levels;
    };
    CHECK(level_at({.music_percent = 50}) == std::vector<std::int32_t>{volume_millibels(0x4000)});
    CHECK(level_at({}) == std::vector<std::int32_t>{volume_millibels(0x8000)});
}

TEST_CASE("a stop that keeps waiting passes over a silenced loop under sample 127", "[classic_director]") {
    const auto waiting = [](EffectSample sample, bool loop) {
        wh::sim::SoundStarted cue = started(sample, WORM_WALK, at_object(7));
        cue.loop = loop;
        cue.retry_while_silent = true;
        return cue;
    };
    const wh::sim::SoundStopped keep{.slot = WORM_WALK, .keep_waiting = true};

    struct Case {
        EffectSample sample;
        bool loop;
        bool kept;
    };

    for (const Case& test : {Case{EffectSample::MOLE_BOMB_DIGGING_LOOP, true, true},
                             Case{EffectSample::MOLE_BOMB_DIGGING_LOOP, false, false},
                             Case{static_cast<EffectSample>(127), true, false}}) {
        CAPTURE(std::to_underlying(test.sample), test.loop);
        Rig rig;
        rig.frame({.silent = true});
        rig.step({waiting(test.sample, test.loop), keep});
        CHECK(rig.director.slots() == (test.kept ? 1U : 0U));
    }

    // A team's line kept for later is not a sample: the stop takes it.
    Rig line;
    line.frame({.silent = true});
    wh::sim::SoundStarted spoken = waiting(EffectSample::MOLE_BOMB_DIGGING_LOOP, true);
    spoken.sound = SpeechLine{.team = 1, .line = SpeechCategory::OW1};
    line.step({spoken, keep});
    CHECK(line.director.slots() == 0);
    // A plain stop takes it, and a playing loop is stopped either way.
    Rig plain;
    plain.frame({.silent = true});
    plain.step({waiting(EffectSample::MOLE_BOMB_DIGGING_LOOP, true), wh::sim::SoundStopped{.slot = WORM_WALK}});
    CHECK(plain.director.slots() == 0);
    Rig playing;
    playing.step({waiting(EffectSample::MOLE_BOMB_DIGGING_LOOP, true)});
    static_cast<void>(playing.sink.take());
    playing.step({keep});
    CHECK(playing.sink.take() == Log{"stop 1"});
    CHECK(playing.director.slots() == 0);
}

TEST_CASE("a start unless another slot holds a sound waits on that slot", "[classic_director]") {
    constexpr SoundSlot WORM_VOICE{.owner = ObjectId{7}, .field = 4};
    wh::sim::SoundStarted line = started(EffectSample::FLAME_THROWER_ATTACK, WORM_VOICE, at_object(7));
    line.unless_held_in = WORM_WALK;
    wh::sim::SoundStarted flame = started(EffectSample::FLAME_THROWER_LOOP, WORM_WALK, at_object(7));
    flame.loop = true;
    flame.unless_held = true;
    Rig rig;
    rig.step({line, flame});
    CHECK(rig.sink.take() == Log{start(1, 22, 0x10000), start(2, 23, 0x10000, true)});
    rig.step({line, flame});
    CHECK(rig.sink.log.empty());
    CHECK(rig.director.slots() == 2);
}

TEST_CASE("a copied ClassicDirector keeps its queued cues and slots on its own sink", "[classic_director]") {
    RatedBank bank;
    RecordingSink one;
    RecordingSink two;
    ClassicDirector director(bank, one);
    FakeView view;
    director.on_event(started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT));
    director.end_step(view);
    static_cast<void>(one.take());
    ClassicDirector copy(director, bank, two, nullptr);
    CHECK(copy.slots() == director.slots());
    copy.on_event(started(EffectSample::WORM_SELECT, wh::sim::NO_SLOT));
    copy.end_step(view);
    CHECK(one.log.empty());
    CHECK_FALSE(two.take().empty());
}
