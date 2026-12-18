// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/engine.hh>

#include <wh/protocol/commands.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/replay_requested.hh>
#include <wh/sim/events/session_drain.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/messages/chat_line.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/manager.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <variant>

namespace wh::match_engine {

namespace {

// The timing report goes out once 32 ticks of the clock (half a second) have
// passed, less what the last one carried over.
constexpr std::int64_t REPORT_TICKS = 32;
constexpr std::int64_t REPORT_LONG = 0xFE;
constexpr std::uint32_t REPORT_BASE = 0x02020202;
constexpr std::int32_t REPORT_SECOND_WORD = 30;
// The module report's blob starts with the player and the length.
constexpr std::int32_t MODULE_REPORT_HEADER = 8;
// The most bytes a blob carries after those two words: the rest of the
// protocol's payload (0x408 bytes).
constexpr std::size_t MOST_REPORT_BYTES =
    protocol::commands::Payload::CAPACITY - static_cast<std::size_t>(MODULE_REPORT_HEADER);

// Hands the step's deliveries and events on, and keeps what the engine
// listens for.
class StepListener final : public sim::MatchObserver {
public:
    // `recorded`: the recording's queue, while the match is recorded and no
    // replay plays; else none. `session`: the network's, which a turn's start
    // drains. `events`: where the step's events are kept besides
    // (EngineOptions::step_final), if anywhere.
    StepListener(sim::MatchObserver* next, std::vector<sim::Command>* recorded,
                 protocol::session::Session* session = nullptr, std::vector<sim::MatchEvent>* events = nullptr)
        : next_(next)
        , recorded_(recorded)
        , session_(session)
        , events_(events) {}

    void pushed(const sim::Command& command) noexcept override {
        if (recorded_ != nullptr) {
            recorded_->push_back(command);
        }

        if (next_ != nullptr) {
            next_->pushed(command);
        }
    }

    void delivered(sim::ObjectId target, const sim::Message& message) noexcept override {
        if (next_ != nullptr) {
            next_->delivered(target, message);
        }
    }

    void on_event(const sim::MatchEvent& event) noexcept override {
        if (std::holds_alternative<sim::ReplayRequested>(event)) {
            replay_requested = true;
        }

        // A turn's start drains the session, the countdown at 100.
        if (session_ != nullptr && std::holds_alternative<sim::SessionDrain>(event)) {
            session_->drain_now();
        }

        if (events_ != nullptr) {
            events_->push_back(event);
        }

        if (next_ != nullptr) {
            next_->on_event(event);
        }
    }

    bool replay_requested = false;

private:
    sim::MatchObserver* next_;
    std::vector<sim::Command>* recorded_;
    protocol::session::Session* session_;
    std::vector<sim::MatchEvent>* events_;
};

// A live source given no keys: this machine's teams make no commands.
class NoKeys final : public LiveInput {
public:
    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }
};

}  // namespace

Engine::Engine(sim::MatchState match, std::uint32_t start_checksum, EngineOptions options, CommandSource source)
    : match_(std::move(match))
    , options_(std::move(options))
    , source_(std::move(source))
    , start_checksum_(start_checksum) {
    // A played match's screen fades in by itself.
    if (!std::holds_alternative<LiveSource>(source_) && !std::holds_alternative<NetworkSource>(source_)) {
        replay_fade_.amount = 0;
    }

    // A turn's start: every peer's waits, this machine's player's start
    // checksum taken as agreed. The session now reports its socket errors.
    if (protocol::session::Session* const network = session()) {
        network->attach_engine();
        const sim::Settings& settings = match_.settings;
        const std::size_t peers = std::min(network->peers(), NETWORK_PEERS);
        for (std::size_t peer = 0; peer < peers; ++peer) {
            PeerWait& wait = network_.peers.at(peer);
            wait.start_countdown = sim::FRAMES_A_SECOND * settings.start_wait_seconds;
            wait.backlog_countdown = sim::FRAMES_A_SECOND * settings.lag_wait_seconds;
            wait.step_countdown = wait.backlog_countdown;
        }

        const auto local = static_cast<std::size_t>(settings.local_player);
        if (local < NETWORK_PEERS) {
            network_.peers.at(local).start = StartCheck::AGREED;
        }
    }
}

