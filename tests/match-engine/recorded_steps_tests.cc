// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::RecordedSteps: a recording (.wasim) of a match the test
// plays itself, stepped at WA.exe's display ticks, the match taken over from
// the recording where it says, with the instant replay's fade and the fast
// replay's steps.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/instant_replay.hh>
#include <wh/match_engine/recorded_steps.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/own_recording.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace sim = wh::sim;
using wh::match_engine::Engine;
using wh::match_engine::EngineOptions;
using wh::match_engine::FrameOutcome;
using wh::match_engine::RecordedSteps;
using wh::match_engine::ReplayFade;
using wh::match_engine::ReplayHold;
using wh::match_engine::RoundEnd;
using wh::match_engine::StepAhead;
using wh::match_engine::TakenStep;
using wh::match_engine::WHOLE_FADE;

namespace {

// A match the test sets up and records: 60 steps.
constexpr std::size_t CASE_STEPS = 60;

sim::recording::Recording case_recording() {
    static const sim::recording::Recording RECORDED = [] {
        const wh::testing::SyntheticMatch set_up;
        return wh::testing::recorded_turns(set_up.built->state, set_up.built->settings, set_up.start_checksum,
                                           CASE_STEPS);
    }();
    return RECORDED;
}

// What the engine told its front end.
struct Told {
    std::size_t before = 0;
    std::size_t after = 0;
    std::size_t reloads = 0;      // after_reload
    std::size_t taken_over = 0;   // taking_over
    std::size_t reloading = 0;    // taking_over with an earlier frame
    std::size_t ticks = 0;        // display_tick
    std::size_t reloaded = 0;     // TakenStep::reloaded
    std::vector<std::size_t> indices;

    EngineOptions options() {
        return {.before_step =
                    [this](const sim::MatchState& /*match*/, const StepAhead& ahead) {
                        CHECK(ahead.recorded);
                        indices.push_back(ahead.index);
                        ++before;
                    },
                .after_step =
                    [this](const sim::MatchState& /*match*/, const TakenStep& step) {
                        CHECK(step.index == indices.back());
                        reloaded += step.reloaded ? 1 : 0;
                        ++after;
                    },
                .after_reload = [this](const sim::MatchState& /*match*/) { ++reloads; },
                .taking_over =
                    [this](const sim::MatchState& /*before*/, const sim::MatchState& /*after*/, bool reload) {
                        ++taken_over;
                        reloading += reload ? 1 : 0;
                    },
                .display_tick = [this](const sim::MatchState& /*match*/) { ++ticks; }};
    }
};

}  // namespace

TEST_CASE("a recording plays its steps to the state WA.exe had after the last", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    // The first step taken over from the start it already has: no reload.
    recording.steps.at(0).before = recording.initial;
    Told told;
    EngineOptions options = told.options();
    std::map<std::string, std::size_t> marks;
    options.mark = [&](std::string_view call) { ++marks[std::string(call)]; };
    Engine engine(sim::recording::starting_state(recording).value(), 0, std::move(options), RecordedSteps(recording));
    CHECK(engine.replay_fade() == 0);

    std::size_t stepped = 0;
    std::size_t frames = 0;
    for (; frames < 1000; ++frames) {
        const FrameOutcome done = engine.frame().outcome;
        if (done == FrameOutcome::ENDED) {
            break;
        }

        stepped += done == FrameOutcome::STEPPED ? 1 : 0;
    }

    const auto& recorded = recording.steps;
    const auto& steps = std::get<RecordedSteps>(engine.source());
    REQUIRE(stepped == recorded.size());
    CHECK(steps.taken() == recorded.size());
    CHECK(steps.taken_over() == 1);
    CHECK_FALSE(steps.failed());
    CHECK(&steps.recording() == &recording);
    CHECK(engine.replay_armed_frame() == 0);
    CHECK(engine.frame_count_offset() == steps.frame_count_offset());
    CHECK(told.before == recorded.size());
    CHECK(told.after == recorded.size());
    CHECK(told.taken_over == 1);
    CHECK(told.reloading == 0);
    CHECK(told.reloads == 0);
    CHECK(told.reloaded == 0);
    CHECK(marks.at("recorded.frame") == frames + 1);
    CHECK(marks.at("engine.round_end") == frames);
    CHECK(sim::recording::digest(sim::write_state(engine.match()).hashed) == recorded.back().hashed);
    CHECK(sim::recording::digest(sim::write_state(engine.match()).unhashed) == recorded.back().unhashed);
}

