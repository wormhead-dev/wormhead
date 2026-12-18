// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::Engine -- the engine of a match around wh-sim's step: what
// WA.exe's match engine does between and around the steps, for a match this
// machine plays and for one played back. Its commands come from its source
// (CommandSource): this machine's keys (LiveSource), the keys and a network
// session's peers (NetworkSource, the session's event sink; network.hh says
// how its frames go), a .WAgame's stream (ReplaySteps) or a recording of a
// match WA.exe played (RecordedSteps). Each source's frame keeps its own order
// today; where they differ, the comments at Engine::frame say how.
//
// Each engine frame a playing match takes one step, whose commands the engine
// puts together first: the last sync point's checksum (command 8), the timing
// report (command 12), what message PRODUCE_INPUT has this machine's teams and the manager
// make (their input commands, then the manager's command 23), and the frame
// (command 2). The step's sync point may take the turn's snapshot: its image
// is kept for the instant replay, its checksum goes out with the next step,
// and the landscape and message board are kept to be put back.
//
// When the turn asks for its instant replay (wh::sim::ReplayRequested), and
// the landscape's undo is not full (wh::sim::TerrainUndo), the screen fades to
// black over the display's ticks; the next engine frame reloads the snapshot
// (wh::sim::reload, with the landscape and board put back) and the steps play
// the replay's log instead (the fast steps), without message PRODUCE_INPUT; Space then
// plays up to 51 a frame. A step's sync point ends the replay once its log is
// played.
//
// Once the manager has seen the round over, the engine sends it message ROUND_END_BEGINS
// and fades the screen to black at 1310 an engine frame; at a whole 1.0 it
// stops.
//
// Escape opens the engine's menu while it may be open; the engine takes no
// step while it is. Its choices end the round as a draw (end state 2) or a
// quit (1), as the round's own end does, or force sudden death: the next
// step's commands carry command 58 after the sync point's checksum. The menu's
// look, pointer and confirmation are the front end's, as WA.exe draws and runs
// them.
//
// With EngineOptions::records the engine keeps the commands its recording
// would write, which wh::match_engine::write_recording puts in a .WAgame.
//
// The engine takes no step while the window is minimised, and records no frame
// at all once the round ends as a quit or a draw.
//
// The chat line's lines join the recording as the engine dispatches them,
// before the frame's steps, and a recorded match takes no step while the line
// is open and its player is not away.
//
// Not yet WA.exe's: the fixed frame rate, whose blend also holds the steps,
// comes only from WA.exe's command line and is 0 for a match the front end
// starts.
#pragma once

#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/instant_replay.hh>
#include <wh/match_engine/network.hh>
#include <wh/match_engine/recorded_steps.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/state_stream.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::match_engine {

// This machine's part in each step: the keys and pointer as wh-controls's
// MatchInput reads them.
class LiveInput {
public:
    virtual ~LiveInput() = default;

    // Message PRODUCE_INPUT to the teams: this machine's teams' commands for the coming
    // step, in WA.exe's order.
    [[nodiscard]] virtual std::vector<sim::Command> produce(const sim::MatchState& match) = 0;

    // The key presses the step may ask for (the replay's R, Space): those
    // fields of sim::LocalInput; the engine sets the rest.
    [[nodiscard]] virtual sim::LocalInput keys(const sim::MatchState& match) = 0;

    // The placement queries produce() made (wh::controls::MatchInput::
    // take_probes), which the engine asks again of its match, as WA.exe's
    // producers ask them of it, before the step.
    [[nodiscard]] virtual std::vector<sim::PlacementProbe> probes() { return {}; }

protected:
    LiveInput() = default;
    LiveInput(const LiveInput&) = default;
    LiveInput(LiveInput&&) = default;
    LiveInput& operator=(const LiveInput&) = default;
    LiveInput& operator=(LiveInput&&) = default;
};

// The engine's menu, as WA.exe runs it each displayed frame.
enum class EngineMenu : std::uint8_t {
    CLOSED,   // 0: Escape opens it
    MAIN,     // 1: the menu's choices
    CONFIRM,  // 2: a choice waits to be confirmed
};