EngineFrame Engine::frame() {
    if (auto* live = std::get_if<LiveSource>(&source_)) {
        NoKeys none;
        return live_frame(live->input != nullptr ? *live->input : none);
    }

    if (auto* replay = std::get_if<ReplaySteps>(&source_)) {
        return replay_frame(*replay);
    }

    if (auto* network = std::get_if<NetworkSource>(&source_)) {
        if (network->session == nullptr) {
            return {.steps = 0, .outcome = FrameOutcome::ENDED};
        }

        NoKeys none;
        return network_frame(*network->session, network->input != nullptr ? *network->input : none);
    }

    return recorded_frame(std::get<RecordedSteps>(source_));
}

std::unique_ptr<Engine> Engine::checkpoint(EngineOptions options) const {
    auto copy = std::make_unique<Engine>(*this);
    copy->options_ = std::move(options);
    return copy;
}

void Engine::restore(const Engine& checkpoint) {
    EngineOptions options = std::move(options_);
    *this = checkpoint;
    options_ = std::move(options);
}

std::size_t Engine::frame(LiveInput& input) {
    if (auto* network = std::get_if<NetworkSource>(&source_)) {
        network->input = &input;
        return network->session != nullptr ? network_frame(*network->session, input).steps : 0;
    }

    std::get<LiveSource>(source_).input = &input;
    return live_frame(input).steps;
}

EngineFrame Engine::live_frame(LiveInput& input) {
    if (round_end_.stopped()) {
        return {.steps = 0, .outcome = FrameOutcome::ENDED};
    }

    std::size_t steps = 0;

    // WA.exe records no engine frame once the round ends as a quit or a draw,
    // and waits while the replay's fade runs.
    if (round_end_.engine_steps() && replay_fade_.hold == ReplayHold::NONE) {
        if (reload_due_) {
            reload_due_ = false;
            start_replay();
        }

        // No step while the menu is open or the window minimised, nor while
        // the chat line holds a recorded match.
        if (menu_ == EngineMenu::CLOSED && !display_suspended_ && !(options_.records && chat_holds_)) {
            steps = advance(input);
        }

        // The round's end, at the frame's end.
        if (round_end_.check_round_over(match_)) {
            sim::begin_round_end(match_, options_.observer);
        }
    }

    // The round's end, by its phase.
    static_cast<void>(round_end_.fade_frame());

    if (round_end_.stopped()) {
        return {.steps = steps, .outcome = FrameOutcome::ENDED};
    }

    return {.steps = steps, .outcome = steps != 0 ? FrameOutcome::STEPPED : FrameOutcome::HELD};
}

EngineFrame Engine::replay_frame(ReplaySteps& steps) {
    // No frame runs once the engine has stopped.
    if (round_end_.stopped()) {
        return {.steps = 0, .outcome = FrameOutcome::ENDED};
    }

    EngineFrame done{.steps = 1, .outcome = FrameOutcome::STEPPED};

    if (const auto commands = steps.next(match_)) {
        // Held as the end stood before the step: a 22 in it is the step's.
        const bool held = round_end_.ending();
        mark("engine.heard");
        round_end_.heard(*commands);
        // A played peer's report ends a step early (wh::sim::step): the rest
        // are the engine's next step.
        play(*commands, true, {.engine_frame_held = held}, &steps);
    } else if (steps.stream_end() == StreamEnd::STOP) {
        // A gate's playback: the stream is played through.
        return {.steps = 0, .outcome = FrameOutcome::ENDED};
    } else if (!round_end_.ending()) {
        // Past the recording's end: the engine's own frame.
        if (!steps.step_past_end()) {
            return {.steps = 0, .outcome = FrameOutcome::ENDED};
        }

        play({}, false, {});
    } else if (round_end_.engine_steps()) {
        // In the round's end each engine frame takes the step's start and
        // tail: the display's tick reaches the match and its frame counter
        // moves on. The engine holds its own frame unless the queue brings one
        // (ReplaySteps::frames_in_round_end).
        play({}, false, {.engine_frame_held = !steps.frames_in_round_end(match_)});
    } else {
        // The end left by a peer's 22 of kind 1 or 2: the engine holds.
        done = {.steps = 0, .outcome = FrameOutcome::HELD};
    }

    // The engine's round end after the frame's steps, then its phase's work.
    mark("engine.round_end");

    if (round_end_.check_round_over(match_)) {
        mark("sim.begin_round_end");
        sim::begin_round_end(match_, options_.observer);
    }

    if (!round_end_.fade_frame()) {
        done.outcome = FrameOutcome::ENDED;
    }

    return done;
}