TEST_CASE("a peer's quit in a recording fades the engine to its end", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    recording.steps.at(1).commands.push_back({.id = sim::MessageId::MATCH_END, .payload = {1, 0}, .size = 8});
    Engine engine(sim::recording::starting_state(recording).value(), 0, {}, RecordedSteps(recording));
    FrameOutcome done = FrameOutcome::STEPPED;
    for (std::size_t frame = 0; frame < 1000 && done != FrameOutcome::ENDED; ++frame) {
        done = engine.frame().outcome;
    }

    const auto& steps = std::get<RecordedSteps>(engine.source());
    CHECK(done == FrameOutcome::ENDED);
    CHECK(steps.taken() < recording.steps.size());
    CHECK_FALSE(steps.failed());
    CHECK(engine.round_end_fade() == 51 * 1310);

    // Stopped, the engine takes no more steps.
    const std::size_t taken = steps.taken();
    CHECK(engine.frame().outcome == FrameOutcome::ENDED);
    CHECK(steps.taken() == taken);
}

TEST_CASE("a reload waits for the screen to fade to black, then the first holds while it fades in",
          "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    recording.steps.resize(26);

    for (sim::recording::Step& step : recording.steps) {
        step.input.display_ticks = 1;
    }

    // WA.exe holds the first replay while it fades in: 17 display ticks.
    recording.steps.at(2).input.display_ticks = 17;
    recording.steps.at(1).before = recording.initial;
    recording.steps.at(21).before = recording.initial;
    sim::MatchState match = sim::recording::starting_state(recording).value();
    RoundEnd round_end;
    Told told;
    const EngineOptions options = told.options();
    RecordedSteps steps(recording);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.replay_fade() == 0);
    const auto asked_at = static_cast<std::int32_t>(match.data.frame.frame);
    CHECK(steps.replay_armed_frame() == 0);

    // Each display tick fades it out by 3932: 16 frames held, whole in the
    // 17th, which reloads.
    for (int tick = 0; tick < 16; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    }

    CHECK(steps.taken() == 1);
    CHECK(steps.replay_fade() == 16 * 3932);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken() == 2);
    CHECK(told.taken_over == 1);
    CHECK(told.reloading == 1);
    CHECK(told.reloads == 1);
    CHECK(told.reloaded == 1);

    // The replay's clock counts down to the frame it was asked for at.
    CHECK(steps.replay_armed_frame() == asked_at);
    CHECK(steps.replay_fade() == WHOLE_FADE);

    // It fades in by 3932 a display tick, the recording holding its steps
    // meanwhile: lit again in 17.
    for (int tick = 0; tick < 16; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    }

    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.replay_fade() == 0);

    // The frame count left out the 16 display ticks each way the fade held.
    CHECK(steps.frame_count_offset() == -32);

    // Taken over in a replay already playing (R again): faded out the same
    // way, then in with no hold.
    while (steps.taken() < 21) {
        REQUIRE(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    }

    match.transient.sync.replaying = 1;

    for (int tick = 0; tick < 16; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    }

    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken_over() == 2);
    CHECK(told.reloads == 2);
    CHECK(steps.replay_fade() == WHOLE_FADE);

    // Played again, it keeps the first's.
    CHECK(steps.replay_armed_frame() == asked_at);
    CHECK(steps.frame_count_offset() == -48);

    for (int tick = 0; tick < 4; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    }

    CHECK(steps.taken() == 26);
    CHECK(steps.replay_fade() > 0);
    CHECK(steps.replay_fade() < WHOLE_FADE);
    CHECK(told.ticks == 0);
}

TEST_CASE("a replay played fast takes up to 51 steps an engine frame", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    for (sim::recording::Step& step : recording.steps) {
        step.input.skip_key = true;
        step.input.queue_drained = false;
        step.input.display_ticks = 1;
    }

    // With the front end told of the engine's display ticks, and without.
    for (const bool told_of_ticks : {true, false}) {
        sim::MatchState match = sim::recording::starting_state(recording).value();
        RoundEnd round_end;
        Told told;
        const EngineOptions options = told_of_ticks ? told.options() : EngineOptions{};
        RecordedSteps steps(recording);
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
        CHECK(steps.taken() == 1);
        match.transient.sync.replaying = 1;
        match.transient.sync.replay_slowdown_over = 1;
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
        CHECK(steps.taken() == 52);

        // Each of the 50 more after a display tick of its own, which the
        // frame count counts.
        CHECK(steps.frame_count_offset() == 50);
        CHECK(told.ticks == (told_of_ticks ? 50U : 0U));
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);

        // The recording's last step ends the frame.
        CHECK(steps.taken() == recording.steps.size());
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::ENDED);
    }
}

