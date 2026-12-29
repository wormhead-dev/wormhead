// SPDX-License-Identifier: GPL-3.0-or-later
// The match as it plays: its engine, the world it is shown in, this machine's
// keys, its sound and its clock, and a displayed frame of a match this machine
// plays or of a recording. Match (wh/game/match/match.hh) sets it up and is
// its public face.
#pragma once

#include <match/chat_host.hh>
#include <match/engine_timing.hh>
#include <match/escape_menu.hh>
#include <match/frame_slew.hh>
#include <match/live_keys.hh>
#include <match/match_sound_load.hh>
#include <match/sound_hooks.hh>
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_codec.hh>
#include <rounds/round_log.hh>
#include <rounds/round_playback.hh>
#include <rounds/team_controls.hh>
#include <world/match_world.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/text/language.hh>
#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/director/listener.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/edge_model.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/chat_setup.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/events/control.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/load_progress.hh>
#include <wh/match_engine/replay_checks.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/math/fixed.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/teams/teams_seen.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_blocker.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/volume.hh>
#include <wh/utils/windows_1252.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

struct MatchPlay {
    // A recording's match, its commands from the recording.
    MatchPlay(std::vector<protocol::wagame::RecordedCommand>&& recorded, sim::MatchState&& state,
              const sim::SettingsBlock& set_up_with, std::uint32_t first_checksum, bool runs_frames,
              const std::filesystem::path& game_folder, std::vector<std::uint8_t>&& land,
              std::shared_ptr<sound::MatchSound>&& heard_with, const controls::BindingSet& bindings);

    // A match this machine plays, its commands from its keys, and over a
    // network from the peers of `round` too.
    MatchPlay(sim::MatchState&& state, const sim::SettingsBlock& set_up_with, std::uint32_t first_checksum,
              const std::filesystem::path& game_folder, std::vector<std::uint8_t>&& land,
              std::shared_ptr<sound::MatchSound>&& heard_with, const controls::BindingSet& bindings,
              std::optional<RoundLog>&& round_log, std::unique_ptr<OnlinePlay> round = nullptr);

    // The engine is made before the world: what it tells reaches the world
    // once the match is shown. This machine's input hears it first, as
    // WA.exe's team handler does before the screen, and the sound last.
    class Heard final : public sim::MatchObserver {
    public:
        explicit Heard(controls::MatchInput* input) : input_(input) {}

        void on_event(const sim::MatchEvent& event) noexcept override {
            if (input_ != nullptr) {
                input_->on_event(event);
            }

            if (extra != nullptr) {
                extra->on_event(event);
            }

            if (world != nullptr) {
                world->on_event(event);
            }

            if (sound != nullptr) {
                sound->on_event(event);
            }
        }

        MatchWorld* world = nullptr;
        // None once the match has ended.
        sound::MatchSound* sound = nullptr;
        // The play-out's recorded controls, when one runs.
        sim::MatchObserver* extra = nullptr;

    private:
        controls::MatchInput* input_;
    };

    match_engine::CommandSource live_source();

    match_engine::EngineOptions told();

    // The pointer's motion that moves the camera at rest: WA's, faster than its
    // camera unlock speed (CameraUnlockMouseSpeed), but any a gamepad's stick
    // made.
    [[nodiscard]] static std::int32_t pan_threshold(const controls::Devices& devices);
    // The timing report's clock, which counts 64ths of a second, at `ms` of the
    // app's time.
    [[nodiscard]] static std::uint64_t clock_ticks(std::uint64_t ms);

    void check(const sim::MatchState& state, std::span<const match_engine::FedCommand> fed);
    void tick_display(std::size_t ticks);
    // What the view's display ticks queued (an ember's sizzle) joins the
    // next step's own sounds, as WA's message PRESENTATION queues it.
    void hear_view();
    // The round's end fades the sound out, as WA hears the fade before the
    // frame's upkeep and as each engine frame begins.
    void hear_fade();
    // After the frame's engine frames: once the match has ended its sound
    // stops, and is heard no more.
    void follow_end();
    void stop_sound();
    // A frame shown of a match this machine plays: the keys pressed since the
    // last, and what they ask of the screen.
    void read_keys(controls::Devices& devices);
    // A frame shown of a recording: the keys pressed since the last steer its
    // playback and the screen.
    void read_playback_keys(controls::Devices& devices);
    // What a key asks of the screen: the camera moved, a mode of the screen
    // changed.
    void show_action(const controls::LocalAction& action);