EngineFrame Engine::recorded_frame(RecordedSteps& steps) {
    if (round_end_.stopped()) {
        return {.steps = 0, .outcome = FrameOutcome::ENDED};
    }

    mark("recorded.frame");
    const std::size_t before = steps.taken();
    EngineFrame done{.steps = 0, .outcome = steps.frame(match_, round_end_, options_)};
    done.steps = steps.taken() - before;

    if (done.outcome == FrameOutcome::ENDED) {
        return done;
    }

    // The engine's round end; the manager is not sent its ROUND_END_BEGINS here, as the
    // recording's steps carry what WA.exe's manager heard.
    mark("engine.round_end");
    static_cast<void>(round_end_.check_round_over(match_));

    if (!round_end_.fade_frame()) {
        done.outcome = FrameOutcome::ENDED;
    }

    return done;
}

void Engine::play(std::span<const sim::Command> commands, bool recorded, sim::LocalInput input, ReplaySteps* steps) {
    if (options_.before_step) {
        options_.before_step(match_, StepAhead{.commands = commands,
                                               .recorded = recorded,
                                               .fed = steps != nullptr ? steps->fed() : std::span<const FedCommand>()});
    }

    mark("sim.step");
    const std::size_t taken = sim::step(match_, commands, input, options_.observer);

    if (steps != nullptr) {
        steps->took(taken);
    }

    if (options_.after_step) {
        options_.after_step(match_, TakenStep{.commands = commands, .taken = taken, .input = input});
    }
}

void Engine::mark(std::string_view call) const {
    if (options_.mark) {
        options_.mark(call);
    }
}

std::int32_t Engine::replay_fade() const {
    if (const auto* recorded = std::get_if<RecordedSteps>(&source_)) {
        return recorded->replay_fade();
    }

    return replay_fade_.amount;
}

std::uint32_t Engine::replay_armed_frame() const {
    if (const auto* recorded = std::get_if<RecordedSteps>(&source_)) {
        return static_cast<std::uint32_t>(recorded->replay_armed_frame());
    }

    return replay_armed_frame_;
}

std::int32_t Engine::frame_count_offset() const {
    if (const auto* recorded = std::get_if<RecordedSteps>(&source_)) {
        return recorded->frame_count_offset();
    }

    return fast_ticks_ - frames_held_;
}

void Engine::chat(std::span<const sim::Command> lines) {
    for (const sim::Command& command : lines) {
        if (command.id != sim::MessageId::CHAT) {
            return;
        }

        if (session() != nullptr) {
            pending_lines_.push_back(command);
        } else {
            heard_lines_.push_back(command);
            hear_line(command);
        }
    }
}

// The chat line's dispatch for one line: one for everyone, a group, or from or
// to this machine's player joins the recording.
void Engine::hear_line(const sim::Command& command) {
    // A group's target.
    constexpr std::int32_t FIRST_GROUP = 16;
    constexpr std::int32_t LAST_GROUP = 21;

    if (!options_.records || match_.transient.sync.replaying != 0) {
        return;
    }

    const std::int32_t local = match_.settings.local_player;
    const auto line = sim::decode<sim::ChatLine>({.id = command.id, .payload = command.payload, .size = command.size});
    const bool for_us = line.target < 0 || (line.target >= FIRST_GROUP && line.target <= LAST_GROUP) ||
                        local == line.sender || local == line.target;
    if (for_us) {
        recorded_.push_back(command);
    }
}

