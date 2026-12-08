// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::ReplaySteps: a .WAgame's command stream cut into engine steps,
// and the engine playing them (wh::match_engine::Engine): past the stream's end, in
// the round's end, and held by a peer's end of the match.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/protocol/commands.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/manager.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace sim = wh::sim;
using wh::match_engine::Engine;
using wh::match_engine::FrameOutcome;
using wh::match_engine::ReplaySteps;
using wh::match_engine::StepAhead;
using wh::match_engine::TakenStep;
using wh::protocol::commands::Id;
using wh::protocol::wagame::RecordedCommand;

namespace {

RecordedCommand command(Id id) {
    RecordedCommand recorded;
    recorded.command.id = id;
    return recorded;
}

// A peer's end of the match (command 22): its kind, then its second word.
RecordedCommand end_of_match(std::int32_t kind, std::int32_t value) {
    RecordedCommand recorded = command(static_cast<Id>(22));
    recorded.command.payload.set_word(0, kind);
    recorded.command.payload.set_word(1, value);
    recorded.command.payload_size = 8;
    return recorded;
}

// A match the test sets up, at its start: a match to step.
sim::MatchState started_match() {
    wh::testing::SyntheticMatch set_up;
    return std::move(set_up.built->state);
}

// The engine's frames until it ends, at most `limit`: how many of each.
std::map<FrameOutcome, std::size_t> frames_to_the_end(Engine& engine, std::size_t limit) {
    std::map<FrameOutcome, std::size_t> outcomes;

    for (std::size_t frame = 0; frame < limit; ++frame) {
        const FrameOutcome done = engine.frame().outcome;
        ++outcomes[done];

        if (done == FrameOutcome::ENDED) {
            break;
        }
    }

    return outcomes;
}

}  // namespace

TEST_CASE("the stream is cut after each frame command", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), command(Id::START_CHECKSUM),
                                              command(Id::FRAME_END), command(Id::START_CHECKSUM)};
    ReplaySteps steps(stream);
    const auto match = std::make_unique<sim::MatchState>();
    const auto first = steps.next(*match);
    CHECK(first.value().size() == 1);
    CHECK(steps.read_to() == 1);
    const auto second = steps.next(*match);
    CHECK(second.value().size() == 2);
    CHECK(second.value().front().id == sim::MessageId{static_cast<std::int32_t>(Id::START_CHECKSUM)});
    CHECK(steps.taken() == 2);

    // The stream ends inside a step: that step is played, with no frame
    // command; then no more steps.
    const auto last = steps.next(*match);
    CHECK(last.value().size() == 1);
    CHECK(last.value().front().id == sim::MessageId{static_cast<std::int32_t>(Id::START_CHECKSUM)});
    CHECK_FALSE(steps.next(*match).has_value());
    CHECK_FALSE(steps.next(*match).has_value());
    CHECK(steps.taken() == 3);
}

TEST_CASE("past the stream's end the engine takes a minute of steps of its own at most", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END)};
    ReplaySteps steps(stream);
    const auto match = std::make_unique<sim::MatchState>();
    CHECK(steps.next(*match).has_value());
    CHECK_FALSE(steps.next(*match).has_value());

    for (std::size_t step = 0; step < ReplaySteps::MOST_STEPS_PAST_END; ++step) {
        CHECK(steps.step_past_end());
    }

    CHECK_FALSE(steps.step_past_end());
    CHECK(steps.taken() == 1 + ReplaySteps::MOST_STEPS_PAST_END);
}

TEST_CASE("in the round's end the engine's frames go on while no worm is in play", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END)};
    const auto match = std::make_unique<sim::MatchState>();
    // A recording made online: its own frames between turns go on.
    const ReplaySteps online(stream, true);
    CHECK(online.frames_in_round_end(*match));
    match->transient.active_teams.with_player = 1;
    CHECK_FALSE(online.frames_in_round_end(*match));

    // Played as recorded: the engine holds its frame.
    match->transient.active_teams.with_player = 0;
    const ReplaySteps recorded(stream);
    CHECK_FALSE(recorded.frames_in_round_end(*match));
}

TEST_CASE("a recording made online steps the frames between turns itself", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), command(Id::FRAME_END)};
    ReplaySteps steps(stream, true);
    const auto match = std::make_unique<sim::MatchState>();
    static_cast<void>(match->objects.add_root(sim::Manager{}));
    // No worm in play: the engine's own frame, the recording's wait.
    const auto own = steps.next(*match);
    REQUIRE(own.value().size() == 1);
    CHECK(own.value().front().id == sim::MessageId::FRAME);
    steps.took(1);

    // A worm in play: the recording's frames.
    match->transient.active_teams.with_player = 1;
    CHECK(steps.next(*match).has_value());
    steps.took(1);
    CHECK(steps.next(*match).has_value());
    steps.took(1);
    CHECK_FALSE(steps.next(*match).has_value());
    CHECK(steps.taken() == 3);
}

