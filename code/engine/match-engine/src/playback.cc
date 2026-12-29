// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/playback.hh>

#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/replay_checks.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>

namespace wh::match_engine {

namespace {

// What playback keeps of the steps the engine takes (EngineOptions::before_step
// and after_step): the checks, and wh-sim's notes of work it does not do yet.
class Checker {
public:
    Checker(std::uint32_t start_checksum, const PlaybackOptions& options)
        : checks_(start_checksum, options.art_checksum)
        , options_(options) {}

    void heard(const sim::MatchState& match, std::span<const FedCommand> fed) {
        if (!checks_.heard(match, fed)) {
            stopped_ = true;
        }
    }

    // The step the engine took: wh-sim's note of work it does not do yet
    // stops playback.
    void stepped(const sim::MatchState& match, const TakenStep& taken);

    [[nodiscard]] bool stopped() const { return stopped_; }

    [[nodiscard]] std::size_t steps() const { return checks_.steps(); }

    [[nodiscard]] PlaybackResult take_result();

private:
    ReplayChecks checks_;
    const PlaybackOptions& options_;
    PlaybackResult result_;
    bool stopped_ = false;
};

void Checker::stepped(const sim::MatchState& match, const TakenStep& taken) {
    // The step a check failed in is played, but not looked at.
    if (stopped_) {
        return;
    }

    if (options_.after_step) {
        options_.after_step(match);
    }

    if (!match.unported.parts.empty() && !result_.unported_step) {
        result_.unported_step = checks_.steps();
    }

    checks_.stepped(match, taken);

    if (options_.stop_at_unported && !match.unported.parts.empty()) {
        result_.unported = match.unported.parts;
        stopped_ = true;
    }
}

PlaybackResult Checker::take_result() {
    result_.steps = checks_.steps();
    result_.sync_checks = checks_.sync_checks();
    result_.other_frame_checks = checks_.other_frame_checks();
    result_.spurious_checks = checks_.spurious_checks();
    result_.missing_checks = checks_.missing_checks();
    result_.late_checks = checks_.late_checks();
    result_.start_checked = checks_.start_checked();
    result_.start_disputed = checks_.start_disputed();
    result_.divergence = checks_.divergence();
    return std::move(result_);
}

}  // namespace

PlaybackResult play_back(sim::MatchState& state, std::span<const protocol::wagame::RecordedCommand> recorded,
                         std::uint32_t start_checksum, const PlaybackOptions& options) {
    Checker checker(start_checksum, options);
    EngineOptions hooks{
        .observer = options.observer,
        .before_step = [&checker](const sim::MatchState& match,
                                  const StepAhead& ahead) { checker.heard(match, ahead.fed); },
        .after_step = [&checker](const sim::MatchState& match,
                                 const TakenStep& taken) { checker.stepped(match, taken); },
    };
    Engine engine(std::move(state), start_checksum, std::move(hooks),
                  ReplaySteps(recorded, options.engine_frames, StreamEnd::STOP));

    // Each engine frame takes one step of the stream until it is played
    // through.
    while (!checker.stopped() && checker.steps() < options.max_steps) {
        if (engine.frame().outcome == FrameOutcome::ENDED) {
            break;
        }
    }

    state = std::move(engine.match());
    PlaybackResult result = checker.take_result();

    if (!checker.stopped()) {
        result.unported = state.unported.parts;
        // Played through, or the engine stopped once the round's end faded
        // out, where WA.exe's playback ends too: with no peers the round's end
        // fades out at its own pace (it does not wait for peers), past which a
        // recording made online keeps the frames its machine waited for its
        // peers in.
        result.finished =
            std::get<ReplaySteps>(engine.source()).played_through() || engine.phase() == EnginePhase::STOPPED;
    }

    return result;
}

}  // namespace wh::match_engine