void Engine::display_tick() {
    if (replay_fade_.tick()) {
        ++frames_held_;
    }

    ++ticks_;
}

std::size_t Engine::advance(LiveInput& input) {
    if (match_.transient.sync.replaying != 0) {
        timing_started_ = 0;
        return replay_steps(input);
    }

    // The first frame's checksum is the start's, and a recording starts with
    // it (command 9).
    if (match_.data.frame.frame == 0) {
        sync_checksum_ = start_checksum_;

        if (options_.records) {
            recorded_.push_back(sim::Command{.id = sim::MessageId::START_CHECKSUM,
                                             .payload = {static_cast<std::int32_t>(start_checksum_)},
                                             .size = 4});
            record_module_report();
        }
    }

    return live_step(input);
}

std::size_t Engine::live_step(LiveInput& input) {
    const std::vector<sim::Command> commands = commit_step(input, {});
    static_cast<void>(take_step(commands, input.keys(match_), false));
    return 1;
}

std::vector<sim::Command> Engine::commit_step(LiveInput& input, const sim::SessionPeers& peers) {
    std::vector<sim::Command> commands;

    if (sync_pending_) {
        commands.push_back(
            sim::Command{.id = sim::MessageId::SYNC_CHECKSUM,
                         .payload = {static_cast<std::int32_t>(sync_frame_), static_cast<std::int32_t>(sync_checksum_)},
                         .size = 8});
        sync_pending_ = false;

        // The engine records it as it takes it, before the step's other
        // commands.
        if (options_.records) {
            recorded_.push_back(commands.back());
        }
    }

    if (sudden_death_due_) {
        // The slot's id alone.
        commands.push_back(sim::Command{.id = sim::MessageId::SUDDEN_DEATH});
        sudden_death_due_ = false;
    }

    timing_report(commands);
    // Message PRODUCE_INPUT: the teams' input, then the manager's.
    std::ranges::move(input.produce(match_), std::back_inserter(commands));

    for (const sim::PlacementProbe& probe : input.probes()) {
        static_cast<void>(sim::probe_placement(match_, probe));
    }

    std::ranges::move(sim::produce_input(match_, peers), std::back_inserter(commands));
    commands.push_back(sim::Command{.id = sim::MessageId::FRAME});
    return commands;
}

std::size_t Engine::replay_steps(LiveInput& input) {
    const auto one = [&] {
        const std::vector<sim::LoggedCommand>& entries = match_.transient.replay_log.entries;
        std::vector<sim::Command> commands;
        while (replay_next_ < entries.size()) {
            commands.push_back(entries[replay_next_].command);
            ++replay_next_;

            if (commands.back().id == sim::MessageId::FRAME) {
                break;
            }
        }

        sim::LocalInput asked = input.keys(match_);
        asked.queue_drained = replay_next_ >= entries.size();
        // The step moves the log's read as it takes them.
        static_cast<void>(take_step(commands, asked, true));
    };
    one();
    std::size_t steps = 1;
    std::int32_t attempts = FAST_STEPS;
    while (match_.transient.sync.replay_slowdown_over != 0 && attempts-- != 0) {
        // Each after a display tick, whose message PRESENTATION the front end's view
        // hears too.
        ++fast_ticks_;
        display_tick();

        if (options_.display_tick) {
            options_.display_tick(match_);
        }

        one();
        ++steps;
    }

    return steps;
}