TEST_CASE("the engine plays a replay's steps, then a minute of its own past the stream's end", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), command(Id::FRAME_END)};
    std::size_t heard = 0;
    std::size_t own = 0;
    std::size_t taken = 0;
    Engine engine(started_match(), 0,
                  {.before_step = [&](const sim::MatchState& /*match*/,
                                      const StepAhead& ahead) { ++(ahead.recorded ? heard : own); },
                   .after_step = [&](const sim::MatchState& /*match*/, const TakenStep& /*step*/) { ++taken; }},
                  ReplaySteps(stream));
    CHECK(engine.replay_fade() == 0);

    const auto outcomes = frames_to_the_end(engine, 4000);
    CHECK(outcomes.at(FrameOutcome::STEPPED) == 2 + ReplaySteps::MOST_STEPS_PAST_END);
    CHECK(outcomes.at(FrameOutcome::ENDED) == 1);
    CHECK_FALSE(outcomes.contains(FrameOutcome::HELD));
    CHECK(heard == 2);
    CHECK(own == ReplaySteps::MOST_STEPS_PAST_END);
    CHECK(taken == heard + own);
    CHECK(std::get<ReplaySteps>(engine.source()).taken() == 2 + ReplaySteps::MOST_STEPS_PAST_END);
}

TEST_CASE("a peer's end of kind 0 steps the engine through the round's end, then it stops", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), end_of_match(0, 0)};
    std::map<std::string, std::size_t> marks;
    Engine engine(started_match(), 0, {.mark = [&](std::string_view call) { ++marks[std::string(call)]; }},
                  ReplaySteps(stream));

    // The fade begins in the frame that hears the end, the engine stepping
    // each frame of it, then it stops.
    const auto outcomes = frames_to_the_end(engine, 200);
    CHECK(outcomes.at(FrameOutcome::STEPPED) >= 52);
    CHECK(outcomes.at(FrameOutcome::ENDED) == 1);
    CHECK_FALSE(outcomes.contains(FrameOutcome::HELD));
    CHECK(marks.at("engine.heard") == 2);
    // The frame the fade ends in takes its step too, then the engine stops.
    CHECK(marks.at("sim.step") == outcomes.at(FrameOutcome::STEPPED) + 1);
    CHECK(marks.at("engine.round_end") == outcomes.at(FrameOutcome::STEPPED) + 1);
    CHECK(engine.round_end_fade() == 51 * 1310);

    // Stopped, the engine takes no more steps.
    const auto stopped_at = engine.match().data.frame.frame;
    marks.clear();
    CHECK(engine.frame().outcome == FrameOutcome::ENDED);
    CHECK(engine.frame().steps == 0);
    CHECK(engine.match().data.frame.frame == stopped_at);
    CHECK(marks.empty());
}

TEST_CASE("a peer's end of kind 1 holds the engine while the round's end fades", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), end_of_match(1, 0)};
    Engine engine(started_match(), 0, {}, ReplaySteps(stream));
    const auto outcomes = frames_to_the_end(engine, 100);
    CHECK(outcomes.at(FrameOutcome::STEPPED) == 2);
    CHECK(outcomes.at(FrameOutcome::HELD) == 50);
    CHECK(outcomes.at(FrameOutcome::ENDED) == 1);
}

TEST_CASE("the round seen over begins the round's end, and the manager hears its 117", "[replay-steps]") {
    const std::vector<RecordedCommand> stream{command(Id::FRAME_END), command(Id::FRAME_END)};
    std::vector<std::string> marks;
    Engine engine(started_match(), 0, {.mark = [&](std::string_view call) { marks.emplace_back(call); }},
                  ReplaySteps(stream));
    CHECK(engine.frame().outcome == FrameOutcome::STEPPED);
    CHECK(engine.round_end_fade() == 0);

    engine.match().objects.get<sim::Manager>(engine.match().objects.root()).turn.round_over = 1;
    marks.clear();
    CHECK(engine.frame().outcome == FrameOutcome::STEPPED);
    CHECK(marks == std::vector<std::string>{"engine.heard", "sim.step", "engine.round_end", "sim.begin_round_end"});
    CHECK(engine.round_end_fade() == 1310);
}
