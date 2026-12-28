// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/simultaneous_round_loop.hh>

#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::app {

namespace {

using protocol::session::RoundPhase;

std::uint64_t round_duration_ms(const game::Match& match) {
    return static_cast<std::uint64_t>(match.max_round_frames()) * game::FrameClock::FRAME_MS;
}

std::uint64_t elapsed_ms(std::uint64_t now_ms, std::uint64_t start_ms) {
    return now_ms > start_ms ? now_ms - start_ms : 0;
}

}  // namespace

void SimultaneousRoundLoop::before_advance(game::Match& match, std::uint64_t now_ms) {
    if (!match.simultaneous() || match.end()) {
        clear();
        return;
    }

    if (match.playing_out() || match.online_round_phase() != RoundPhase::COMMITTING) {
        clock_active_ = false;
        refresh_waiting(match);
        return;
    }

    if (active_round_ != match.round_number()) {
        reset_for_round(match, now_ms);
    }

    if (match.online_round_submitted()) {
        submitted_ = true;
        clock_active_ = false;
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
        // Fall back to an empty commit so host auto-close is not stalled.
        submit_empty(match);
    }

    refresh_waiting(match);
}

void SimultaneousRoundLoop::after_advance(game::Match& match, std::uint64_t now_ms) {
    if (!match.simultaneous() || match.end()) {
        clear();
        return;
    }

    if (match.playing_out()) {
        clock_active_ = false;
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

        clock_active_ = false;
        refresh_waiting(match);
        return;
    }

    // Play-out finished and incremented round_number() inside this advance();
    // let the next before_advance() anchor the new round's clock cleanly.
    if (active_round_ != match.round_number()) {
        clock_active_ = false;
        waiting_ = false;
        return;
    }

    if (match.online_round_submitted()) {
        submitted_ = true;
        clock_active_ = false;
    }

    const std::uint64_t elapsed = elapsed_ms(now_ms, round_start_ms_);
    const bool time_up = elapsed >= round_duration_ms_;
    const bool close_due = elapsed >= round_duration_ms_ + HOST_CLOSE_GRACE_MS;
    const bool frames_full =
        match.recording_stage() && match.recording_stage_frames() >= std::size_t{match.max_round_frames()};
    if (match.recording_stage() && (time_up || frames_full || match.recording_placement_finished())) {
        submit_recorded(match);
    }

    // Set close_called_ before invoking close_online_round() so a deferred
    // close (poll budget hit while draining) is not re-submitted every frame
    // while OnlinePlay::service() finishes draining it.
    if (match.online_host() && close_due && !close_called_ && match.online_round_phase() == RoundPhase::COMMITTING &&
        (submitted_ || failed_submit_)) {
        close_called_ = true;
        if (const auto closed = match.close_online_round(now_ms); !closed) {
            spdlog::warn("could not close simultaneous round {}: {}", match.round_number(), closed.error());
        }
    }

    refresh_waiting(match);
}

std::optional<std::uint64_t> SimultaneousRoundLoop::round_remaining_ms(std::uint64_t now_ms) const {
    if (!clock_active_) {
        return std::nullopt;
    }

    const std::uint64_t elapsed = elapsed_ms(now_ms, round_start_ms_);
    return elapsed >= round_duration_ms_ ? std::uint64_t{0} : round_duration_ms_ - elapsed;
}

std::vector<protocol::session::RoundFault> SimultaneousRoundLoop::take_new_round_faults(const game::Match& match) {
    const std::optional<std::uint32_t> fault_round = match.last_round_faults_round();
    if (!match.simultaneous() || !fault_round || fault_round == announced_fault_round_) {
        return {};
    }

    announced_fault_round_ = fault_round;
    return match.last_round_faults();
}

void SimultaneousRoundLoop::clear() {
    active_round_.reset();
    round_start_ms_ = 0;
    round_duration_ms_ = 0;
    clock_active_ = false;
    submitted_ = false;
    discarded_ = false;
    failed_submit_ = false;
    close_called_ = false;
    waiting_ = false;
}

void SimultaneousRoundLoop::reset_for_round(const game::Match& match, std::uint64_t now_ms) {
    active_round_ = match.round_number();
    round_start_ms_ = now_ms;
    round_duration_ms_ = round_duration_ms(match);
    submitted_ = match.online_round_submitted();
    clock_active_ = !submitted_;
    discarded_ = false;
    failed_submit_ = false;
    close_called_ = false;
    waiting_ = false;
}

void SimultaneousRoundLoop::submit_empty(game::Match& match) {
    clock_active_ = false;
    if (const auto submitted = match.submit_online_round({.team = 0, .frames = {}}); !submitted) {
        spdlog::warn("could not submit empty commit for simultaneous round {}: {}", match.round_number(),
                     submitted.error());
        failed_submit_ = true;
        return;
    }

    submitted_ = true;
}

void SimultaneousRoundLoop::submit_recorded(game::Match& match) {
    clock_active_ = false;
    auto input = match.finish_recording_stage();
    if (!input) {
        spdlog::warn("could not finish recording stage for simultaneous round {}: {}", match.round_number(),
                     input.error());
        failed_submit_ = true;
        return;
    }

    // Clamp to max_round_frames() in case stage catch-up stepped past the
    // round limit on the same frame the deadline fired.
    const std::size_t max_frames = match.max_round_frames();
    if (input->frames.size() > max_frames) {
        input->frames.frames.resize(max_frames);
    }

    if (const auto submitted = match.submit_online_round(*input); !submitted) {
        spdlog::warn("could not submit simultaneous round {}: {}", match.round_number(), submitted.error());
        failed_submit_ = true;
        return;
    }

    submitted_ = true;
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