std::size_t Engine::take_step(std::span<const sim::Command> commands, sim::LocalInput input, bool replay,
                              bool consume_ticks) {
    if (consume_ticks) {
        input.display_ticks = options_.tick_messages ? std::exchange(ticks_, 0) : 0;
        input.engine_frame_held = false;
    }
    std::vector<sim::Command>* const into = record_into_ != nullptr ? record_into_ : &recorded_;
    // A step taken ahead keeps its events for when it is the match's for
    // good; a live step is at once.
    const bool final_now = events_into_ == nullptr && !replay && options_.step_final;
    std::vector<sim::MatchEvent> events;
    StepListener listener(options_.observer, recording() ? into : nullptr, session(),
                          final_now ? &events : events_into_);
    const std::uint32_t frame = match_.data.frame.frame;
    last_input_ = input;
    const std::size_t taken = sim::step(match_, commands, input, &listener);

    if (record_into_ == nullptr && !replay) {
        keep(commands.first(taken), input);
    }

    // Over a network what the step leaves waits in its queue for the next.
    if (taken != commands.size() && session() == nullptr) {
        note("a step that leaves commands for the next");
    }

    replay_requested_ = listener.replay_requested;

    // A step that ended with no frame has no sync point.
    if (match_.data.frame.frame != frame) {
        after_sync_point();
    }

    if (options_.after_step) {
        options_.after_step(match_, TakenStep{.commands = commands,
                                              .taken = taken,
                                              .input = input,
                                              .replay = replay,
                                              .reloaded = reloaded_,
                                              .snapshot = snapshot_taken_});
    }

    reloaded_ = false;
    snapshot_taken_ = false;

    if (final_now) {
        options_.step_final(match_, events);
    }

    return taken;
}

void Engine::retake_step(std::span<const sim::Command> commands, const sim::LocalInput& input,
                         std::vector<sim::Command>* recorded, std::vector<sim::MatchEvent>* events) {
    StepListener listener(nullptr, recording() ? recorded : nullptr, session(), events);
    static_cast<void>(sim::step(match_, commands, input, &listener));
    replay_requested_ = listener.replay_requested;
    // A step of the rule's always ends with its frame.
    after_sync_point();
    snapshot_taken_ = false;
}

void Engine::keep(std::span<const sim::Command> commands, const sim::LocalInput& input) {
    if (options_.keeps_steps) {
        kept_.push_back(KeptStep{.commands = {commands.begin(), commands.end()}, .input = input});
    }
}

void Engine::take_kept(const KeptStep& step) {
    // A sync check the step carries is the engine's, as commit_step records
    // it before the step's other commands; sim::step does not record it.
    if (recording()) {
        for (const sim::Command& command : step.commands) {
            if (command.id == sim::MessageId::SYNC_CHECKSUM) {
                recorded_.push_back(command);
            }
        }
    }

    std::vector<sim::MatchEvent> events;
    StepListener listener(nullptr, recording() ? &recorded_ : nullptr, session(), &events);
    const std::uint32_t frame = match_.data.frame.frame;
    last_input_ = step.input;
    const std::size_t taken = sim::step(match_, step.commands, step.input, &listener);
    keep(step.commands, step.input);
    replay_requested_ = listener.replay_requested;

    if (match_.data.frame.frame != frame) {
        after_sync_point();
    }

    if (options_.after_step) {
        options_.after_step(match_, TakenStep{.commands = step.commands,
                                              .taken = taken,
                                              .input = step.input,
                                              .replay = false,
                                              .reloaded = false,
                                              .snapshot = snapshot_taken_});
    }

    snapshot_taken_ = false;

    if (options_.step_final) {
        options_.step_final(match_, events);
    }
}

void Engine::after_sync_point() {
    const sim::TurnSync& sync = match_.transient.sync;

    // Space in a replay gives up the landscape's undo.
    if (sync.replay_slowdown_over != 0) {
        match_.terrain_undo = {};
    }

    if (sim::took_sync_point(match_)) {
        snapshot_ = sim::write_state(match_);
        snapshot_taken_ = true;
        sync_frame_ = match_.data.frame.frame;
        sync_checksum_ = sim::match_checksum(match_);
        sync_pending_ = true;
        // The landscape's undo copy, and the board kept with it.
        snapshot_landscape_ = match_.landscape;
        match_.terrain_undo = {.armed = true};
        snapshot_lines_ = match_.transient.lines;
    }

    // A full undo cannot put the landscape back, so no replay is played.
    if (replay_requested_ && !match_.terrain_undo.full) {
        replay_fade_.hold = ReplayHold::TO_BLACK;
        reload_due_ = true;
    }
}

