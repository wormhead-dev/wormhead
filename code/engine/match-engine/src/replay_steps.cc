// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/replay_steps.hh>

#include <wh/match_engine/step_feed.hh>

namespace wh::match_engine {

std::optional<std::span<const sim::Command>> ReplaySteps::next(sim::MatchState& match) {
    const auto fed = feed_.next(match);
    if (!fed) {
        fed_ = {};
        return std::nullopt;
    }

    fed_ = fed->commands;
    step_.clear();

    for (const FedCommand& command : fed->commands) {
        step_.push_back(step_command(command.command));
    }

    ++taken_;
    return std::span<const sim::Command>(step_);
}

bool ReplaySteps::step_past_end() {
    if (past_end_ >= MOST_STEPS_PAST_END) {
        return false;
    }

    ++past_end_;
    ++taken_;
    return true;
}

bool ReplaySteps::frames_in_round_end(const sim::MatchState& match) const {
    return engine_frames_ && match.transient.active_teams.with_player == 0;
}

}  // namespace wh::match_engine