// What the menu offers besides quitting and minimising, with no network and no
// recording played.
struct MenuChoices {
    bool sudden_death = false;  // choice 0, "Force Sudden Death"
    bool draw = false;          // choice 1, "Draw This Round"

    friend bool operator==(const MenuChoices&, const MenuChoices&) = default;
};

// This machine's keys, which a live engine frame gives message PRODUCE_INPUT
// (Engine::frame(LiveInput&) names them for its frame).
struct LiveSource {
    LiveInput* input = nullptr;
};

// Where the engine's steps' commands come from.
using CommandSource = std::variant<LiveSource, ReplaySteps, RecordedSteps, NetworkSource>;

// An engine frame: the steps it took, and how it went.
struct EngineFrame {
    std::size_t steps = 0;
    FrameOutcome outcome = FrameOutcome::HELD;
};

class Engine {
public:
    // `match` as set up, before its first step; `start_checksum` its
    // checksum then (command 9's, wh::sim::match_checksum); its commands
    // from `source`.
    Engine(sim::MatchState match, std::uint32_t start_checksum, EngineOptions options = {},
           CommandSource source = LiveSource{});

    // A copy of the engine as it stands, on the heap, with `options` for its
    // own: what a replay player keeps to go back to (wh::player). Its source
    // plays on from the same place (a .WAgame's commands outlive it).
    [[nodiscard]] std::unique_ptr<Engine> checkpoint(EngineOptions options = {}) const;
    // The engine as `checkpoint` kept it, this engine's options kept: the
    // front end hears the steps from there on.
    void restore(const Engine& checkpoint);

    [[nodiscard]] sim::MatchState& match() { return match_; }

    [[nodiscard]] const sim::MatchState& match() const { return match_; }

    // One engine frame (the frame's record and its phase's work), its steps'
    // commands from the source:
    // - live: the steps it takes, none while the screen fades for the
    //   replay or once the engine has stopped; the round's end checked after
    //   them while the engine records its frames.
    // - a .WAgame: the stream's next step, or past its end a step of the
    //   engine's own, or in the round's end its frame held unless the queue
    //   brings one; the round's end checked after each frame. ENDED once the
    //   stream is played and the end has faded, or past the steps the
    //   engine takes after the stream.
    // - a recorded match: its next step at WA.exe's display ticks
    //   (RecordedSteps::frame); the round's end checked after each frame,
    //   without the manager's ROUND_END_BEGINS, which the recording's steps carry.
    // - over a network: the steps the network frame takes (network.hh),
    //   then the round's end; the menu and a minimised window hold none.
    // Once the engine has stopped, every frame is ENDED with no step.
    EngineFrame frame();
    // A live engine frame with `input` as this machine's keys; how many
    // steps it took. The engine's source must be live, or a network's. The
    // source keeps `input` as its keys, which frame() goes on giving the
    // steps: `input` must outlive the engine, or the next frame(input).
    std::size_t frame(LiveInput& input);

    [[nodiscard]] const CommandSource& source() const { return source_; }

    // One tick of the display: the replay's fade moves on, and the next step
    // tells the manager of the tick (message PRESENTATION).
    void display_tick();

    // A displayed frame ran `engine_frames` engine frames: those past the
    // first go into the next timing report (a 32-bit count that wraps).
    void display_frame(std::int32_t engine_frames) {
        if (engine_frames > 0) {
            timing_missed_ = static_cast<std::int32_t>(static_cast<std::uint32_t>(timing_missed_) +
                                                       static_cast<std::uint32_t>(engine_frames - 1));
        }
    }

    // R during the replay (wh::controls::ReplayAgain): the next engine frame
    // reloads the snapshot and plays the replay from its start.
    void replay_again() { reload_due_ = true; }

    // The window is minimised, or shown again (as the window's WM_SIZE says):
    // while it is, the engine takes no step.
    void suspend_display(bool suspended) { display_suspended_ = suspended; }

