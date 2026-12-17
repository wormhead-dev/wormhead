// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::RollbackSounds: what a director heard of the steps a rollback
// took again, set right: the slots that hold another sound now stopped,
// their loops started again, and the one-shots only the steps taken again
// raised played once.
#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/director/rollback_sounds.hh>

#include <support/fake_view.hh>
#include <support/recording_sink.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

using wh::audio::AheadSounds;
using wh::audio::RollbackSounds;
using wh::audio::test::FakeView;
using wh::ids::EffectSample;
using wh::math::Fixed;
using wh::sim::Heard;
using wh::sim::MatchEvent;
using wh::sim::ObjectId;
using wh::sim::SoundSlot;
using wh::sim::SoundSource;
using Events = std::vector<MatchEvent>;

namespace {

constexpr Fixed ONE = Fixed::from_raw(0x10000);
constexpr Fixed HALF = Fixed::from_raw(0x8000);
constexpr std::uint32_t WORM = 7;
constexpr std::uint32_t SHELL = 9;
constexpr SoundSlot ACTION{.owner = ObjectId{WORM}, .field = 1};
constexpr SoundSlot VOICE{.owner = ObjectId{WORM}, .field = 2};
constexpr SoundSlot FLIGHT{.owner = ObjectId{SHELL}, .field = 1};

SoundSource at_object(std::uint32_t object, std::int32_t x = 0) {
    return {.from = Heard::OBJECT, .x = Fixed::from_int(x), .y = Fixed{}, .object = ObjectId{object}};
}

wh::sim::SoundStarted loop_in(SoundSlot slot, EffectSample effect, Fixed volume = ONE) {
    return {.sound = effect,
            .loop = true,
            .full_volume = false,
            .retry_while_silent = false,
            .boing = false,
            .priority = 5,
            .volume = volume,
            .source = at_object(slot.owner.value),
            .slot = slot};
}

wh::sim::SoundStarted once_in(SoundSlot slot, EffectSample effect) {
    wh::sim::SoundStarted start = loop_in(slot, effect);
    start.loop = false;
    return start;
}

wh::sim::SoundQueued queued(EffectSample effect, std::int32_t x = 0) {
    return {.sound = effect,
            .priority = 8,
            .pitch = ONE,
            .volume = ONE,
            .source = {.from = Heard::POINT, .x = Fixed::from_int(x), .y = Fixed{}, .object = ObjectId{}}};
}

wh::sim::SoundHeld held(SoundSlot slot, Fixed volume, std::int32_t x = 0) {
    return {.sound = EffectSample::JET_PACK_LOOP1,
            .loop = true,
            .priority = 5,
            .volume = volume,
            .source = at_object(slot.owner.value, x),
            .slot = slot};
}

// The match after a step: its frame, the worm, and the shell unless it is
// gone.
FakeView after(std::uint32_t frame, bool shell = true) {
    FakeView view;
    view.frame_counter = frame;
    view.objects[WORM] = wh::audio::classic::Point{};

    if (shell) {
        view.objects[SHELL] = wh::audio::classic::Point{};
    }

    return view;
}

// A step the director hears: its events, then its end.
void hear(RollbackSounds& sounds, const Events& events, const FakeView& view) {
    for (const MatchEvent& event : events) {
        sounds.on_event(event);
    }

    sounds.end_step(view);
}

// A step heard and final at once, as one taken with every part.
void hear_final(RollbackSounds& sounds, const Events& events, const FakeView& view) {
    hear(sounds, events, view);
    sounds.step_final(events, view);
}

// The cues after a rollback that leaves one step ahead.
Events rolled_back(RollbackSounds& sounds, const Events& events, const FakeView& view) {
    const std::vector<AheadSounds> ahead{{.events = events, .after = &view}};
    return sounds.rolled_back(ahead);
}

wh::sim::SoundStopped stopped(SoundSlot slot) { return {.slot = slot, .keep_waiting = false}; }

}  // namespace

TEST_CASE("a slot only a wrong guess filled is stopped after the rollback, once", "[rollback_sounds]") {
    RollbackSounds sounds;
    const FakeView view = after(2);
    hear(sounds, {loop_in(FLIGHT, EffectSample::FUSE)}, view);
    CHECK(rolled_back(sounds, {}, view) == Events{stopped(FLIGHT)});
    // The director heard the steps taken again.
    CHECK(rolled_back(sounds, {}, view).empty());
}

