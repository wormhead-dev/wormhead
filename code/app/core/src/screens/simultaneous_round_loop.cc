// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/simultaneous_round_loop.hh>

#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/sim/frame_rate.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

using protocol::session::RoundPhase;

}  // namespace

void SimultaneousRoundLoop::before_advance(game::Match& match) {
    if (!match.simultaneous() || match.end()) {
        clear();
        return;
    }

    if (match.playing_out() || match.online_round_phase() != RoundPhase::COMMITTING) {
        refresh_waiting(match);
        return;
    }

    if (active_round_ != match.round_number()) {
        reset_for_round(match);
    }

    if (match.online_round_submitted()) {
        submitted_ = true;
        refresh_waiting(match);
        return;
    }

    if (submitted_ || discarded_ || failed_submit_ || match.recording_stage()) {
        refresh_waiting(match);
        return;
    }

    if (match.online_local_team() == 0) {
        submit_empty(match);
        refresh_waiting(match);
        return;
    }

    if (const auto started = match.start_recording_stage(); !started) {
        spdlog::warn("could not start recording stage for simultaneous round {}: {}", match.round_number(),
                     started.error());
        lose_turn(match);
    }

    refresh_waiting(match);
}

void SimultaneousRoundLoop::after_advance(game::Match& match) {
    if (!match.simultaneous() || match.end()) {
        clear();
        return;
    }

    if (match.playing_out()) {
        waiting_ = false;
        return;
    }

    const RoundPhase phase = match.online_round_phase();
    if (phase != RoundPhase::COMMITTING) {
        if (match.recording_stage()) {
            if (const auto discarded = match.finish_recording_stage(); !discarded) {
                spdlog::warn("could not discard recording stage for simultaneous round {}: {}", match.round_number(),
                             discarded.error());
            }

            discarded_ = true;
        }

        refresh_waiting(match);
        return;
    }

    // Play-out finished and incremented round_number() inside this advance();
    // the next before_advance() prepares the new round.
    if (active_round_ != match.round_number()) {
        waiting_ = false;
        return;
    }

    if (match.online_round_submitted()) {
        submitted_ = true;
    }

    if (match.recording_done()) {
        submit_recorded(match);
    }

    refresh_waiting(match);
}

std::vector<protocol::session::RoundFault> SimultaneousRoundLoop::take_new_round_faults(const game::Match& match) {
    const std::optional<std::uint32_t> fault_round = match.last_round_faults_round();
    if (!match.simultaneous() || !fault_round || fault_round == announced_fault_round_) {
        return {};
    }

    announced_fault_round_ = fault_round;
    return match.last_round_faults();
}

std::optional<LostTurn> SimultaneousRoundLoop::take_lost_turn(const game::Match& match) {
    const std::optional<std::uint32_t> round = match.last_round_faults_round();
    if (match.simultaneous() && round && match.last_round_left_out() && round != announced_left_out_round_) {
        announced_left_out_round_ = round;
        lost_turn_ = LostTurn{.loss = TurnLoss::LEFT_OUT};
    }

    return std::exchange(lost_turn_, std::nullopt);
}

std::vector<std::uint8_t> SimultaneousRoundLoop::take_parted_peers(const game::Match& match) {
    if (!match.simultaneous() || match.parted_peers().empty() || std::exchange(parted_announced_, true)) {
        return {};
    }

    return match.parted_peers();
}

void SimultaneousRoundLoop::clear() {
    active_round_.reset();
    submitted_ = false;
    discarded_ = false;
    failed_submit_ = false;
    waiting_ = false;
}

void SimultaneousRoundLoop::reset_for_round(const game::Match& match) {
    active_round_ = match.round_number();
    submitted_ = match.online_round_submitted();
    discarded_ = false;
    failed_submit_ = false;
    waiting_ = false;
}

void SimultaneousRoundLoop::submit_empty(game::Match& match) {
    if (const auto submitted = match.submit_online_round({.team = 0, .frames = {}}); !submitted) {
        spdlog::warn("could not submit empty commit for simultaneous round {}: {}", match.round_number(),
                     submitted.error());
        failed_submit_ = true;
        return;
    }

    submitted_ = true;
}

void SimultaneousRoundLoop::submit_recorded(game::Match& match) {
    const bool closed_early = match.recording_closed_early();
    auto input = match.finish_recording_stage();
    if (!input) {
        spdlog::error("could not finish recording stage for simultaneous round {}: {}", match.round_number(),
                      input.error());
        lose_turn(match);
        return;
    }

    // A frame that caught up several steps may have gone past the longest
    // recording.
    const std::size_t max_frames = match.max_round_frames();
    if (input->frames.size() > max_frames) {
        input->frames.frames.resize(max_frames);
    }

    const auto sent = match.submit_online_round(*input);
    if (!sent) {
        spdlog::error("could not submit simultaneous round {}: {}", match.round_number(), sent.error());
        lose_turn(match);
        return;
    }

    if (*sent < input->frames.size()) {
        lost_turn_ = LostTurn{.loss = TurnLoss::CUT_SHORT,
                              .seconds_sent = static_cast<std::uint32_t>(*sent / std::size_t{sim::FRAMES_A_SECOND})};
    } else if (closed_early) {
        lost_turn_ = LostTurn{.loss = match.minimized() ? TurnLoss::MINIMISED : TurnLoss::TIME_OVER};
    }

    submitted_ = true;
}

// The player is told, and the others don't wait for a turn that never comes.
void SimultaneousRoundLoop::lose_turn(game::Match& match) {
    lost_turn_ = LostTurn{.loss = TurnLoss::NOT_SENT};
    submit_empty(match);
}

void SimultaneousRoundLoop::refresh_waiting(const game::Match& match) {
    if (match.playing_out() || match.end()) {
        waiting_ = false;
        return;
    }

    const RoundPhase phase = match.online_round_phase();
    waiting_ = phase == RoundPhase::REVEALING || (phase == RoundPhase::COMMITTING && submitted_);
}

}  // namespace wh::app