    // The chat line is open and its player not away: a recorded match takes no
    // step while it is.
    void hold_for_chat(bool held) { chat_holds_ = held; }

    // The chat line's lines of a displayed frame, as the engine dispatches its
    // queue of them (offline): up to the first command that is not a line,
    // each for everyone (a target below 0), a group (16 to 21), or from or to
    // this machine's player joins the recording while
    // the match records and no instant replay plays. The engine shows them on
    // the board and rings the phone: the front end's. Over a network the lines
    // wait for the next engine frame, which sends them.
    void chat(std::span<const sim::Command> lines);

    // The lines dispatched since the last take, which the front end shows:
    // this machine's as the engine takes them, or over a network as it sends
    // them, and the peers'.
    [[nodiscard]] std::vector<sim::Command> take_heard_lines() { return std::exchange(heard_lines_, {}); }

    // Over a network: what the engine waits on its peers for.
    [[nodiscard]] const NetworkWaits& network_waits() const { return network_; }

    // Under the realtime rule over a network: the parts and the steps taken
    // ahead.
    [[nodiscard]] const RealtimeLink& realtime_link() const { return realtime_; }

    // In the realtime rule's hidden move over a network: the move under way,
    // none outside one.
    [[nodiscard]] const std::optional<HiddenMove>& hidden_move() const { return hidden_; }

    // The merged steps of a hidden move are playing, one an engine frame.
    [[nodiscard]] bool hidden_playback() const { return hidden_playback_.has_value(); }

    // The steps that are the match's for good, with their keys, while the
    // engine keeps them (EngineOptions::keeps_steps).
    [[nodiscard]] const std::vector<KeptStep>& kept_steps() const { return kept_; }

    // On the host of a match in the battle royale's turns, keeping its
    // steps: `player`, gone from the session, comes back on `link` (network.hh).
    // Only at the start of a turn's move before its verdict: the player is
    // taken back into the session and sits the move out, and what its new
    // machine needs is given (Engine::rejoin). Nothing anywhere else, or for
    // a player not gone.
    [[nodiscard]] std::optional<RejoinPoint> take_back(std::size_t player, protocol::session::Link& link);

    // A machine rejoining a match from the host's RejoinPoint: `start` is the
    // match as set up on this machine before its first step, its steps taken
    // again from there with the host's keys; then the move the host took the
    // player back in, which it sits out, over `session` (set up from the
    // point's) with this machine's `input`.
    [[nodiscard]] static std::unique_ptr<Engine> rejoin(sim::MatchState start, const RejoinPoint& point,
                                                        EngineOptions options, protocol::session::Session& session,
                                                        LiveInput& input);

    // The match as the steps that are its for good leave it, the confirmed
    // view a front end may draw beside match()'s predicted one: under the
    // realtime rule, the match before the first step taken ahead, and in a
    // hidden move the shared match at the move's start; with none taken
    // ahead, and in any other match, match() itself.
    [[nodiscard]] const sim::MatchState& confirmed_match() const {
        if (hidden_) {
            return *hidden_->base;
        }

        return realtime_.ahead.empty() ? match_ : *realtime_.base;
    }

    // The menu may be open while no replay is due or playing, the round is
    // neither over nor decided, and it has not ended.
    [[nodiscard]] bool menu_allowed() const;

    [[nodiscard]] EngineMenu menu() const { return menu_; }

    [[nodiscard]] MenuChoices menu_choices() const;
    // Each displayed frame, before its engine frames: the menu closes once it
    // may not be open.
    void menu_frame();
    // Escape with the menu closed: false when it may not open, and the front
    // end plays sound 120.
    bool open_menu();
    // Escape in the menu closes it; in the confirmation it goes back.
    void close_menu();
    void confirm_menu();
    // The confirmed choices, each closing the menu; false when the menu does
    // not offer it.
    bool force_sudden_death();
    bool draw_round();
    bool quit_round();

    // The engine's phase of the round's end.
    [[nodiscard]] EnginePhase phase() const { return round_end_.phase(); }