    // A displayed frame's engine frames, as many as the timing makes due, each
    // after the sound's fade, until the real time they took passes what the
    // game allows: the number run.
    template <typename EngineFrame>
    [[nodiscard]] std::size_t run_frames(EngineFrame engine_frame) {
        const std::uint64_t allowed_ns = timing.allowance_ns(clock.passed_ms());
        const std::uint64_t started_ns = sdl::ticks_ns();
        const std::size_t due = timing.frames(clock.passed_ms());
        std::size_t taken = 0;
        while (taken < due && !end) {
            hear_fade();
            engine_frame();
            ++taken;
            if (sdl::ticks_ns() - started_ns > allowed_ns) {
                break;
            }
        }

        return taken;
    }

    // A displayed frame's stage steps, as many as the stage clock makes due,
    // each after the sound's fade, until the real time they took passes what
    // the game allows: the number run.
    template <typename StageFrame>
    [[nodiscard]] std::size_t run_stage_frames(StageFrame stage_frame) {
        const std::uint64_t allowed_ns = stage_timing.allowance_ns(stage_clock.passed_ms());
        const std::uint64_t started_ns = sdl::ticks_ns();
        const std::size_t due = stage_timing.frames(stage_clock.passed_ms());
        std::size_t taken = 0;
        while (taken < due && !stage->over() && stage->engine().phase() != match_engine::EnginePhase::STOPPED) {
            stage_frame();
            ++taken;
            if (sdl::ticks_ns() - started_ns > allowed_ns) {
                break;
            }
        }

        return taken;
    }

    // The chat lines the engine dispatched since the last frame, shown.
    void show_chat_lines();
    // A recording's engine frames of a displayed frame: as run_frames runs
    // them, or played fast.
    void playback_frames();
    // Whether a recording plays fast and silent: to its end once Space was
    // pressed, or to the mark.
    [[nodiscard]] bool fast() const;
    // A frame of the Escape menu: what it asks of the engine is done, and
    // what it asks of the app is kept until the app takes it.
    void follow_escape_menu(controls::Devices& devices);
    void close_escape_menu();
    void frame();
    void live_frame(controls::Devices& devices);
    // The private recording stage's frame and the play-out's frame.
    void advance_stage(std::uint64_t now, controls::Devices& devices);
    void advance_play_out(std::uint64_t now, controls::Devices& devices);
    // A round's play-out starts on the real match: `inputs` played together
    // from the round's start, in the order of teams `round` gives, with each
    // team's kept controls. The clock and its timing start over, so the time
    // the round took to come gives no frames to catch up.
    void begin_play_out(const RoundInputs& inputs, std::size_t round);
    // An online round's play-out: begin_play_out with what its session
    // closed the round with, after the players who left are taken out.
    void start_online_play_out(const protocol::session::RoundResult& result);
    // Compares what each peer's match was as it recorded with this one.
    void check_peers_match(const protocol::session::RoundResult& result);

    // Whether the match waits between its rounds, each opened by a command.
    [[nodiscard]] bool gated() const { return sim::rounds_gated(engine.match()); }

    void end_play_out();
    void stage_tick_display(std::size_t ticks);
    // Whether the match ends where the sim did a step it doesn't do yet.
    [[nodiscard]] bool stops_unported();
    // Once a match, what wh-controls doesn't do yet.
    void warn_of_unported(std::span<const std::string_view> unported);
    [[nodiscard]] FrameTimes times() const;
    // The world shown, `width` by `height` with `look`, drawn with the
    // resources.
    void show_world(std::int32_t width, std::int32_t height, const MatchLook& look);