TEST_CASE("a loop only the steps taken again hold starts again, at its slot's last level", "[rollback_sounds]") {
    RollbackSounds sounds;
    const FakeView view = after(2);
    hear(sounds, {}, view);
    const Events cues =
        rolled_back(sounds, {loop_in(FLIGHT, EffectSample::FUSE), wh::sim::SoundLevelSet{FLIGHT, HALF}}, view);
    CHECK(cues == Events{loop_in(FLIGHT, EffectSample::FUSE, HALF)});
}

TEST_CASE("a loop the final steps started and a guess stopped starts again", "[rollback_sounds]") {
    RollbackSounds sounds;
    hear_final(sounds, {loop_in(FLIGHT, EffectSample::FUSE)}, after(1));
    hear(sounds, {stopped(FLIGHT)}, after(2));
    CHECK(rolled_back(sounds, {}, after(2)) == Events{loop_in(FLIGHT, EffectSample::FUSE)});
}

TEST_CASE("a slot holding the same sound keeps it: only a new level is set", "[rollback_sounds]") {
    RollbackSounds sounds;
    hear(sounds, {held(ACTION, ONE, 10)}, after(2));
    // Heard from the worm wherever the guess had it.
    CHECK(rolled_back(sounds, {held(ACTION, ONE, 14)}, after(2)).empty());
    CHECK(rolled_back(sounds, {held(ACTION, ONE), held(ACTION, HALF)}, after(2)) ==
          Events{wh::sim::SoundLevelSet{ACTION, HALF}});
    // A level for a slot that holds nothing leaves it empty.
    CHECK(rolled_back(sounds, {held(ACTION, Fixed{}), wh::sim::SoundLevelSet{ACTION, ONE}}, after(2)) ==
          Events{stopped(ACTION)});
}

TEST_CASE("a slot holding another sound is stopped, and its new sound starts when it loops or was not heard",
          "[rollback_sounds]") {
    RollbackSounds sounds;
    const wh::sim::SoundStarted torch = loop_in(ACTION, EffectSample::BLOW_TORCH);
    hear(sounds, {torch}, after(2));

    SECTION("another sound") {
        CHECK(rolled_back(sounds, {loop_in(ACTION, EffectSample::MINIGUN_FIRE)}, after(2)) ==
              Events{stopped(ACTION), loop_in(ACTION, EffectSample::MINIGUN_FIRE)});
    }

    SECTION("the same sound, once") {
        CHECK(rolled_back(sounds, {once_in(ACTION, EffectSample::BLOW_TORCH)}, after(2)) ==
              Events{stopped(ACTION), once_in(ACTION, EffectSample::BLOW_TORCH)});
    }

    SECTION("the same sound, heard from elsewhere") {
        wh::sim::SoundStarted on_screen = torch;
        on_screen.source = {};
        wh::sim::SoundStarted from_shell = torch;
        from_shell.source = at_object(SHELL);
        CHECK(rolled_back(sounds, {on_screen}, after(2)) == Events{stopped(ACTION), on_screen});
        CHECK(rolled_back(sounds, {from_shell}, after(2)) == Events{stopped(ACTION), from_shell});
    }
}

TEST_CASE("one-shots alike are of one sound, from the same kind of place, object and slot", "[rollback_sounds]") {
    RollbackSounds sounds;
    wh::sim::SoundQueued tick = queued(EffectSample::TIMER_TICK);
    const wh::sim::SoundStarted beep{.sound = EffectSample::WARNING_BEEP, .priority = 8, .source = at_object(WORM)};
    hear(sounds, {tick, beep, once_in(VOICE, EffectSample::WALK_COMPRESS)}, after(2));
    tick.source = {};
    wh::sim::SoundStarted shell_beep = beep;
    shell_beep.source = at_object(SHELL);
    CHECK(rolled_back(sounds, {tick, shell_beep, once_in(ACTION, EffectSample::WALK_COMPRESS)}, after(2)) ==
          Events{once_in(ACTION, EffectSample::WALK_COMPRESS), stopped(VOICE), tick, shell_beep});
}