    // How far the round's end has faded the screen, 16.16.
    [[nodiscard]] std::int32_t round_end_fade() const { return round_end_.fade(); }

    // How far the replay's fade has darkened the screen, 16.16; 1.0 at a live
    // match's start, 0 at a played one's.
    [[nodiscard]] std::int32_t replay_fade() const;
    // The frame the replay was armed at.
    [[nodiscard]] std::uint32_t replay_armed_frame() const;
    // The frame count, less the display's ticks: it counts the fast replay's
    // own ticks too, and not those the replay's fade held the engine through.
    [[nodiscard]] std::int32_t frame_count_offset() const;

    // The next engine frame reloads the turn's snapshot.
    [[nodiscard]] bool reload_due() const { return reload_due_; }

    [[nodiscard]] bool replaying() const { return match_.transient.sync.replaying != 0; }

    // The engine records the match (EngineOptions::records).
    [[nodiscard]] bool records() const { return options_.records; }

    // The checksum of the last sync point, and whether it still waits to go
    // out as command 8.
    [[nodiscard]] std::uint32_t sync_checksum() const { return sync_checksum_; }

    [[nodiscard]] bool sync_pending() const { return sync_pending_; }

    // The timing report's carry: the ticks the last report was late by, which
    // the next one is due earlier by.
    [[nodiscard]] std::int32_t timing_carry() const { return timing_carry_; }

    // The recording's queue: the commands since the last take, in the order a
    // .WAgame holds them (protocol::wagame::encode_body). The engine flushes
    // it at each step's start and on release.
    [[nodiscard]] std::vector<sim::Command> take_recorded() { return std::exchange(recorded_, {}); }

    // The match is over: the engine's release adds the recording's last
    // command.
    void finish();

    // What the engine leaves the front end once it stopped: the round's
    // results with its end state.
    [[nodiscard]] sim::RoundResults results() const { return sim::round_results(match_, round_end_.state()); }

    // What the engine reached that wh-match-engine does not do yet, once each.
    [[nodiscard]] const std::vector<std::string_view>& unported() const { return unported_; }

private:
    // Each source's engine frame (Engine::frame).
    EngineFrame live_frame(LiveInput& input);
    EngineFrame replay_frame(ReplaySteps& steps);
    EngineFrame recorded_frame(RecordedSteps& steps);
    EngineFrame network_frame(protocol::session::Session& session, LiveInput& input);
    // Over a network (network_frame.cpp): ProcessTeamTurnActions and its
    // parts.
    std::size_t team_turn_actions(protocol::session::Session& session, LiveInput& input);
    void send_start_checksum(protocol::session::Session& session);
    void take_control_commands(protocol::session::Session& session);
    void take_control(protocol::session::Session& session, std::size_t peer);
    // Whether the player's queue reached its frame.
    bool take_active_commands(protocol::session::Session& session, std::size_t player, std::deque<sim::Command>& into);
    [[nodiscard]] bool backlog_holds(protocol::session::Session& session);
    [[nodiscard]] bool connecting_holds(protocol::session::Session& session);
    void wait_for_start_checksums(protocol::session::Session& session);
    void send_chat(protocol::session::Session& session);
    // Under the realtime rule (realtime_frame.cpp).
    void wait_for_step(protocol::session::Session& session, std::size_t player);
    void realtime_transitions(protocol::session::Session& session);
    void pass_stale_parts(protocol::session::Session& session);
    std::size_t realtime_actions(protocol::session::Session& session, LiveInput& input);
    [[nodiscard]] std::vector<sim::Command> own_part(protocol::session::Session& session, LiveInput& input);
    void send_own_part(protocol::session::Session& session, LiveInput& input);
    void send_part(protocol::session::Session& session, const RealtimePart& part);
    [[nodiscard]] std::vector<RealtimePart> take_parts(protocol::session::Session& session, std::size_t peer);
    void measure(std::size_t peer, std::uint32_t sent_at, std::int8_t their_lead);
    [[nodiscard]] bool sync_holds(std::uint32_t players, std::size_t peers);
    [[nodiscard]] bool next_is_part(protocol::session::Session& session, std::size_t peer);
    void came(std::size_t peer, RealtimePart part, std::optional<std::size_t>& wrong);
    [[nodiscard]] RealtimePart quit_part(std::size_t peer);
    // A gone player's part: empty in the battle royale's turns, whose
    // verdicts give its surrender; a quit otherwise.
    [[nodiscard]] RealtimePart gone_part(std::size_t peer);
    // A step for good, kept for a player who rejoins.
    void keep(std::span<const sim::Command> commands, const sim::LocalInput& input);
    // A kept step of the host's taken again on a rejoining machine, as the
    // host took it: recorded, told to the front end, no observer.
    void take_kept(const KeptStep& step);
    // On the host, each frame: the frames each player has been gone.
    void count_away(const protocol::session::Session& session);
    void take_again(protocol::session::Session& session, std::size_t from);
    void confirm(protocol::session::Session& session, const std::array<RealtimePart, NETWORK_PEERS>& parts,
                 const sim::MatchState& after);
    // In the rule's hidden move (realtime_frame.cpp).
    std::size_t hidden_actions(protocol::session::Session& session, LiveInput& input);
    void commit(protocol::session::Session& session, HiddenMove& move);
    void take_hidden(protocol::session::Session& session, HiddenMove& move);
    void hear_hidden(protocol::session::Session& session, std::size_t peer, std::uint8_t kind,
                     std::span<const std::uint8_t> bytes, HiddenMove& move);
    void hear_reveal(std::size_t peer, std::span<const std::uint8_t> bytes, HiddenMove& move);
    void send_reveal(protocol::session::Session& session, HiddenMove& move);
    void judge(protocol::session::Session& session, HiddenMove& move);
    void send_blob(protocol::session::Session& session, std::span<const std::uint8_t> bytes);

