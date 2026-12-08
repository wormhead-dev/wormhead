// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::StepFeed -- a .WAgame's command stream cut into the
// engine's steps the way WA.exe plays it: each step the commands up to and
// including a frame command. A recording made online without its peers'
// streams holds only the turns' frames, and WA.exe runs the others itself:
// while a team with a player has a worm in play each step pumps one recorded
// frame; otherwise the engine pumps only its own commands, has the manager
// produce its input (sim::produce_input) and adds a frame command of its own.
// The frame commands the last step's commands 0 queued (sim::EngineFrames)
// come first, after what that step left.
#pragma once

#include <wh/protocol/wagame.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

// A command a step is handed.
struct FedCommand {
    // Where it is in the body; a command the engine made carries the next
    // recorded one's.
    std::size_t offset = 0;
    protocol::commands::Command command;
    // A step handed it before: a played peer's report ended that step
    // before it (sim::step), and the engine takes it in this one.
    bool again = false;
};

// The recorded command as wh-sim's step takes it: the id, the payload as
// dwords and its byte count.
[[nodiscard]] sim::Command step_command(const protocol::commands::Command& command);

struct FedStep {
    std::span<const FedCommand> commands;
    // False for the commands after the stream's last frame command, as every
    // recording WA.exe makes ends, with command 22: the engine plays them all
    // the same, then takes a frame of its own. With the engine running the
    // frames between turns, every step is played whole.
    bool framed = true;
};

class StepFeed {
public:
    // `engine_frames`: WA.exe runs the frames between turns itself
    // (protocol::wagame::engine_runs_frames).
    StepFeed(std::span<const protocol::wagame::RecordedCommand> recorded, bool engine_frames);

    // The next step's commands for the match as it stands; nothing once the
    // recording is played through.
    [[nodiscard]] std::optional<FedStep> next(sim::MatchState& state);

    // sim::step took the first `count` of the last step's commands: the rest
    // wait for the engine's next step.
    void took(std::size_t count);

    // As recorded: every recorded command was handed to a step. With the
    // engine running the frames between turns: every one up to the stream's
    // last frame command or command 8; the ones after it (the players' last
    // chat lines, then command 22) may still wait, or never be handed over.
    [[nodiscard]] bool played_through() const;

    // How far the stream is read: the place of the next recorded command
    // the feed hands over.
    [[nodiscard]] std::size_t read_to() const { return next_; }

private:
    enum class Pump : std::uint8_t {
        TURN,
        BETWEEN_TURNS
    };

    [[nodiscard]] std::optional<FedStep> recorded_step(sim::MatchState& state);
    [[nodiscard]] std::optional<FedStep> own_step(sim::MatchState& state);
    [[nodiscard]] FedCommand pumped(sim::MatchState& state) const;
    void pump(sim::MatchState& state, Pump mode, std::int32_t frame);
    void queue(sim::MessageId id);
    void pop_step(bool any_frame_end);

    std::span<const protocol::wagame::RecordedCommand> recorded_;
    bool engine_frames_ = false;
    std::size_t next_ = 0;
    // Past the stream's last frame command or command 8: what follows ends
    // inside a step.
    std::size_t played_through_ = 0;
    bool finished_ = false;
    std::deque<FedCommand> queue_;
    std::vector<FedCommand> step_;
    // The pump's payload buffer: its first word stays from the last command
    // that wrote one.
    std::uint32_t last_word_ = 0;
};

}  // namespace wh::match_engine
