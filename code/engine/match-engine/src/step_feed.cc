// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/step_feed.hh>

#include <wire_ids.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match.hh>

#include <cstddef>
#include <cstdint>

namespace wh::match_engine {

namespace {

namespace commands = protocol::commands;

std::uint32_t word(const commands::Command& command, std::size_t index) {
    return static_cast<std::uint32_t>(command.payload.word(index));
}

// Command 108 ends a frame as command 2 does.
bool ends_frame(const commands::Command& command) {
    return command.id == commands::Id::FRAME_END ||
           static_cast<sim::MessageId>(command.id) == sim::MessageId::END_OF_INPUT;
}

// The engine's commands the pump hands over while WA.exe runs a recording's
// frames itself: network, checksum, chat and status commands; 0 is handed over
// too. WA.exe's list has command 8 as well, which the pump takes before it
// asks (a sync point waits for its frame).
bool engine_command(sim::MessageId id) {
    switch (id) {
    case sim::MessageId::CONTROL_SPACER:
    case sim::MessageId::TEAM_CONTROL:
    case sim::MessageId::START_CHECKSUM:
    case sim::MessageId::LOADING_PERCENT:
    case sim::MessageId::TEAM_STATUS:
    case sim::MessageId::CHAT:
    case sim::MessageId::CHECKSUM_STATUS:
    case sim::MessageId::UNKNOWN_102:
    case sim::MessageId::CHECKSUM_DISAGREED:
    case sim::MessageId::PLAYER_LEFT:
    case sim::MessageId::BAD_PACKET:
    case sim::MessageId::BAD_COMMANDS:
    case sim::MessageId::BLOB:
    case sim::MessageId::PACKETS_SKIPPED:
    case sim::MessageId::PLAYER_QUITS:
        return true;
    default:
        return false;
    }
}

bool round_over(const sim::MatchState& state) {
    return state.objects.get<sim::Manager>(state.objects.root()).turn.round_over != 0;
}

}  // namespace

sim::Command step_command(const commands::Command& command) {
    sim::Command converted;
    converted.id = message_id(command.id);
    converted.size = static_cast<std::int32_t>(command.payload_size);
    converted.payload.resize((command.payload_size + 3) / 4);

    for (std::size_t index = 0; std::int32_t& word : converted.payload) {
        word = command.payload.word(index++);
    }

    return converted;
}

StepFeed::StepFeed(std::span<const protocol::wagame::RecordedCommand> recorded, bool engine_frames)
    : recorded_(recorded)
    , engine_frames_(engine_frames) {
    for (std::size_t index = recorded_.size(); index > 0 && played_through_ == 0; --index) {
        const commands::Command& command = recorded_[index - 1].command;
        if (ends_frame(command) || command.id == commands::Id::SYNC_CHECKSUM) {
            played_through_ = index;
        }
    }
}

std::optional<FedStep> StepFeed::next(sim::MatchState& state) {
    // Commands a peer's report pushed back are still the engine's after the
    // stream's end.
    // The frames the last step's commands 0 queued are the engine's queue's
    // (a recording whose frames WA.exe runs; the others' queue is the
    // stream itself).
    sim::EngineFrames& frames = state.transient.engine_frames;

    if (engine_frames_) {
        for (; frames.queued > 0; --frames.queued) {
            queue(sim::MessageId::FRAME);
        }
    }

    frames.queued = 0;

    if (finished_ && queue_.empty()) {
        return std::nullopt;
    }

    return engine_frames_ ? own_step(state) : recorded_step(state);
}

void StepFeed::took(std::size_t count) {
    for (std::size_t index = step_.size(); index > count; --index) {
        FedCommand waiting = step_[index - 1];
        waiting.again = true;
        queue_.push_front(waiting);
    }
}

bool StepFeed::played_through() const { return engine_frames_ ? next_ >= played_through_ : next_ >= recorded_.size(); }

// The next recorded command as the pump reads it: a timing report may be a
// player quitting.
FedCommand StepFeed::pumped(sim::MatchState& state) const {
    const auto& [offset, command] = recorded_[next_];
    FedCommand read{.offset = offset, .command = command};

    if (command.id != commands::Id::TIMING_REPORT) {
        return read;
    }

    const std::int32_t first = command.payload.word(0);
    if (const auto player = sim::pumped_quit(state, first, command.payload.word(1))) {
        read.command.id = static_cast<commands::Id>(sim::MessageId::PLAYER_QUITS);
        read.command.payload.set_word(0, *player);
        read.command.payload.set_word(1, static_cast<std::int32_t>(static_cast<std::uint32_t>(first) & 0xFFFFFFu));
    }

    return read;
}

// Every recorded frame as it is, up to and including its command 2.
std::optional<FedStep> StepFeed::recorded_step(sim::MatchState& state) {
    if (!queue_.empty()) {
        pop_step(false);
        return FedStep{.commands = step_, .framed = step_.back().command.id == commands::Id::FRAME_END};
    }

    step_.clear();

    for (; next_ < recorded_.size(); ++next_) {
        const FedCommand& read = step_.emplace_back(pumped(state));
        if (read.command.id == commands::Id::FRAME_END) {
            ++next_;
            return FedStep{.commands = step_};
        }
    }

    finished_ = true;

    if (step_.empty()) {
        return std::nullopt;
    }

    return FedStep{.commands = step_, .framed = false};
}

// The step's commands as WA.exe puts them together to play a file, then taken:
// the queue up to and including a frame command. The team in play is read
// once, before the step's commands change it.
std::optional<FedStep> StepFeed::own_step(sim::MatchState& state) {
    // The pump reads on past the stream's last frame command: the commands
    // after it (the players' last chat lines, then the recording's command 22)
    // are handed over as any others, and the stream read to its end ends
    // playback.
    if (next_ >= recorded_.size() && queue_.empty()) {
        finished_ = true;
        return std::nullopt;
    }

    const auto frame = static_cast<std::int32_t>(state.data.frame.frame);
    const bool in_play = state.transient.active_teams.with_player != 0;
    std::int32_t& own_frames = state.transient.engine_frames.own;
    if (in_play) {
        pump(state, Pump::TURN, frame);
        own_frames = 0;
    } else {
        const std::size_t before = next_;
        pump(state, Pump::BETWEEN_TURNS, frame);

        // No turn follows the round's end, so the pump would take nothing
        // more but a command 8 waiting for its frame; WA.exe's playback ends
        // with the round's end screens, past wh-sim. Until then the engine's
        // own frames go on, past the stream's last frame command too, and a
        // turn's pump takes what the stream has left.
        if (next_ == before && queue_.empty() && round_over(state) &&
            recorded_[next_].command.id != commands::Id::SYNC_CHECKSUM) {
            finished_ = true;
            return std::nullopt;
        }

        own_frames = own_frames < 0 ? own_frames - 1 : own_frames + 1;

        for (const sim::Command& made : sim::produce_input(state)) {
            queue(made.id);
        }

        queue(sim::MessageId::FRAME);
    }

    pop_step(true);

    // A turn's pump that read to the stream's end may hand over nothing, all
    // it read a patched executable's report: playback ends.
    if (step_.empty()) {
        finished_ = true;
        return std::nullopt;
    }

    // The engine steps on what the pump handed over, a frame command among
    // it or not: a turn's pump stops short of one when the next command's
    // frame has passed, and at the stream's end.
    return FedStep{.commands = step_};
}

// The queue up to and including its first frame command: command 2, or with
// `any_frame_end` command 108 too.
void StepFeed::pop_step(bool any_frame_end) {
    step_.clear();

    while (!queue_.empty()) {
        const FedCommand& taken = step_.emplace_back(queue_.front());
        queue_.pop_front();

        if (any_frame_end ? ends_frame(taken.command) : taken.command.id == commands::Id::FRAME_END) {
            break;
        }
    }
}

// The pump for a recording whose frames WA.exe runs itself. During a turn it
// hands over one recorded frame; a command 0 there says the recording
// machine's turn ended: the engine frames up to the frame the next command
// names (a command 8 for it or the next is handed over), then the 0. Between
// turns it hands over only the engine's commands, a command 8 once its frame
// has come, and stops at anything else.
void StepFeed::pump(sim::MatchState& state, Pump mode, std::int32_t frame) {
    bool turn_ended = false;

    while (next_ < recorded_.size()) {
        const FedCommand read = pumped(state);
        const commands::Command& command = read.command;
        if (command.payload_size >= 4) {
            last_word_ = word(command, 0);
        }

        const sim::MessageId id = ends_frame(command) ? sim::MessageId::FRAME : static_cast<sim::MessageId>(command.id);

        if (mode == Pump::TURN) {
            if (turn_ended) {
                // The difference wraps, as WA.exe's 32-bit sub does: the
                // word can be any value (command 107's is a checksum).
                const std::int32_t ahead = math::wrapping_sub(static_cast<std::int32_t>(last_word_), frame);
                if (ahead >= 1) {
                    queue(sim::MessageId::FRAME);
                }

                if (id == sim::MessageId::SYNC_CHECKSUM && static_cast<std::uint32_t>(ahead) <= 1) {
                    queue_.push_back(read);
                    ++next_;
                }

                if (ahead == 0) {
                    queue(sim::MessageId::FRAME);
                }

                queue(sim::MessageId::CONTROL_SPACER);
                return;
            }

            if (id == sim::MessageId::CONTROL_SPACER) {
                ++next_;
                turn_ended = true;
                continue;
            }
        } else if (id == sim::MessageId::SYNC_CHECKSUM) {
            if (static_cast<std::int32_t>(last_word_) > frame) {
                return;
            }

            queue_.push_back(read);
            ++next_;
            continue;
        }

        // A command 103 reports a patched executable: the pump scans it and
        // does not hand it over.
        if (command.id == commands::Id::PATCHED_EXE_REPORT) {
            ++next_;
            continue;
        }

        if (mode == Pump::BETWEEN_TURNS && !engine_command(id)) {
            return;
        }

        queue_.push_back(read);
        ++next_;

        if (mode == Pump::TURN && id == sim::MessageId::FRAME) {
            return;
        }
    }
}

void StepFeed::queue(sim::MessageId id) {
    queue_.push_back(
        {.offset = next_ < recorded_.size() ? recorded_[next_].offset : SIZE_MAX,
         .command = commands::Command{.id = static_cast<commands::Id>(id), .payload = {}, .payload_size = 0},
         .again = false});
}

}  // namespace wh::match_engine