TEST_CASE("one-shots heard of a guess are not played again; those only the steps taken again raised are, once",
          "[rollback_sounds]") {
    RollbackSounds sounds;
    const wh::sim::SoundStarted beep{.sound = EffectSample::WARNING_BEEP, .priority = 8, .source = at_object(WORM)};
    hear(sounds, {queued(EffectSample::EXPLOSION1), queued(EffectSample::TIMER_TICK, 30), beep}, after(2));
    hear(sounds, {wh::sim::MusicTrackLooped{12}}, after(3));
    const std::vector<FakeView> views{after(2), after(3)};
    const Events second_step{wh::sim::MusicTrackLooped{13}, wh::sim::MusicTurnStarted{}};
    // Where the guess heard them from, their pitch, level and priority are
    // passed over.
    wh::sim::SoundQueued quieter = queued(EffectSample::TIMER_TICK, 31);
    quieter.volume = HALF;
    const Events first_step{beep, quieter, queued(EffectSample::EXPLOSION1), queued(EffectSample::EXPLOSION1),
                            queued(EffectSample::EXPLOSION2)};
    const std::vector<AheadSounds> ahead{{.events = first_step, .after = &views[0]},
                                         {.events = second_step, .after = &views[1]}};
    CHECK(sounds.rolled_back(ahead) == Events{queued(EffectSample::EXPLOSION1), queued(EffectSample::EXPLOSION2),
                                              wh::sim::MusicTrackLooped{13}, wh::sim::MusicTurnStarted{}});
    CHECK(sounds.rolled_back(ahead).empty());
}

TEST_CASE("a slot's one-shot not heard plays only while its slot still holds it, the last of the slot's",
          "[rollback_sounds]") {
    SECTION("the slot still holds it") {
        RollbackSounds sounds;
        hear(sounds, {}, after(2));
        CHECK(rolled_back(sounds, {once_in(VOICE, EffectSample::WALK_COMPRESS), queued(EffectSample::TIMER_TICK)},
                          after(2)) ==
              Events{once_in(VOICE, EffectSample::WALK_COMPRESS), queued(EffectSample::TIMER_TICK)});
    }

    SECTION("a later one replaced it") {
        RollbackSounds sounds;
        hear(sounds, {}, after(2));
        CHECK(rolled_back(sounds,
                          {once_in(VOICE, EffectSample::WALK_COMPRESS), once_in(VOICE, EffectSample::WALK_EXPAND)},
                          after(2)) == Events{once_in(VOICE, EffectSample::WALK_EXPAND)});
    }

    SECTION("it was stopped") {
        RollbackSounds sounds;
        hear(sounds, {}, after(2));
        CHECK(rolled_back(sounds, {once_in(VOICE, EffectSample::WALK_COMPRESS), stopped(VOICE)}, after(2)).empty());
    }

    SECTION("it was heard, and a later guess replaced it") {
        RollbackSounds sounds;
        hear(sounds, {once_in(VOICE, EffectSample::WALK_COMPRESS)}, after(2));
        hear(sounds, {once_in(VOICE, EffectSample::WALK_EXPAND)}, after(3));
        const std::vector<FakeView> views{after(2), after(3)};
        const Events first_step{once_in(VOICE, EffectSample::WALK_COMPRESS)};
        const std::vector<AheadSounds> ahead{{.events = first_step, .after = &views[0]},
                                             {.events = {}, .after = &views[1]}};
        CHECK(sounds.rolled_back(ahead) == Events{stopped(VOICE)});
    }
}

TEST_CASE("a start its slot, or the slot it waits on, refuses leaves the slots as they were, and is not heard",
          "[rollback_sounds]") {
    RollbackSounds sounds;
    hear_final(sounds, {loop_in(ACTION, EffectSample::BLOW_TORCH)}, after(1));
    wh::sim::SoundStarted gun = loop_in(ACTION, EffectSample::MINIGUN_FIRE);
    gun.unless_held = true;
    hear(sounds, {gun}, after(2));
    wh::sim::SoundStarted line = once_in(VOICE, EffectSample::WALK_COMPRESS);
    line.unless_held_in = ACTION;
    wh::sim::SoundStarted beep = once_in(wh::sim::NO_SLOT, EffectSample::WARNING_BEEP);
    beep.unless_held_in = ACTION;
    CHECK(rolled_back(sounds, {gun, line, beep}, after(2)).empty());
    // With the torch stopped, each starts; the line and the beep were not
    // heard, refused as they were.
    const Events cues = rolled_back(sounds, {stopped(ACTION), line, beep, gun}, after(2));
    wh::sim::SoundStarted line_again = line;
    line_again.unless_held_in = wh::sim::NO_SLOT;
    wh::sim::SoundStarted gun_again = gun;
    gun_again.unless_held = false;
    CHECK(cues == Events{stopped(ACTION), gun_again, line_again, beep});
}