TEST_CASE("a fast replay stops before a reload; a reload with the screen black waits for nothing", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    for (sim::recording::Step& step : recording.steps) {
        step.input.skip_key = true;
        step.input.queue_drained = false;
        step.input.display_ticks = 1;
    }

    recording.steps.at(5).before = recording.initial;
    recording.steps.at(6).before = recording.initial;
    sim::MatchState match = sim::recording::starting_state(recording).value();
    RoundEnd round_end;
    const EngineOptions options{};
    RecordedSteps steps(recording);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    match.transient.sync.replaying = 1;
    match.transient.sync.replay_slowdown_over = 1;
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken() == 5);

    // The replay played again (R): the screen fades out over 17 display
    // ticks, and the reload keeps it black.
    for (int tick = 0; tick < 16; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    }

    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken() == 6);
    CHECK(steps.replay_fade() == WHOLE_FADE);

    // The next reload finds the screen black already: no frame held.
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken() == 7);
    CHECK(steps.taken_over() == 2);
}

TEST_CASE("a step after several display ticks waits for them; a takeover replaces the match", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    recording.steps.resize(3);
    // Three display ticks before the first step: two frames without one.
    recording.steps.at(0).input.display_ticks = 3;
    // The second taken over from the state before the first; the third's
    // state does not read.
    recording.steps.at(1).before = recording.initial;
    recording.steps.at(2).before = sim::recording::Snapshot{};
    sim::MatchState match = sim::recording::starting_state(recording).value();
    RoundEnd round_end;
    const EngineOptions options{};
    RecordedSteps steps(recording);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    const auto after_first = match.data.frame.frame;

    // The reload waits for the screen to fade out.
    for (int tick = 0; tick < 16; ++tick) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::HELD);
    }

    CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    CHECK(steps.taken_over() == 1);

    // Taken over from before the first step, the second is the first again.
    CHECK(match.data.frame.frame == after_first);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::ENDED);
    CHECK(steps.failed());
    CHECK(steps.taken() == 2);
    CHECK(steps.frame(match, round_end, options) == FrameOutcome::ENDED);
}

TEST_CASE("a step's display ticks of 0 or below take it at once", "[recorded-steps]") {
    sim::recording::Recording recording = case_recording();
    recording.steps.resize(3);
    recording.steps.at(0).input.display_ticks = 0;
    recording.steps.at(1).input.display_ticks = std::numeric_limits<std::int32_t>::min();
    recording.steps.at(2).input.display_ticks = -1;
    sim::MatchState match = sim::recording::starting_state(recording).value();
    RoundEnd round_end;
    const EngineOptions options{};
    RecordedSteps steps(recording);

    for (std::size_t step = 0; step < recording.steps.size(); ++step) {
        CHECK(steps.frame(match, round_end, options) == FrameOutcome::STEPPED);
    }

    CHECK(steps.taken() == 3);
}

TEST_CASE("the replay's fade holds the engine until the screen is black, or clear", "[recorded-steps]") {
    CHECK(std::to_underlying(ReplayHold::TO_BLACK) == -1);
    CHECK(std::to_underlying(ReplayHold::NONE) == 0);
    CHECK(std::to_underlying(ReplayHold::FROM_BLACK) == 1);

    // To black: 17 ticks of 3932, the last cut at a whole 1.0.
    ReplayFade fade{.amount = 0, .hold = ReplayHold::TO_BLACK};
    for (int tick = 1; tick < 17; ++tick) {
        CHECK(fade.tick());
        CHECK(fade.amount == tick * 3932);
    }

    CHECK_FALSE(fade.tick());
    CHECK(fade == ReplayFade{.amount = WHOLE_FADE, .hold = ReplayHold::NONE});

    // From black: back to clear, the last cut at 0.
    fade.hold = ReplayHold::FROM_BLACK;
    for (int tick = 1; tick < 17; ++tick) {
        CHECK(fade.tick());
        CHECK(fade.amount == WHOLE_FADE - tick * 3932);
    }

    CHECK_FALSE(fade.tick());
    CHECK(fade == ReplayFade{});

    // With no hold the screen clears and stays clear.
    fade.amount = 3000;
    CHECK_FALSE(fade.tick());
    CHECK(fade.amount == 0);
    CHECK_FALSE(fade.tick());
    CHECK(fade.amount == 0);
}
