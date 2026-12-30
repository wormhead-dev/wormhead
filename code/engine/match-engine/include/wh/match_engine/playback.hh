// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::play_back -- a replay's command stream played by the engine
// (wh::match_engine::Engine with a ReplaySteps source), the way WA.exe's engine
// plays a .WAgame, with the checks it makes as an observer of its steps
// (wh::match_engine::ReplayChecks). A recording made online without its
// peers' streams holds only the turns' frames: WA.exe runs the others itself
// (PlaybackOptions::engine_frames).
// Playback stops once the stream is played through (StreamEnd::STOP) or the
// engine has stopped at the round's end, at the first check that fails, or at
// wh-sim's first note of work it does not do yet.
#pragma once

#include <wh/match_engine/replay_checks.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::match_engine {

struct PlaybackResult {
    // The engine's steps playback looked at: the step a check failed in is
    // not among them (the engine plays it, and the observer hears it).
    std::size_t steps = 0;
    std::size_t sync_checks = 0;         // command 8s that came when due and matched
    std::size_t other_frame_checks = 0;  // command 8s and 9s for another frame, compared with nothing
    std::size_t spurious_checks = 0;     // command 8s and 9s with no check due, compared with nothing
    std::size_t missing_checks = 0;      // checks the recording skipped while they were due
    std::size_t late_checks = 0;         // of those, the ones that came later and matched
    bool start_checked = false;          // a command 9 was taken and matched
    // A command 9 that differed, with a command 107 in its step carrying
    // wh-sim's start checksum: the recorded match's own machines disagreed.
    bool start_disputed = false;
    std::optional<Divergence> divergence;
    // What wh-sim noted it does not do yet when playback stopped: its result
    // is not WA.exe's from the first such step on.
    std::vector<std::string_view> unported;
    std::optional<std::size_t> unported_step;  // the step the first note came in
    // Every command was played, or the engine stopped at the round's end,
    // without a divergence.
    bool finished = false;

    friend bool operator==(const PlaybackResult&, const PlaybackResult&) = default;
};

struct PlaybackOptions {
    std::size_t max_steps = SIZE_MAX;
    bool stop_at_unported = true;
    // The engine runs the frames between turns itself
    // (protocol::wagame::engine_runs_frames): WA.exe's playback branch with
    // its pump.
    bool engine_frames = false;
    // Hears every step's deliveries and events (wh-audio's director, a
    // view), and is told the match after each step playback looks at.
    sim::MatchObserver* observer = nullptr;
    std::function<void(const sim::MatchState&)> after_step{};
    // Below logic version 33 the checksums add the landscape's art, which
    // wh-sim does not keep: its part as the match has left it, asked for the
    // start checksum and after each step's after_step (the front end's view of
    // the land).
    std::function<std::uint32_t()> art_checksum{};
};

// Plays `recorded` (a body decoded with decode_body) on `state`, which is the
// match as set up (S4), from the start checksum `start_checksum` (wh-sim's
// match_checksum of that state). `state` is the match as playback left it.
[[nodiscard]] PlaybackResult play_back(sim::MatchState& state,
                                       std::span<const protocol::wagame::RecordedCommand> recorded,
                                       std::uint32_t start_checksum, const PlaybackOptions& options = {});

}  // namespace wh::match_engine