    struct HiddenPlayback {
        std::array<std::optional<HiddenScript>, NETWORK_PEERS> scripts{};
        std::vector<sim::LocalInput> inputs;
        std::uint32_t players = 0;
        std::size_t index = 0;
    };

    std::size_t begin_hidden_playback();
    std::size_t hidden_playback_step();
    void finish_hidden_playback();
    [[nodiscard]] std::uint32_t players_in(const protocol::session::Session& session) const;
    std::size_t quit_absent_team();
    std::size_t step_from_queue(protocol::session::Session& session, LiveInput& input);
    void check_sync(protocol::session::Session& session, std::optional<std::size_t>& ends_after);
    void report(std::span<const std::uint8_t> bytes);
    void send_reports(protocol::session::Session& session);
    void begin_round_end_wait(protocol::session::Session& session);
    void round_end_wait(protocol::session::Session& session);
    [[nodiscard]] bool sent_all(protocol::session::Session& session) const;
    void quit_online(protocol::session::Session& session);
    void round_end_leave(protocol::session::Session& session);
    void hear_line(const sim::Command& line);
    void send(protocol::session::Session& session, std::span<const sim::Command> commands);
    void record(sim::Command command);
    [[nodiscard]] sim::SessionPeers peers_of(const protocol::session::Session& session) const;
    [[nodiscard]] sim::SessionPeers producing_peers(const protocol::session::Session& session) const;
    // A played step: told before and after, through the observer.
    void play(std::span<const sim::Command> commands, bool recorded, sim::LocalInput input,
              ReplaySteps* steps = nullptr);
    void mark(std::string_view call) const;
    // The steps of an engine frame (AdvanceMatchCommandStream).
    std::size_t advance(LiveInput& input);
    std::size_t live_step(LiveInput& input);
    // CommitChecksumSyncFrame: the commands of this machine's next step.
    [[nodiscard]] std::vector<sim::Command> commit_step(LiveInput& input, const sim::SessionPeers& peers);
    std::size_t replay_steps(LiveInput& input);
    // The commands it took.
    std::size_t take_step(std::span<const sim::Command> commands, sim::LocalInput input, bool replay,
                          bool consume_ticks = true);
    // A step taken again, quietly: no observer, no after_step; its recorded
    // commands and its events kept.
    void retake_step(std::span<const sim::Command> commands, const sim::LocalInput& input,
                     std::vector<sim::Command>* recorded, std::vector<sim::MatchEvent>* events);
    void after_sync_point();