void Engine::timing_report(std::vector<sim::Command>& commands) {
    if (match_.transient.active_teams.local <= 0) {
        timing_started_ = 0;
        return;
    }

    if (timing_started_ <= 0) {
        timing_base_ = options_.clock();
        timing_carry_ = 0;
        timing_missed_ = 0;
        timing_started_ = 1;
        return;
    }

    const std::uint64_t now = options_.clock();
    const auto elapsed = static_cast<std::int64_t>(now - timing_base_);
    const std::int64_t due = REPORT_TICKS - timing_carry_;
    if (static_cast<std::uint64_t>(elapsed) >= static_cast<std::uint64_t>(due)) {
        timing_carry_ = 0;
        std::uint32_t late = 0;

        if (elapsed < 0) {
            late = 0xFF;
        } else if (static_cast<std::uint64_t>(elapsed - due) >= REPORT_LONG) {
            late = (static_cast<std::uint32_t>(elapsed / 64) << 16) + static_cast<std::uint32_t>(REPORT_LONG);
        } else {
            late = static_cast<std::uint32_t>(elapsed - due);
            timing_carry_ = static_cast<std::int32_t>(late & 0x1F);
        }

        const std::uint32_t word = late + (static_cast<std::uint32_t>(timing_missed_) << 8) + REPORT_BASE;
        commands.push_back(sim::Command{
            .id = sim::TimingReport::ID, .payload = {static_cast<std::int32_t>(word), REPORT_SECOND_WORD}, .size = 8});
        timing_base_ = now;
        timing_missed_ = 0;
    }

    timing_started_ = 1;
}

void Engine::start_replay() {
    if (!snapshot_) {
        note("an instant replay with no snapshot");
        return;
    }

    // The landscape's undo puts back what it saved, and a full undo plays no
    // replay. Every edit since the snapshot saved its rectangle, so what it
    // saved is the snapshot's landscape there; with no undo since Space gave
    // it up, it holds nothing. Then the undo is armed again.
    if (match_.terrain_undo.full) {
        return;
    }

    if (match_.terrain_undo.armed) {
        match_.landscape = snapshot_landscape_;
    }

    snapshot_landscape_ = match_.landscape;
    match_.terrain_undo = {.armed = true};
    // The queue's head is saved at the first rewind and put back at the next;
    // its write is not.
    const bool again = match_.transient.sync.replaying != 0;
    if (again) {
        replay_next_ = replay_saved_;
        match_.transient.replay_log.read = replay_saved_read_;
    } else {
        replay_armed_frame_ = match_.data.frame.frame;
        replay_saved_ = 0;
        replay_next_ = 0;
        replay_saved_read_ = match_.transient.replay_log.read;
    }

    if (const auto error = sim::reload(match_, *snapshot_)) {
        note("a snapshot that does not read back");
        return;
    }

    match_.transient.lines = snapshot_lines_;

    if (!again) {
        replay_fade_ = {.amount = WHOLE_FADE, .hold = ReplayHold::FROM_BLACK};
    }

    match_.transient.sync.replaying = 1;
    reloaded_ = true;

    if (options_.after_reload) {
        options_.after_reload(match_);
    }

    // The new shots' loops in flight, once the old sounds are stopped.
    sim::restart_reloaded_sounds(match_, options_.observer);
}

bool Engine::menu_allowed() const {
    const sim::RoundEndQuery round = sim::round_end_query(match_);
    return !reload_due_ && match_.transient.sync.replaying == 0 && !round.seen_over && !round.decided &&
           round_end_.state() == sim::EndState::PLAYING;
}

MenuChoices Engine::menu_choices() const {
    const sim::RoundEndQuery round = sim::round_end_query(match_);
    if (round.seen_over) {
        return {};
    }

    // The menu offers either only while sudden death is neither on nor asked
    // for. The game also asks that one more flag of the engine's be clear, a
    // field the engine here doesn't keep.
    const sim::Settings& settings = match_.settings;
    const bool before_sudden_death = !round.sudden_death && !sudden_death_due_;
    return {.sudden_death =
                before_sudden_death && !settings.no_team_draw_after_delay && !settings.menu_without_sudden_death,
            .draw = before_sudden_death && !settings.menu_without_draw};
}

