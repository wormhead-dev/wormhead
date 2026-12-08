// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/recorded_steps.hh>

#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/match.hh>
#include <wh/sim/reload.hh>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace wh::match_engine {

FrameOutcome RecordedSteps::frame(sim::MatchState& match, RoundEnd& round_end, const EngineOptions& options) {
    if (failed_ || next_ >= recording_->steps.size()) {
        return FrameOutcome::ENDED;
    }

    // An instant replay's request holds the engine while the screen fades to
    // black, and WA.exe reloads in the frame the fade is whole; a replay
    // played again fades out too.
    if (reloads(next_) && replay_fade_.hold == ReplayHold::NONE && replay_fade_.amount < WHOLE_FADE) {
        replay_fade_.hold = ReplayHold::TO_BLACK;
    }

    tick_fade();

    if (replay_fade_.hold == ReplayHold::TO_BLACK) {
        return FrameOutcome::HELD;
    }

    const sim::recording::Step& step = recording_->steps[next_];

    if (!waiting_) {
        waiting_ = true;
        held_ = std::max(step.input.display_ticks, 1) - 1;
    }

    if (held_ > 0) {
        --held_;
        return FrameOutcome::HELD;
    }

    waiting_ = false;

    if (!take(match, round_end, options)) {
        return FrameOutcome::ENDED;
    }

    // With Space in a replay, up to 50 more steps in the engine frame, each
    // after a display tick, none drawn between them; a reload waits for its
    // fade.
    for (std::int32_t more = FAST_STEPS; match.transient.sync.replay_slowdown_over != 0 && more != 0 &&
                                         next_ < recording_->steps.size() && !reloads(next_);
         --more) {
        if (options.display_tick) {
            options.display_tick(match);
        }

        ++frame_count_offset_;
        tick_fade();
        // Not a takeover, so nothing to fail to read.
        static_cast<void>(take(match, round_end, options));
    }

    return FrameOutcome::STEPPED;
}

void RecordedSteps::tick_fade() {
    if (replay_fade_.tick()) {
        --frame_count_offset_;
    }
}

bool RecordedSteps::reloads(std::size_t step) const { return step != 0 && recording_->steps[step].before.has_value(); }

bool RecordedSteps::take(sim::MatchState& match, RoundEnd& round_end, const EngineOptions& options) {
    const sim::recording::Step& step = recording_->steps[next_];
    if (step.before) {
        // The instant replay's reload, the screen faded to black: the first
        // holds the engine while it fades in (as WA.exe's engine frame does,
        // wh::match_engine::Engine::start_replay); R in it plays it again with
        // no hold, the fade going on as the steps run.
        const bool again = match.transient.sync.replaying != 0;
        const auto asked_at = static_cast<std::int32_t>(match.data.frame.frame);
        auto state = sim::recording::state_of(*recording_, *step.before);
        if (!state) {
            failed_ = true;
            return false;
        }

        // WA.exe rebuilt its world at an instant replay's reload, whose
        // snapshot is an earlier frame's; any other state it changed
        // between two steps holds the same objects.
        const bool reload = state->data.frame.frame < match.data.frame.frame;

        if (options.taking_over) {
            options.taking_over(match, *state, reload);
        }

        match = std::move(*state);

        if (next_ != 0) {
            if (options.after_reload) {
                options.after_reload(match);
            }

            if (!again) {
                replay_fade_ = {.amount = WHOLE_FADE, .hold = ReplayHold::FROM_BLACK};
                replay_armed_frame_ = asked_at;
            }
        }

        // The new shots' loops in flight, once the old sounds are stopped (as
        // WA.exe reloads the world).
        if (reload) {
            sim::restart_reloaded_sounds(match, options.observer);
        }

        ++taken_over_;
    }

    sim::before_recorded_step(match);
    round_end.heard(step.commands);

    if (options.before_step) {
        options.before_step(match, StepAhead{.commands = step.commands, .recorded = true, .index = next_});
    }

    const std::size_t taken = sim::step(match, step.commands, step.input, options.observer);

    if (options.after_step) {
        // The turn's snapshot at its sync point, which a reload puts back, as
        // the live engine keeps it.
        options.after_step(match, TakenStep{.commands = step.commands,
                                            .taken = taken,
                                            .input = step.input,
                                            .replay = match.transient.sync.replaying != 0,
                                            .reloaded = step.before.has_value() && next_ != 0,
                                            .snapshot = sim::took_sync_point(match),
                                            .index = next_});
    }

    ++next_;
    return true;
}

}  // namespace wh::match_engine