TEST_CASE("a slot whose object is gone after the steps taken again is stopped; one let go is held still",
          "[rollback_sounds]") {
    RollbackSounds sounds;
    hear(sounds, {loop_in(FLIGHT, EffectSample::FUSE), loop_in(ACTION, EffectSample::BLOW_TORCH)}, after(2));
    CHECK(rolled_back(sounds,
                      {loop_in(FLIGHT, EffectSample::FUSE), loop_in(ACTION, EffectSample::BLOW_TORCH),
                       wh::sim::SoundSlotReleased{ACTION}},
                      after(2, false)) == Events{stopped(FLIGHT)});
}

TEST_CASE("the one-shots heard of a final step and of the steps before it are let go", "[rollback_sounds]") {
    RollbackSounds sounds;
    hear(sounds, {queued(EffectSample::TIMER_TICK)}, after(2));
    hear(sounds, {queued(EffectSample::EXPLOSION1)}, after(3));
    sounds.step_final(Events{queued(EffectSample::TIMER_TICK)}, after(2));
    CHECK(rolled_back(sounds, {queued(EffectSample::EXPLOSION1), queued(EffectSample::TIMER_TICK)}, after(3)) ==
          Events{queued(EffectSample::TIMER_TICK)});
    sounds.step_final(Events{queued(EffectSample::EXPLOSION1), queued(EffectSample::TIMER_TICK)}, after(3));
    CHECK(sounds.rolled_back({}).empty());
}

TEST_CASE("a reload forgets what the slots held and the one-shots heard", "[rollback_sounds]") {
    RollbackSounds sounds;
    hear(sounds, {loop_in(ACTION, EffectSample::BLOW_TORCH), queued(EffectSample::TIMER_TICK)}, after(2));
    sounds.reload();
    CHECK(rolled_back(sounds, {queued(EffectSample::TIMER_TICK)}, after(2)) ==
          Events{queued(EffectSample::TIMER_TICK)});
}

TEST_CASE("events that are not cues are passed over", "[rollback_sounds]") {
    RollbackSounds sounds;
    hear(sounds, {wh::sim::Flash{}, wh::sim::Earthquake{}}, after(2));
    sounds.step_final(Events{wh::sim::Flash{}}, after(2));
    CHECK(rolled_back(sounds, {wh::sim::Earthquake{}}, after(3)).empty());
}

TEST_CASE("a director told the cues stops what only the guess held and starts what the steps taken again hold",
          "[rollback_sounds]") {
    wh::audio::test::RatedBank bank;
    wh::audio::test::RecordingSink sink;
    wh::audio::classic::ClassicDirector director{bank, sink};
    RollbackSounds sounds;
    const FakeView view = after(2);
    director.frame(view, wh::audio::Listener{}, wh::audio::AudioOptions{});
    const wh::sim::SoundStarted torch{.sound = EffectSample::BLOW_TORCH, .loop = true, .priority = 3, .slot = ACTION};
    director.on_event(torch);
    sounds.on_event(torch);
    director.end_step(view);
    sounds.end_step(view);
    REQUIRE(sink.take().size() == 1);
    const wh::sim::SoundStarted gun{.sound = EffectSample::MINIGUN_FIRE, .loop = true, .priority = 3, .slot = ACTION};

    for (const MatchEvent& cue : rolled_back(sounds, {gun}, view)) {
        director.on_event(cue);
    }

    director.end_step(view);
    const std::vector<std::string> log = sink.take();
    REQUIRE(log.size() == 2);
    CHECK(log[0] == "stop 1");
    CHECK(log[1].starts_with(std::format("start 2 sample={} ", std::to_underlying(EffectSample::MINIGUN_FIRE))));
    CHECK(director.slots() == 1);
}