void Engine::menu_frame() {
    if (menu_ != EngineMenu::CLOSED && !menu_allowed()) {
        menu_ = EngineMenu::CLOSED;
    }
}

bool Engine::open_menu() {
    if (menu_ != EngineMenu::CLOSED) {
        return true;
    }

    if (!menu_allowed()) {
        return false;
    }

    menu_ = EngineMenu::MAIN;
    return true;
}

void Engine::close_menu() { menu_ = menu_ == EngineMenu::CONFIRM ? EngineMenu::MAIN : EngineMenu::CLOSED; }

void Engine::confirm_menu() {
    if (menu_ == EngineMenu::MAIN) {
        menu_ = EngineMenu::CONFIRM;
    }
}

bool Engine::force_sudden_death() {
    if (!menu_allowed() || !menu_choices().sudden_death) {
        return false;
    }

    sudden_death_due_ = true;
    menu_ = EngineMenu::CLOSED;
    return true;
}

bool Engine::draw_round() {
    if (!menu_allowed() || !menu_choices().draw) {
        return false;
    }

    if (session() != nullptr) {
        note("a network match's draw");
        return false;
    }

    // The end begins (the manager hears it), then the state is the draw's.
    round_end_.draw();
    sim::begin_round_end(match_, options_.observer);
    menu_ = EngineMenu::CLOSED;
    return true;
}

bool Engine::quit_round() {
    if (!menu_allowed()) {
        return false;
    }

    if (protocol::session::Session* const network = session()) {
        // With an event sink, the state, then the round's end sequence; the
        // manager hears nothing yet.
        round_end_.quit_online();
        quit_online(*network);
        menu_ = EngineMenu::CLOSED;
        return true;
    }

    // With no network, the state first, then the end.
    round_end_.quit();
    sim::begin_round_end(match_, options_.observer);
    menu_ = EngineMenu::CLOSED;
    return true;
}

void Engine::record_module_report() {
    if (!options_.module_report.empty()) {
        report(options_.module_report);
    }
}

// A report of this machine's player as command 112 {player, length, the
// bytes}, rounded up to whole words, recorded and, over a network from logic
// version 121, sent with the next frame. Shown first on this machine (the
// front end's). A report keeps the first 1024 bytes a blob carries.
void Engine::report(std::span<const std::uint8_t> bytes) {
    constexpr std::int32_t SENT_FROM = 121;

    if (bytes.size() > MOST_REPORT_BYTES) {
        note("a report past a blob's 1024 bytes");
        bytes = bytes.first(MOST_REPORT_BYTES);
    }

    const auto length = static_cast<std::int32_t>(bytes.size());
    sim::Command blob{.id = sim::MessageId::BLOB,
                      .payload = {match_.settings.local_player, length},
                      .size = length + MODULE_REPORT_HEADER};
    blob.payload.resize(static_cast<std::size_t>(blob.size + 3) / 4);
    // The bytes after the two words, in order (the payload's words are
    // little-endian, wh/sim/messages/payload.hh).
    std::memcpy(std::next(blob.payload.data(), 2), bytes.data(), bytes.size());

    if (session() != nullptr && match_.settings.logic_version >= SENT_FROM) {
        reports_.push_back(blob);
    }

    if (options_.records) {
        recorded_.push_back(std::move(blob));
    }
}

protocol::session::Session* Engine::session() const {
    const auto* network = std::get_if<NetworkSource>(&source_);
    return network != nullptr ? network->session : nullptr;
}

void Engine::finish() {
    // The engine's release: the recording ends with 22, the round's end state
    // and 0.
    if (options_.records) {
        recorded_.push_back(sim::Command{
            .id = sim::MessageId::MATCH_END, .payload = {std::to_underlying(round_end_.state()), 0}, .size = 8});
    }
}

void Engine::note(std::string_view part) {
    if (std::ranges::find(unported_, part) == unported_.end()) {
        unported_.push_back(part);
    }
}

}  // namespace wh::match_engine
