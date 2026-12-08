// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::ReplaySteps -- a .WAgame's command stream as the engine's
// steps (a wh::match_engine::Engine's source): each the commands up to and
// including its frame command, for wh-sim's step; for a recording made online
// without its peers' streams, with the engine running the frames between turns
// (wh::match_engine::StepFeed).
#pragma once

#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

// What the engine does once the stream is played through: WA.exe plays on,
// to the round's end and past it (PLAY_ON); a gate's playback stops there
// (STOP), the stream's checks all made (wh::match_engine::play_back).
enum class StreamEnd : std::uint8_t {
    PLAY_ON,
    STOP,
};

class ReplaySteps {
public:
    explicit ReplaySteps(std::span<const protocol::wagame::RecordedCommand> commands, bool engine_frames = false,
                         StreamEnd end = StreamEnd::PLAY_ON)
        : feed_(commands, engine_frames)
        , engine_frames_(engine_frames)
        , end_(end) {}

    // The next step's commands for the match as it stands; nothing at the
    // stream's end. The last step may end without its frame command, as every
    // recording WA.exe makes ends, with command 22: the engine plays its
    // commands all the same, then takes a frame of its own.
    [[nodiscard]] std::optional<std::span<const sim::Command>> next(sim::MatchState& match);

    // sim::step took the first `count` of them: a played peer's report ends
    // a step early, and the rest are the engine's next step.
    void took(std::size_t count) { feed_.took(count); }

    // The last step's commands as the stream handed them: where each is in
    // the body, and whether a step had it before.
    [[nodiscard]] std::span<const FedCommand> fed() const { return fed_; }

    // Every recorded command was handed to a step.
    [[nodiscard]] bool played_through() const { return feed_.played_through(); }

    // The place of the next recorded command the stream hands over.
    [[nodiscard]] std::size_t read_to() const { return feed_.read_to(); }

    [[nodiscard]] StreamEnd stream_end() const { return end_; }

    // Past the stream's end the engine's queue is empty, and while the round's
    // end has not begun each engine frame takes a step of the engine's own,
    // with no commands (message FRAME unless a played recording is in phase 4).
    // Whether one more such step is taken: WA.exe goes on for as long as the
    // round does, wh-match-engine for at most `most_steps_past_end`, a minute
    // of play.
    [[nodiscard]] bool step_past_end();
    static constexpr std::size_t MOST_STEPS_PAST_END = 3000;

    // Whether an engine frame in the round's end takes a frame of its own. The
    // engine holds it once the end has begun, unless the queue brings one:
    // while no worm is in play, a recording whose frames the engine runs
    // queues a frame command each engine frame, the end begun or not.
    [[nodiscard]] bool frames_in_round_end(const sim::MatchState& match) const;

    // The steps given out, the recording's and those past its end.
    [[nodiscard]] std::size_t taken() const { return taken_; }

private:
    StepFeed feed_;
    bool engine_frames_ = false;
    StreamEnd end_ = StreamEnd::PLAY_ON;
    std::span<const FedCommand> fed_;
    std::size_t taken_ = 0;
    std::size_t past_end_ = 0;
    std::vector<sim::Command> step_;
};

}  // namespace wh::match_engine
