// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::EngineOptions -- what the engine tells its front end, and
// when: the steps it takes (TakenStep), the step it is about to take
// (StepAhead), the match taken over from a recording, the instant replay's
// reload and the display's ticks a fast replay takes, whatever its commands'
// source (wh::match_engine::Engine).
#pragma once

#include <wh/match_engine/network.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::match_engine {

// The clock the timing report reads, in 64ths of a second: the front end's.
// WA.exe's is GetSystemTimeAsFileTime's 100 ns since 1601, divided as a double
// by 156250; only its differences are reported.
using Clock = std::function<std::uint64_t()>;

// Under the realtime rule over a network, the frames this machine's part of
// a step goes out before the step, unless the front end sets otherwise
// (EngineOptions::realtime_delay; a race's player sets 0 to 2).
inline constexpr std::int32_t DEFAULT_REALTIME_DELAY = 2;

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
    // Told after every live step (not the instant replay's) once it is the
    // match's for good, with the match after it and the events it raised:
    // at once, but under the realtime rule over a network a step taken ahead
    // of its peers' parts as its last part comes, as last taken. A front end
    // keeps what the steps ahead may take back (its landscape's art) from
    // these.
    std::function<void(const sim::MatchState&, std::span<const sim::MatchEvent>)> step_final{};
    // Told as a hidden move's merged replay starts in place of this machine's
    // own copy, before after_rollback: the front end resets what the private
    // copy drew that the shared turn's replay does not carry (effects, shake,
    // view children); after_rollback then reconciles land and held sounds.
    std::function<void(const sim::MatchState&)> hidden_replay_started{};
    // Told under the realtime rule once the match went back for a peer's
    // part not guessed and took its steps since again, quietly, and as a
    // hidden move's merged replay starts in place of this machine's own copy
    // (HiddenMove): what the front end drew of those steps did not happen.
    // For a rollback the land goes back to the last final step's and takes
    // the steps ahead again; for a hidden replay hidden_replay_started
    // resets the view's children and this reconciles the land and held sounds
    // to the base. `ahead` is every step now taken ahead, in order, each with
    // its events and the match after it (none after a hidden move): the front
    // end's art is that of the last final step's (step_final) with theirs.
    std::function<void(const sim::MatchState&, const std::deque<AheadStep>& ahead)> after_rollback{};
    // Told after the instant replay's reload, before the replay's first
    // step: a front end puts back its landscape's art as it kept it at the
    // last snapshot (TakenStep::snapshot), and its camera. A recorded match
    // tells it after every state it takes over past its first step.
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
    // Under the realtime rule over a network: the frames this machine's part
    // goes out before the step it is in.
    std::int32_t realtime_delay = DEFAULT_REALTIME_DELAY;
    // The steps this machine may take ahead of the parts of its peers', each
    // missing part guessed; at 0 every step waits for every part.
    std::int32_t realtime_window = 8;
    // The machine's random bits, as the front end's platform gives them:
    // the salt of this machine's commit to its script of each hidden move
    // (hidden_script.hh) is drawn from them. None leaves the salt zeros, with
    // which a peer could find a short script from its commit: for tests.
    std::function<std::uint32_t()> random{};
    // Under the battle royale's turns over a network, on the host: the
    // engine keeps every step that is the match's for good, with the keys it
    // was taken with, for a player who rejoins the match (network.hh,
    // Engine::take_back).
    bool keeps_steps = false;
};

}  // namespace wh::match_engine