    // The steps' commands go to the recording (PushStatusUpdateEvent's
    // +0x491 and +0x98AC).
    [[nodiscard]] bool recording() const { return options_.records && match_.transient.sync.replaying == 0; }

    void timing_report(std::vector<sim::Command>& commands);
    void start_replay();
    void record_module_report();
    [[nodiscard]] protocol::session::Session* session() const;
    void note(std::string_view part);

    sim::MatchState match_;
    EngineOptions options_;
    CommandSource source_;
    std::uint32_t start_checksum_ = 0;
    // The last sync point's frame and checksum, and whether they wait to go
    // out.
    std::uint32_t sync_frame_ = 0;
    std::uint32_t sync_checksum_ = 0;
    bool sync_pending_ = false;
    // The turn's snapshot, the landscape and message board kept with it.
    std::optional<sim::StateImage> snapshot_;
    sim::Landscape snapshot_landscape_;
    sim::LineQueue snapshot_lines_;
    // The timing report's clock.
    std::uint64_t timing_base_ = 0;
    std::int32_t timing_started_ = 0;
    std::int32_t timing_carry_ = 0;
    std::int32_t timing_missed_ = 0;
    // The replay and where its log is played up to.
    bool reload_due_ = false;
    ReplayFade replay_fade_{.amount = WHOLE_FADE};
    std::uint32_t replay_armed_frame_ = 0;
    std::int32_t frames_held_ = 0;
    std::int32_t fast_ticks_ = 0;
    std::size_t replay_next_ = 0;
    std::size_t replay_saved_ = 0;
    std::int32_t replay_saved_read_ = 0;
    bool reloaded_ = false;
    bool snapshot_taken_ = false;
    // The keys the last step was taken with, and where its recorded
    // commands go when not the recording's queue and its events are kept
    // (a step taken ahead).
    sim::LocalInput last_input_;
    std::vector<sim::Command>* record_into_ = nullptr;
    std::vector<sim::MatchEvent>* events_into_ = nullptr;
    // The display's ticks since the last step (message PRESENTATION).
    std::int32_t ticks_ = 0;
    // The round's end.
    RoundEnd round_end_;
    // The window is minimised.
    bool display_suspended_ = false;
    // The chat line holds the steps of a recorded match.
    bool chat_holds_ = false;
    // The menu and its sudden death waiting to go out.
    EngineMenu menu_ = EngineMenu::CLOSED;
    bool sudden_death_due_ = false;
    std::vector<sim::Command> recorded_;
    // The step's events the engine listens to.
    bool replay_requested_ = false;
    // Over a network: the waits, the step's queue, the reports that go out
    // with the next frame, this machine's chat lines waiting for the frame
    NetworkWaits network_;
    std::deque<sim::Command> step_queue_;
    std::vector<sim::Command> reports_;
    std::vector<sim::Command> pending_lines_;
    std::vector<sim::Command> heard_lines_;
    RealtimeLink realtime_;
    std::optional<HiddenMove> hidden_;
    // The merged steps of a hidden move, one an engine frame: the shared
    // match plays them as the turn's replay.
    std::optional<HiddenPlayback> hidden_playback_;
    // The frame after the one the last hidden move this machine took the
    // merged steps of began at: the blobs of moves before it are passed over.
    std::uint32_t hidden_from_ = 0;
    // The steps for good, with their keys (EngineOptions::keeps_steps), and
    // on the host the frames each player has been gone from the session.
    std::vector<KeptStep> kept_;
    std::array<std::int32_t, NETWORK_PEERS> away_{};
    // On the host: the players who reported their quit (command 13's 1).
    std::uint32_t quits_ = 0;
    std::vector<std::string_view> unported_;
};

}  // namespace wh::match_engine