    // The engine reads a recording's steps from here, so this comes first and
    // goes last.
    std::vector<protocol::wagame::RecordedCommand> commands;
    // A recording's start, which R plays it again from (WA.exe reloads the
    // start state the engine keeps): the state as set up, its first checksum,
    // and whether its engine runs frames; and the bindings it was loaded with.
    std::unique_ptr<const sim::MatchState> start;
    std::uint32_t start_checksum = 0;
    bool engine_frames = false;
    controls::BindingSet bindings_kept;
    sim::SettingsBlock settings;
    filesystem::GameFolder folder;
    // The land's file as the set-up built it, until the resources take it.
    std::vector<std::uint8_t> land_dat;
    // What the match is heard with, which the app's sound plays too.
    std::shared_ptr<sound::MatchSound> sound;
    // The round's play-out, when active (declared before heard and engine so
    // heard.extra stays valid until the engine is destroyed).
    std::unique_ptr<RoundPlayback> playback;
    // Each team's controls as the last play-out left them, which the next
    // round's recording and play-out go on from.
    TeamControls team_controls;
    // The request an online round's sound is still to be loaded for
    // (load_sound).
    std::optional<sim::setup::MatchRequest> unheard;
    // This machine's keys, in a match it plays.
    std::unique_ptr<LiveKeys> keys;
    // This machine's keys while a recording plays.
    std::unique_ptr<controls::MatchInput> watching;
    // The engine frames each displayed frame runs, at the speed a
    // recording's keys set.
    EngineTiming timing;
    EngineTiming stage_timing;
    // What the chat line is measured in, once the match is shown.
    std::unique_ptr<ScreenChatHost> chat_host;
    // The frame M marked, which a restart plays fast to; 0 for none. Space
    // asked to play fast to the end.
    std::uint32_t mark = 0;
    bool skipping = false;
    // R asked for the recording from its start.
    bool restart_asked = false;

    // What the match was shown with, and the pictures' sizes last set,
    // which a restart shows it with again.
    struct Shown {
        std::int32_t width = 0;
        std::int32_t height = 0;
        MatchLook look;
    };

    std::optional<Shown> shown;
    std::optional<PictureSizes> sizes;
    // The camera a restart puts back (the engine's saved copy), once a restart
    // was asked while this machine looked around freely; until then the
    // start's.
    std::optional<MatchWorld::KeptCamera> restart_camera;
    // An online round's session, which outlives the engine that plays over
    // it until the round is finished.
    std::unique_ptr<OnlinePlay> online;
    // The round's recording, until it is saved.
    std::optional<RoundLog> log;

    // An offline round as it was launched, for counting it once it is over:
    // its request, its pre-match as the land left it, and a library map's name.
    struct OfflineRound {
        sim::setup::MatchRequest request;
        std::unique_ptr<const sim::setup::PreMatch> launched;
        std::optional<std::string> named_map;
    };

    // An offline round's request and pre-match, until the round is counted.
    std::optional<OfflineRound> offline;
    Heard heard;
    // A recording's checksums against the match's, as WA.exe checks them.
    std::optional<match_engine::ReplayChecks> checks;
    match_engine::Engine engine;
    FrameClock clock;
    // The app's time of the last frame, which the timing report reads.
    std::uint64_t now_ms = 0;
    std::size_t steps = 0;
    // The step that took the recording's last command; the engine plays on
    // past it, as WA.exe does.
    std::optional<std::size_t> recording_steps;
    std::optional<MatchEnd> end;
    bool play_out_finished = false;
    sim::SessionPeers online_peers;
    std::vector<protocol::session::RoundFault> last_round_faults;
    std::optional<std::uint32_t> last_round_faults_round;
    bool last_round_left_out = false;
    // The peers whose match was not this one at the last round's start.
    std::vector<std::uint8_t> parted_peers;
    // What wh-controls doesn't do yet was warned of.
    bool input_warned = false;
    bool minimized = false;
    // The Escape menu, and what it asked of the app since the app last took
    // it.
    EscapeMenu escape_menu;
    bool minimise_asked = false;
    std::optional<std::int32_t> volume_asked;

    // What the shown match is drawn with; the world last, which reads the rest.
    DrawBackend backend = DrawBackend::SDL;
    std::unique_ptr<MatchResources> resources;
    std::unique_ptr<MatchWorld> world;
    // WORMHEAD's own line the world shows (Match::show_wormhead_phase).
    std::string wormhead_phase;
    // The display's ticks so far, and the same by the app's time, 16.16.
    std::uint32_t ticks_shown = 0;
    std::uint32_t time_shown = 0;
    // The recording stage's own clock and display ticks, so the real match's
    // display timing stays as it was before the stage.
    std::uint64_t stage_now_ms = 0;
    FrameClock stage_clock;
    std::uint32_t stage_ticks_shown = 0;
    std::uint32_t stage_time_shown = 0;
    // Declared after resources, world, settings and stage timing so the stage
    // is always destroyed before anything it borrows.
    std::unique_ptr<RecordingStage> stage;
};

}  // namespace wh::game
