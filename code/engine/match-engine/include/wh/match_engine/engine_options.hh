// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::EngineOptions -- what the engine tells its front end, and
// when: the steps it takes (TakenStep), the step it is about to take
// (StepAhead), the match taken over from a recording, the instant replay's
// reload and the display's ticks a fast replay takes, whatever its commands'
// source (wh::match_engine::Engine).
#pragma once

#include <wh/match_engine/step_feed.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::match_engine {

// The clock the timing report reads, in 64ths of a second: the front end's.
// WA.exe's is GetSystemTimeAsFileTime's 100 ns since 1601, divided as a double
// by 156250; only its differences are reported.
using Clock = std::function<std::uint64_t()>;

// A step the engine is about to take.
struct StepAhead {
    std::span<const sim::Command> commands;
    // The commands are a recording's own; a step the engine takes past a
    // recording's end, or in its round's end, has none.
    bool recorded = false;
    // The step's place in a recorded match (wh::match_engine::RecordedSteps).
    std::size_t index = 0;
    // A .WAgame's step: its commands as the stream handed them over
    // (wh::match_engine::ReplaySteps::fed), for the checks a playback makes.
    std::span<const FedCommand> fed{};
};

// A step the engine took, as wh-sim took it.
struct TakenStep {
    std::span<const sim::Command> commands;
    // How many of them wh-sim's step took: a played peer's report ends the
    // step before the rest (wh::sim::step).
    std::size_t taken = 0;
    sim::LocalInput input;
    // The step plays the instant replay's log.
    bool replay = false;
    // The instant replay's reload ran just before it.
    bool reloaded = false;
    // The engine kept the turn's snapshot at its sync point, and with it the
    // landscape the replay puts back: a front end keeps its landscape's art
    // as it is now, to put back after the reload (EngineOptions::after_reload).
    bool snapshot = false;
    // The step's place in a recorded match (wh::match_engine::RecordedSteps).
    std::size_t index = 0;
};

// How an engine frame went.
enum class FrameOutcome : std::uint8_t {
    STEPPED,  // it took a step or more
    HELD,     // it took none: the engine waited
    ENDED,    // the engine has stopped, or its recording has no more
};

struct EngineOptions {
    // Needed once a local team is in play.
    Clock clock{};
    // Hears every step's deliveries and events.
    sim::MatchObserver* observer = nullptr;
    // Told before a recording's step, once the engine has heard its
    // commands: a front end hears them too (the phone, the board's lines).
    std::function<void(const sim::MatchState&, const StepAhead&)> before_step{};
    // Told after every step and the engine's work at its sync point.
    std::function<void(const sim::MatchState&, const TakenStep&)> after_step{};
    // Told after the instant replay's reload, before the replay's first
    // step: a front end puts back its landscape's art as it kept it at the
    // last snapshot (TakenStep::snapshot), and its camera, and forgets what
    // it kept by the objects' ids, which may be other objects' now. A recorded
    // match tells it after every state it takes over past its first step.
    std::function<void(const sim::MatchState&)> after_reload{};
    // A recorded match takes its state over from the recording (`before` is
    // the match until now, `after` the state it becomes): an instant
    // replay's reload when the frame counter goes back (`reload`), else the
    // same objects under new numbers. Told before the match is replaced.
    std::function<void(const sim::MatchState& before, const sim::MatchState& after, bool reload)> taking_over{};
    // A display tick the engine takes itself, before each step a fast replay
    // adds to its frame, whose message PRESENTATION the front end's view hears.
    std::function<void(const sim::MatchState&)> display_tick{};
    // The engine's own calls in a recording's frame, by name, for a trace of
    // the frame's order.
    std::function<void(std::string_view)> mark{};
    // The match is recorded: the commands a .WAgame holds go
    // to recorded().
    bool records = false;
    // What WA.exe records after command 9: the modules loaded from the game's
    // folder, hashed (its report's bytes, kind 6 first), recorded as a blob
    // (112) from this machine's player. The front end's: none, nothing
    // recorded.
    std::vector<std::uint8_t> module_report{};
    // The display's ticks reach the match as message PRESENTATION at the next step.
    // Off for the recordings of WA.exe's matches before format 7, which carry
    // what the ticks did between the steps instead.
    bool tick_messages = true;
    // When set, every step receives this exact display tick count instead of
    // consuming wall-clock ticks (keeps the checksums of a match by WORMHEAD's
    // own rules independent of display cadence).
    std::optional<std::int32_t> fixed_display_ticks{};
};

}  // namespace wh::match_engine
