// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/match.hh>

#include <match/chat_host.hh>
#include <match/engine_timing.hh>
#include <match/escape_menu.hh>
#include <match/frame_slew.hh>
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

namespace {

namespace wagame = protocol::wagame;

constexpr char FIRST_PRINTABLE = ' ';
constexpr char LAST_PRINTABLE = '~';
// The timing report's clock counts 64ths of a second.
constexpr std::uint64_t CLOCK_TICKS_A_SECOND = 64;
constexpr std::uint64_t MS_A_SECOND = 1000;

std::optional<std::vector<std::uint8_t>> read_bytes(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }

    const std::string text(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>{});
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char unit) { return static_cast<std::uint8_t>(unit); });
    return bytes;
}

// The log's text for WA's bytes: up to the first NUL, with a '?' for each
// byte outside printable ASCII.
std::string printable(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) {
        const auto unit = static_cast<char>(byte);
        if (unit == '\0') {
            break;
        }

        text.push_back(unit >= FIRST_PRINTABLE && unit <= LAST_PRINTABLE ? unit : '?');
    }

    return text;
}

std::span<const std::uint8_t> name_bytes(const wagame::RawName& name) { return name; }

template <std::size_t MAX>
std::span<const std::uint8_t> name_bytes(const wagame::CountedString<MAX>& name) {
    return name.bytes;
}

// The sound of the match `request` set up with `settings`, from the game's
// files in `folder`, its loading told to `steps`: the total of the steps
// WA.exe's loading screen counts first, the sound once it is loaded.
std::shared_ptr<sound::MatchSound> sound_loaded(const sim::setup::MatchRequest& request,
                                                const sim::SettingsBlock& settings,
                                                const filesystem::GameFolder& folder, const MatchLoadSteps& steps) {
    if (steps.set_up) {
        steps.set_up(match_engine::LoadProgress::total_steps(true, settings.team_count));
    }

    auto sound = load_match_sound(request, folder, steps.step);
    if (sound && steps.heard) {
        steps.heard(sound);
    }

    return sound;
}

std::string team_names(const wagame::Header& header) {
    std::string names;
    for (const auto& team : header.teams) {
        if (!team) {
            continue;
        }

        if (!names.empty()) {
            names += ", ";
        }

        names += std::visit([](const auto& name) { return printable(name_bytes(name)); }, team->name);
    }

    return names;
}

// The maps a replay's land is built from: a theme file's, one by name, or a
// seeded one.
std::string map_text(const sim::setup::MatchRequest::MapRequest& map) {
    if (sim::theme_file(map.descriptor_kind)) {
        return "a theme file's map";
    }

    if (map.descriptor_kind == sim::MapKind::NAMED) {
        return std::format("the map {}", printable(map.name));
    }

    return std::format("a map seeded with {}", map.seed);
}

std::string joined(std::span<const std::string_view> parts) {
    std::string text;
    for (const std::string_view part : parts) {
        if (!text.empty()) {
            text += ", ";
        }

        text += part;
    }

    return text;
}

std::string parting(const match_engine::Divergence& parted) {
    using Kind = match_engine::Divergence::Kind;
    switch (parted.kind) {
    case Kind::START_CHECKSUM:
        return std::format("it sets up with checksum {:08X}, the recording's is {:08X}", parted.ours, parted.recorded);
    case Kind::SYNC_CHECKSUM:
        return std::format("its checksum is {:08X}, the recording's is {:08X}", parted.ours, parted.recorded);
    case Kind::START_MISSING:
        return std::format("the recording plays command {} before its start is checked", parted.recorded);
    case Kind::SYNC_MISSING:
        return std::format("the match took a sync point the recording doesn't check (command {} came first)",
                           parted.recorded);
    case Kind::NO_SYNC_POINT:
        break;
    }

    return "the recording checks a point the match didn't reach";
}

// The player's words for a set-up that stopped on its WORMHEAD rules, which
// say more than a generic failure; the log keeps the stop's own detail.
std::string setup_failure_text(const sim::setup::SetupStop& stop, std::string_view fallback) {
    switch (stop.blocker) {
    case sim::setup::SetupBlocker::UNREADABLE_RULES:
        return "the WORMHEAD rules don't read";
    case sim::setup::SetupBlocker::UNPLAYABLE_RULES:
        return "WORMHEAD doesn't play these rules yet";
    default:
        return std::string(fallback);
    }
}

// WA's offline screen's choices for the match (LiveChoices): a map of the map
// library by name, with the seed picked for it as the rolling seed; else a map
// file, as data\current.thm holds it. A seeded or generated map goes as a
// generated map's file.
match_setup::LiveChoices live_choices(const LocalChoices& local) {
    match_setup::LiveChoices choices;
    std::ranges::copy(local.scheme.bytes(), choices.scheme.begin());
    choices.builtin_scheme = static_cast<std::int8_t>(local.scheme.builtin());
    choices.teams.assign(local.teams.teams().begin(), local.teams.teams().end());
    choices.rolling_seed = local.rolling_seed;
    choices.wormhead_rules = local.wormhead_rules;
    if (const auto* library = std::get_if<LibraryMap>(&local.map)) {
        choices.named_map = library->name;
        choices.rolling_seed = library->seed;
    } else if (const auto* file = std::get_if<MapFile>(&local.map)) {
        choices.map_thm = file->thm;
    } else {
        choices.map_thm = assets::write_generated_thm(map_header(local.map).value());
    }

    return choices;
}

// The map block WA.exe writes first in a round's recording: a map of WA's list
// by its name and seed, else `thm`, the map's data\current.thm as it is.
std::vector<std::uint8_t> map_block(const sim::setup::MatchRequest::MapRequest& map, std::vector<std::uint8_t>&& thm) {
    return map.descriptor_kind == sim::MapKind{} ? std::move(thm) : match_setup::recorded_map_block(map);
}

// The match's map, for the log.
std::string local_map_text(const MatchMapSource& map) {
    if (const auto* library = std::get_if<LibraryMap>(&map)) {
        return std::format("the library's map {} seeded with {}", library->name, library->seed);
    }

    if (std::holds_alternative<MapFile>(map)) {
        return "a map file";
    }

    return std::format("the map seeded with {}", map_header(map).value().seed);
}

// The pointer's motion that moves the camera at rest: WA's, faster than its
// camera unlock speed (CameraUnlockMouseSpeed), but any a gamepad's stick
// made, whose few pixels a frame, on a fast screen or zoomed in, never are
// as fast. A mouse's motion in a frame the stick moved the pointer too goes
// with it. A camera that may not move (camera_rest below 0) stays put.
std::int32_t pan_threshold(const controls::Devices& devices) {
    return devices.steered() ? 0 : controls::camera_unlock_threshold(controls::DEFAULT_CAMERA_UNLOCK_SPEED);
}

// The match's chat set-up for a screen `screen_height` rows tall: the
// participants, this machine's player, and the allied markers and groups the
// alliances give it. The F-keys are ordered for a network match alone here: a
// recording plays no chat line.
void set_up_chat(controls::ChatLine& chat, const sim::SettingsBlock& settings, bool online,
                 std::int32_t screen_height) {
    const std::vector<std::string> names = renderer::match_view::chat_names(settings);
    const std::vector<std::string_view> named(names.begin(), names.end());
    const renderer::match_view::TeamsSeen seen = renderer::match_view::teams_seen(settings);
    controls::set_up_chat(chat, {},
                          {.names = named,
                           .local = settings.local_player,
                           .ordered = online,
                           .markers = seen.allied_markers,
                           .groups = seen.local_mask},
                          screen_height);
}

// The player's keys and buttons for watching a recording, but the chat
// line's: a recording has no line to type in.
controls::BindingSet watching_bindings(const controls::BindingSet& player) {
    controls::BindingSet bindings = player;
    bindings.bind(controls::Action::OPEN_CHAT, {});
    return bindings;
}

// The input of the steps nobody plays: who is there, and no commands.
class NobodyPlays final : public match_engine::LiveInput {
public:
    explicit NobodyPlays(const sim::SessionPeers& peers) : peers_(peers) {}

    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override {
        sim::LocalInput input;
        input.peers = peers_;
        return input;
    }

    [[nodiscard]] sim::SessionPeers peers() const override { return peers_; }

private:
    sim::SessionPeers peers_;
};

// This machine's part in each step of a match it plays: the teams' commands
// and the key presses the step asks for, as wh-controls reads them from the
// frame's devices (match_engine::LiveInput).
struct LiveKeys final : match_engine::LiveInput {
    // The open weapon panel's lit cell follows the panel's controls, the
    // gamepad's D-pad at first, which pick the weapon there and close the
    // panel, as well as the pointer moving over it and clicking. The
    // pointer's buttons are where the player put them, the mouse's too.
    explicit LiveKeys(const controls::BindingSet& bindings)
        : input(controls::ActionReader(controls::EdgeModel::WA, bindings)) {
        input.set_own_panel(true);
        input.set_mouse_bound(true);
    }

    std::vector<sim::Command> produce(const sim::MatchState& match) override { return input.produce(match, *devices); }

    sim::LocalInput keys(const sim::MatchState& match) override { return input.local_input(match, *devices); }

    std::vector<sim::PlacementProbe> probes() override { return input.take_probes(); }

    controls::MatchInput input;
    // The devices of the frame the steps are taken in.
    controls::Devices* devices = nullptr;
};

// An offline round as it was launched, for counting it once it is over:
// its request, its pre-match as the land left it, and a library map's name.
struct OfflineRound {
    sim::setup::MatchRequest request;
    std::unique_ptr<const sim::setup::PreMatch> launched;
    std::optional<std::string> named_map;
};

}  // namespace

struct Match::Playing {
    // A recording's match, its commands from the recording.
    Playing(std::vector<wagame::RecordedCommand>&& recorded, sim::MatchState&& state,
            const sim::SettingsBlock& set_up_with, std::uint32_t first_checksum, bool runs_frames,
            const std::filesystem::path& game_folder, std::vector<std::uint8_t>&& land,
            std::shared_ptr<sound::MatchSound>&& heard_with, const controls::BindingSet& bindings)
        : commands(std::move(recorded))
        , start_checksum(first_checksum)
        , engine_frames(runs_frames)
        , bindings_kept(bindings)
        , settings(set_up_with)
        , folder(game_folder)
        , land_dat(std::move(land))
        , sound(std::move(heard_with))
        , watching(std::make_unique<controls::MatchInput>(
              controls::ActionReader(controls::EdgeModel::WA, watching_bindings(bindings))))
        , timing(state.frame_time_scale)
        , stage_timing(state.frame_time_scale)
        , heard(nullptr)
        , checks(std::in_place, first_checksum)
        , engine(std::move(state), first_checksum, told(), match_engine::ReplaySteps(commands, runs_frames)) {
        heard.sound = sound.get();
    }

    // A match this machine plays, its commands from its keys, and over a
    // network from the peers of `round` too.
    Playing(sim::MatchState&& state, const sim::SettingsBlock& set_up_with, std::uint32_t first_checksum,
            const std::filesystem::path& game_folder, std::vector<std::uint8_t>&& land,
            std::shared_ptr<sound::MatchSound>&& heard_with, const controls::BindingSet& bindings,
            std::optional<RoundLog>&& round_log, std::unique_ptr<OnlinePlay> round = nullptr)
        : settings(set_up_with)
        , folder(game_folder)
        , land_dat(std::move(land))
        , sound(std::move(heard_with))
        , keys(std::make_unique<LiveKeys>(bindings))
        , timing(state.frame_time_scale)
        , stage_timing(state.frame_time_scale)
        , online(std::move(round))
        , log(std::move(round_log))
        , heard(&keys->input)
        , engine(std::move(state), first_checksum, told(), live_source()) {
        heard.sound = sound.get();
    }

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

    match_engine::CommandSource live_source() {
        if (online && !online->simultaneous()) {
            return match_engine::NetworkSource{.session = &online->session(), .input = keys.get()};
        }

        return match_engine::LiveSource{.input = keys.get()};
    }

    match_engine::EngineOptions told() {
        match_engine::EngineOptions options{
            .clock = [this] { return now_ms * CLOCK_TICKS_A_SECOND / MS_A_SECOND; },
            .observer = &heard,
            .after_step =
                [this](const sim::MatchState& state, const match_engine::TakenStep& step) {
                    // After the parting nothing is checked.
                    if (checks && !checks->divergence()) {
                        checks->stepped(state, step);
                    }

                    if (world) {
                        world->after_step(state);
                    }
                },
            .after_reload =
                [this](const sim::MatchState& /*state*/) {
                    if (world) {
                        world->reloaded();
                    }
                },
            .display_tick =
                [this](const sim::MatchState& state) {
                    if (world) {
                        world->display_tick(state);
                        hear_view();
                    }
                }};

        // A recording's steps are checked against it.
        if (checks) {
            options.before_step = [this](const sim::MatchState& state, const match_engine::StepAhead& ahead) {
                check(state, ahead.fed);
            };
        }

        // A round saved once over records its commands as it plays.
        options.records = log.has_value();
        // Simultaneous online play-out feeds one presentation tick per
        // simulation step so checksums never depend on display cadence.
        if (online && online->simultaneous()) {
            options.fixed_display_ticks = 1;
        }
        tell_sound(options, heard.sound);
        return options;
    }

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
    std::vector<wagame::RecordedCommand> commands;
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

// From the first checksum that differs the match is no longer the recorded
// one: the recorded keys play on in a match that went another way.
void Match::Playing::check(const sim::MatchState& state, std::span<const match_engine::FedCommand> fed) {
    // Only a recording's steps are checked.
    match_engine::ReplayChecks& recorded = checks.value();
    if (recorded.divergence() || recorded.heard(state, fed)) {
        return;
    }

    const match_engine::Divergence& parted = recorded.divergence().value();
    spdlog::warn("the match parts from its recording at step {}: {}; from here on it may not show what was played",
                 parted.step + 1, parting(parted));
}

void Match::Playing::tick_display(std::size_t ticks) {
    // A match this machine plays tells the engine of each tick: the next
    // step tells the manager (message PRESENTATION), and the replay's fade moves on.
    for (std::size_t tick = 0; keys && tick < ticks; ++tick) {
        engine.display_tick();
    }

    // The sound's upkeep comes first in WA's frame, then each tick's
    // ambience, as the steps last left the match.
    if (heard.sound != nullptr) {
        const sim::MatchState& match = engine.match();
        hear_fade();
        heard.sound->set_silence(skipping, mark);
        heard.sound->frame(match, world ? world->listener(match) : audio::Listener{});
        for (std::size_t tick = 0; tick < ticks; ++tick) {
            heard.sound->presentation(match);
        }
    }

    if (!world) {
        return;
    }

    for (std::size_t tick = 0; tick < ticks; ++tick) {
        world->display_tick(engine.match());
        ++ticks_shown;
    }

    hear_view();

    const FrameSlew slew = frame_slew(clock.passed_ms());
    time_shown += static_cast<std::uint32_t>(slew.slew.slice);
    world->chat_timing(now_ms, static_cast<std::int32_t>(ticks), slew);
    world->ease(engine.match(), slew);
    EscapeMenu::slide(engine, resources->pause_menu(), slew);
}

void Match::Playing::hear_view() {
    for (const sim::SoundQueued& queued : world->take_sounds()) {
        if (heard.sound != nullptr) {
            heard.sound->on_event(queued);
        }
    }
}

void Match::Playing::hear_fade() {
    if (heard.sound != nullptr) {
        heard.sound->set_fade(engine.round_end_fade());
    }
}

void Match::Playing::follow_end() {
    if (end) {
        stop_sound();
    }
}

void Match::Playing::stop_sound() {
    if (heard.sound != nullptr) {
        heard.sound->end();
        heard.sound = nullptr;
        sound.reset();
    }
}

void Match::Playing::follow_escape_menu(controls::Devices& devices) {
    const std::int32_t volume = sound ? renderer::match_view::menu_volume(sound->volume()) : math::Fixed::ONE_RAW;
    EscapeMenuAsks asks = escape_menu.frame(engine, keys->input, devices, resources.get(), settings,
                                            {.online = online != nullptr, .volume = volume});
    minimise_asked = minimise_asked || asks.minimise;
    if (asks.volume) {
        // The slider's volume as the app's percentage, to the nearest.
        const std::int64_t percent = ((std::int64_t{*asks.volume} * sound::FULL_VOLUME) + (math::Fixed::ONE_RAW / 2)) >>
                                     math::Fixed::WHOLE_SHIFT;
        volume_asked = static_cast<std::int32_t>(percent);
        if (sound) {
            sound->set_volume(*volume_asked);
        }
    }

    if (heard.sound != nullptr) {
        for (const audio::classic::ScreenSound& played : asks.sounds) {
            heard.sound->play_one_shot(played);
        }
    }
}

void Match::Playing::read_keys(controls::Devices& devices) {
    controls::MatchInput& input = keys->input;
    // The Escape menu runs in the engine's timing, before the frame's input.
    follow_escape_menu(devices);
    input.frame(engine.match(), devices,
                {.elapsed = timing.elapsed(clock.passed_ms()),
                 .records = engine.records(),
                 .online = online != nullptr,
                 .replay_again = engine.reload_due(),
                 .pan_threshold = pan_threshold(devices),
                 .camera_rest = world ? world->camera_rest() : 0,
                 .phase = std::to_underlying(engine.phase())});
    // The chat line's messages join the engine's queue after the keys.
    engine.chat(input.take_chat());

    const std::vector<controls::LocalAction> actions = input.take_local_actions();
    hear_keys(actions, heard.sound);
    hear_panel(input.take_cues(), heard.sound);
    for (const controls::LocalAction& action : actions) {
        // R during the instant replay: once more.
        if (std::holds_alternative<controls::ReplayAgain>(action)) {
            engine.replay_again();
        }

        show_action(action);
    }

    if (world) {
        world->set_free_look(input.camera_tracking());
        world->follow_chat(input.chat(), input.away());
    }

    warn_of_unported(input.unported());
}

void Match::Playing::show_action(const controls::LocalAction& action) {
    if (world == nullptr) {
        return;
    }

    if (const auto* pan = std::get_if<controls::CameraPan>(&action)) {
        world->pan_camera(pan->dx, pan->dy);
    } else if (const auto* faces = std::get_if<controls::CursorArrowFaces>(&action)) {
        world->cursor_moved(engine.match(), faces->team, faces->x);
    } else if (const auto* cycled = std::get_if<controls::CycleScreenMode>(&action)) {
        world->cycle_screen_mode(engine.match(), cycled->mode);
    } else if (std::holds_alternative<controls::ToggleEnergyBars>(action)) {
        world->toggle_energy_bars();
    } else if (std::holds_alternative<controls::CloseChat>(action) ||
               std::holds_alternative<controls::CloseChatHistory>(action)) {
        world->hush_phone();
    }
}

void Match::Playing::read_playback_keys(controls::Devices& devices) {
    controls::MatchInput& input = *watching;
    input.frame(engine.match(), devices,
                {.elapsed = timing.elapsed(clock.passed_ms()),
                 .plays_back = true,
                 .pan_threshold = pan_threshold(devices),
                 .camera_rest = world ? world->camera_rest() : 0,
                 .phase = std::to_underlying(engine.phase())});
    for (const controls::LocalAction& action : input.take_local_actions()) {
        if (const auto* speed = std::get_if<controls::PlaybackSpeed>(&action)) {
            timing.set_speed(speed->time_scale, speed->time_base);
        } else if (std::holds_alternative<controls::FrameStep>(action)) {
            timing.step();
        } else if (const auto* marked = std::get_if<controls::MarkFrame>(&action)) {
            mark = marked->frame;
        } else if (std::holds_alternative<controls::ClearMark>(action)) {
            mark = 0;
        } else if (std::holds_alternative<controls::SkipPlayback>(action)) {
            skipping = true;
        } else if (std::holds_alternative<controls::RestartPlayback>(action)) {
            restart_asked = true;
        } else {
            show_action(action);
        }
    }

    if (world) {
        world->set_free_look(input.camera_tracking());
    }

    warn_of_unported(input.unported());
}

void Match::Playing::show_chat_lines() {
    const std::vector<sim::Command> lines = engine.take_heard_lines();
    if (world && keys) {
        world->hear_chat(lines, keys->input.chat());
    }
}

void Match::Playing::playback_frames() {
    if (!fast()) {
        static_cast<void>(run_frames([this] { frame(); }));
        return;
    }

    // Fast frames are as many as the time allows, and each displayed frame
    // shows a whole one. Once at the mark the recording plays at its speed
    // again, and stays paused when it was. The sound hears the fast frames,
    // silent as the frame's upkeep told it (tick_display).
    const std::uint64_t allowed_ns = timing.allowance_ns(clock.passed_ms());
    const std::uint64_t started_ns = sdl::ticks_ns();
    timing.drop_left();
    do {
        frame();
    } while (!end && fast() && sdl::ticks_ns() - started_ns <= allowed_ns);
}

bool Match::Playing::fast() const { return skipping || engine.match().data.frame.frame < mark; }

FrameTimes Match::Playing::times() const {
    const match_engine::Engine& active = stage ? stage->engine() : engine;
    return {// An ended match stays where its last step left it.
            .toward_next = end ? 0 : (stage ? stage_timing.toward_next() : timing.toward_next()),
            .ticks = static_cast<std::int32_t>(stage ? stage_ticks_shown : ticks_shown),
            .time = static_cast<std::int32_t>(stage ? stage_time_shown : time_shown),
            .frame_count_offset = active.frame_count_offset(),
            .replay_armed_frame = static_cast<std::int32_t>(active.replay_armed_frame()),
            .round_end_fade = active.round_end_fade(),
            .replay_fade = active.replay_fade()};
}

void Match::Playing::frame() {
    const match_engine::EngineFrame played = engine.frame();
    steps += played.steps;
    if (!recording_steps && std::get<match_engine::ReplaySteps>(engine.source()).played_through()) {
        recording_steps = steps;
        spdlog::info("the recording ran out at step {}", steps);
    }

    if (stops_unported() || played.outcome != match_engine::FrameOutcome::ENDED) {
        return;
    }

    if (engine.phase() == match_engine::EnginePhase::STOPPED) {
        end = MatchEnd::ROUND_ENDED;
        spdlog::info("the round ended at step {}", steps);
        return;
    }

    end = MatchEnd::RECORDING_ENDED;
    spdlog::info("the match stopped at step {}, {} steps past the recording, before the round ended", steps,
                 steps - recording_steps.value_or(steps));
}

void Match::Playing::live_frame(controls::Devices& devices) {
    keys->devices = &devices;
    // A recorded match takes no step while its chat line is open and its player
    // is not away; the held step's pointer motion goes nowhere while the line's
    // place is on top of the pointer's stack.
    controls::MatchInput& input = keys->input;
    const controls::ChatLine& chat = input.chat();
    const bool chat_holds = chat.open && !input.away();
    engine.hold_for_chat(chat_holds);
    if (engine.records() && chat_holds && chat.pointer.held() && input.focus().pointer.on_top(chat.pointer)) {
        controls::Pointer::commit(devices);
    }

    const std::size_t taken = engine.frame(*keys);
    // What the team handler does with the input after the steps.
    if (taken > 0) {
        keys->input.settle(engine.match(), devices);
    }

    keys->devices = nullptr;
    steps += taken;
    warn_of_unported(keys->input.unported());
    if (stops_unported()) {
        return;
    }

    if (engine.phase() == match_engine::EnginePhase::STOPPED) {
        end = MatchEnd::ROUND_ENDED;
        spdlog::info("the round ended at step {}", steps);
    }
}

void Match::Playing::stage_tick_display(std::size_t ticks) {
    for (std::size_t tick = 0; tick < ticks; ++tick) {
        stage->engine().display_tick();
    }

    if (stage->sound() != nullptr) {
        stage->sound()->set_fade(stage->engine().round_end_fade());
        stage->sound()->set_silence(skipping, mark);
        stage->sound()->frame(stage->match(), stage->world().listener(stage->match()));
        for (std::size_t tick = 0; tick < ticks; ++tick) {
            stage->sound()->presentation(stage->match());
        }
    }

    for (std::size_t tick = 0; tick < ticks; ++tick) {
        stage->world().display_tick(stage->match());
        ++stage_ticks_shown;
    }

    for (const sim::SoundQueued& queued : stage->world().take_sounds()) {
        stage->hear_sound_queued(queued);
    }

    const FrameSlew slew = frame_slew(stage_clock.passed_ms());
    stage_time_shown += static_cast<std::uint32_t>(slew.slew.slice);
    stage->world().chat_timing(stage_now_ms, static_cast<std::int32_t>(ticks), slew);
    stage->world().ease(stage->match(), slew);
}

void Match::Playing::advance_stage(std::uint64_t now, controls::Devices& devices) {
    const std::size_t frames = stage_clock.advance(now);
    stage_now_ms = now;
    now_ms = now;
    if (minimized) {
        return;
    }

    controls::MatchInput& input = stage->input();
    stage->begin_frame(devices, {.elapsed = stage_timing.elapsed(stage_clock.passed_ms()),
                                 .records = false,
                                 .online = false,
                                 .replay_again = stage->engine().reload_due(),
                                 .pan_threshold = pan_threshold(devices),
                                 .camera_rest = stage->world().camera_rest(),
                                 .phase = std::to_underlying(stage->engine().phase())});
    stage_tick_display(frames);
    const std::size_t taken = run_stage_frames([this] { static_cast<void>(stage->step()); });
    if (taken > 0 && online) {
        online->note_progress();
    }

    // What the recorded frames asked of the screen.
    const std::vector<controls::LocalAction> actions = input.take_local_actions();
    hear_keys(actions, stage->sound());
    hear_panel(input.take_cues(), stage->sound());
    for (const controls::LocalAction& action : actions) {
        if (const auto* pan = std::get_if<controls::CameraPan>(&action)) {
            stage->world().pan_camera(pan->dx, pan->dy);
        } else if (const auto* faces = std::get_if<controls::CursorArrowFaces>(&action)) {
            stage->world().cursor_moved(stage->match(), faces->team, faces->x);
        } else if (const auto* cycled = std::get_if<controls::CycleScreenMode>(&action)) {
            stage->world().cycle_screen_mode(stage->match(), cycled->mode);
        } else if (std::holds_alternative<controls::ToggleEnergyBars>(action)) {
            stage->world().toggle_energy_bars();
        } else if (std::holds_alternative<controls::CloseChat>(action) ||
                   std::holds_alternative<controls::CloseChatHistory>(action)) {
            stage->world().hush_phone();
        }
    }

    stage->world().set_free_look(input.camera_tracking());
    stage->world().follow_chat(input.chat(), input.away());
    stage->engine().display_frame(static_cast<std::int32_t>(taken));
    stage->world().follow_panel(stage->match(), input.panel(), input.focus().pointer);
}

void Match::Playing::advance_play_out(std::uint64_t now, controls::Devices& devices) {
    const std::size_t frames = clock.advance(now);
    now_ms = now;
    // The play-out goes on while the window is minimised, unseen: the other
    // players wait for this machine's next recording.
    if (minimized) {
        engine.suspend_display(false);
    } else {
        tick_display(frames);
    }

    const std::uint64_t allowed_ns = timing.allowance_ns(clock.passed_ms());
    const std::uint64_t started_ns = sdl::ticks_ns();
    const std::size_t due = timing.frames(clock.passed_ms());
    std::size_t taken = 0;
    while (taken < due && !end && playback) {
        hear_fade();
        const std::size_t play_steps = engine.frame(*playback);
        if (play_steps > 0) {
            keys->input.settle(engine.match(), devices);
        }

        steps += play_steps;
        ++taken;
        if (stops_unported()) {
            end_play_out();
            break;
        }

        if (engine.phase() == match_engine::EnginePhase::STOPPED) {
            end_play_out();
            if (online && online->simultaneous() && online->session().host() && online->has_pending_round_delivery()) {
                online->begin_final_drain();
                spdlog::info("draining final online round messages before ending at step {}", steps);
            } else {
                end = MatchEnd::ROUND_ENDED;
                spdlog::info("the round ended during play-out at step {}", steps);
            }
            break;
        }

        // Once the round is decided, keep stepping through manager_update's
        // announcements and the engine's FADING frames until STOPPED.
        const sim::RoundEndQuery round_end = sim::round_end_query(engine.match());
        if (engine.phase() == match_engine::EnginePhase::PLAYING && !round_end.decided && !round_end.seen_over &&
            playback->over(engine.match())) {
            play_out_finished = true;
            end_play_out();
            if (online && online->simultaneous()) {
                online->next_round();
            }

            spdlog::info("the play-out finished at step {}", steps);
            break;
        }

        if (sdl::ticks_ns() - started_ns > allowed_ns) {
            break;
        }
    }

    if (taken > 0 && online) {
        online->note_progress();
    }

    engine.suspend_display(minimized);
    engine.display_frame(static_cast<std::int32_t>(taken));
    show_chat_lines();
    follow_end();
}

void Match::Playing::close_escape_menu() {
    while (engine.menu() != match_engine::EngineMenu::CLOSED) {
        engine.close_menu();
    }

    if (keys) {
        escape_menu.release_focus(keys->input.focus());
    }
}

void Match::Playing::start_online_play_out(const protocol::session::RoundResult& result) {
    close_escape_menu();
    last_round_faults = result.left_peers;
    last_round_faults_round = result.round;
    const std::int32_t local_player = engine.match().settings.local_player;
    last_round_left_out =
        sim::round_team(engine.match(), local_player) != 0 &&
        std::ranges::none_of(result.accepted, [&](const auto& entry) { return entry.peer == local_player; });
    check_peers_match(result);
    const RoundInputs inputs = decode_round_inputs(result.verified);

    // Every surviving machine applies the exact same leave and surrender set
    // before frame 0 of the play-out so failed or dropped peers leave instead
    // of standing still. Keep the pre-leave playing mask on frame 0 until
    // produce() flushes `initial`, preventing quit_gone_teams() from emitting
    // a duplicate SURRENDER only on active local players.
    const sim::SessionPeers peers_before_leave = online_peers;
    std::vector<sim::Command> initial;
    const sim::Settings& match_settings = engine.match().settings;
    const std::size_t team_count = std::min<std::size_t>(match_settings.team_count, match_settings.roster.size());
    for (const protocol::session::RoundFault& fault : result.left_peers) {
        if (fault.peer < online_peers.present.size()) {
            online_peers.present.at(fault.peer) = false;
            online_peers.playing.at(fault.peer) = false;
        }

        sim::peer_left(engine.match(), static_cast<std::int32_t>(fault.peer), sim::LeaveReason::LEFT);
        for (std::size_t team = 0; team < team_count; ++team) {
            if (match_settings.roster.at(team).player == static_cast<std::int8_t>(fault.peer) &&
                engine.match().data.teams.teams.at(team).eliminated == 0) {
                initial.push_back(sim::Command{
                    .id = sim::MessageId::SURRENDER, .payload = {static_cast<std::int32_t>(team + 1)}, .size = 4});
            }
        }
    }

    begin_play_out(inputs, result.round);
    playback->set_initial_commands(std::move(initial));
    playback->set_peers(online_peers, peers_before_leave);
}

void Match::Playing::begin_play_out(const RoundInputs& inputs, std::size_t round) {
    const sim::MatchState& match = engine.match();
    const auto local_team = static_cast<std::int32_t>(sim::round_team(match, match.settings.local_player));
    const std::int32_t panel_line_height = resources ? resources->panel_line_height() : 0;
    clock = FrameClock{};
    timing.drop_left();
    play_out_finished = false;
    playback = std::make_unique<RoundPlayback>(
        match, inputs, local_team, RoundPlaybackOptions{.round = round, .panel_line_height = panel_line_height},
        &team_controls);
    heard.extra = playback.get();
}

void Match::Playing::check_peers_match(const protocol::session::RoundResult& result) {
    parted_peers.clear();
    const std::uint32_t own = sim::match_checksum(engine.match());
    for (const protocol::session::CloseEntry& entry : result.accepted) {
        if (entry.start_checksum != own) {
            parted_peers.push_back(entry.peer);
            spdlog::error("round {}: the match of player {} parted from this machine's ({:08X} against {:08X})",
                          result.round, entry.peer, entry.start_checksum, own);
        }
    }
}

void Match::Playing::end_play_out() {
    heard.extra = nullptr;
    engine.set_live_input(keys.get());
    if (playback) {
        playback->keep(team_controls);
    }

    playback.reset();
}

bool Match::Playing::stops_unported() {
    const auto& unported = engine.match().unported.parts;
    if (unported.empty()) {
        return false;
    }

    end = MatchEnd::UNPORTED_STEP;
    spdlog::warn("the match stops at step {}: the sim doesn't do {} yet", steps, joined(unported));
    return true;
}

void Match::Playing::warn_of_unported(std::span<const std::string_view> unported) {
    if (!unported.empty() && !std::exchange(input_warned, true)) {
        spdlog::warn("this machine's keys reached what they don't do yet: {}", joined(unported));
    }
}

std::expected<Match, std::string> Match::load(const std::filesystem::path& file,
                                              const std::filesystem::path& game_folder,
                                              const assets::BuiltinSchemes& builtins,
                                              const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    const auto bytes = read_bytes(file);
    if (!bytes) {
        return std::unexpected("the file doesn't open");
    }

    const auto parsed = wagame::parse(*bytes);
    if (!parsed) {
        return std::unexpected(
            std::format("not a .WAgame file (WA's error {})", wagame::original_result(parsed.error())));
    }

    const auto header = wagame::parse_header(parsed->header, parsed->container_format);
    if (!header) {
        return std::unexpected(
            std::format("its header doesn't read (WA's error {})", wagame::original_result(header.error())));
    }

    if (too_old(header->prefix.logic_version)) {
        return std::unexpected(std::format("it's from an older WA (logic version {}), which isn't supported",
                                           header->prefix.logic_version));
    }

    auto request = match_setup::request_from_header(*header, {}, builtins);
    if (!request) {
        return std::unexpected(std::format("its match can't be played: {}", request.error().detail));
    }

    const auto map = match_setup::map_request(parsed->map_descriptor);
    if (!map) {
        return std::unexpected(std::format("its map can't be played: {}", map.error().detail));
    }

    request->map = *map;
    const auto source = match_setup::land_source(parsed->map_descriptor);
    if (!source) {
        return std::unexpected(std::format("its map can't be played: {}", source.error().detail));
    }

    auto set_up =
        match_setup::set_up_match(*request, *source, filesystem::GameFolder(game_folder), match_setup::GfxArchive::GFX);
    if (!set_up) {
        return std::unexpected(std::format("its match doesn't set up: {}", set_up.error().detail));
    }

    auto commands = wagame::decode_body(parsed->body, wagame::replay_stream(parsed->container_format, header->prefix));
    if (!commands) {
        return std::unexpected(std::format("its commands don't decode from byte {}", commands.error().offset));
    }

    spdlog::info("a match of logic version {} is loaded: teams {}; {}", request->logic_version, team_names(*header),
                 map_text(request->map));
    auto heard_with = sound_loaded(*request, set_up->built->settings, filesystem::GameFolder(game_folder), steps);
    auto start = std::make_unique<const sim::MatchState>(set_up->built->state);
    const bool engine_frames = wagame::engine_runs_frames(parsed->container_format, header->prefix);
    auto playing = std::make_unique<Playing>(std::move(*commands), std::move(set_up->built->state),
                                             set_up->built->settings, set_up->start_checksum, engine_frames,
                                             game_folder, std::move(set_up->land_dat), std::move(heard_with), bindings);
    playing->start = std::move(start);
    return Match(std::move(playing));
}

std::expected<Match, std::string> Match::start(const LocalChoices& choices, const std::filesystem::path& game_folder,
                                               const assets::BuiltinSchemes& builtins,
                                               const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    return start_local(choices, nullptr, 0, game_folder, builtins, bindings, steps);
}

std::expected<Match, std::string> Match::start_next(const LocalChoices& choices, const PlayedRound& before,
                                                    std::int32_t rounds_before,
                                                    const std::filesystem::path& game_folder,
                                                    const assets::BuiltinSchemes& builtins,
                                                    const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    return start_local(choices, &before, rounds_before, game_folder, builtins, bindings, steps);
}

LocalChoices next_round_choices(const LocalChoices& played, std::uint32_t rolling_seed) {
    LocalChoices next = played;
    next.rolling_seed = rolling_seed;
    if (auto* library = std::get_if<LibraryMap>(&next.map)) {
        library->seed = rolling_seed;
    }

    return next;
}

std::expected<Match, std::string> Match::start_local(const LocalChoices& choices, const PlayedRound* before,
                                                     std::int32_t rounds_before,
                                                     const std::filesystem::path& game_folder,
                                                     const assets::BuiltinSchemes& builtins,
                                                     const controls::BindingSet& bindings,
                                                     const MatchLoadSteps& steps) {
    // The words are the player's; the set-up's detail, which names where it
    // stopped, is the log's.
    match_setup::LiveChoices live = live_choices(choices);
    auto request = match_setup::live_request(live, builtins);
    if (!request) {
        spdlog::warn("the match isn't set up: {}", request.error().detail);
        return std::unexpected(
            setup_failure_text(request.error(), "WORMHEAD doesn't play a match set up like this yet"));
    }

    if (before != nullptr) {
        // The round after `before`, on the map and seeds the screen holds now.
        sim::setup::MatchRequest next =
            sim::setup::next_round_request(before->counted, before->launched, before->results);
        next.map = request->request.map;
        next.rolling_seed = request->request.rolling_seed;
        next.logic_version = request->request.logic_version;
        if (request->request.wormhead_rules) {
            next.wormhead_rules = request->request.wormhead_rules;
        }

        request->request = std::move(next);
    }

    match_setup::SetupTrace trace;
    auto set_up = match_setup::set_up_match(request->request, request->land, filesystem::GameFolder(game_folder),
                                            match_setup::GfxArchive::GFX, &trace);
    if (!set_up) {
        spdlog::warn("the match doesn't set up: {}", set_up.error().detail);
        return std::unexpected(setup_failure_text(set_up.error(), "the game's files don't set it up"));
    }

    spdlog::info("{} of {} teams starts on {}, scheme {}",
                 before == nullptr ? std::string("a match") : std::format("round {}", rounds_before + 1),
                 choices.teams.teams().size(), local_map_text(choices.map), choices.scheme.name());
    auto heard_with =
        sound_loaded(request->request, set_up->built->settings, filesystem::GameFolder(game_folder), steps);
    // WAgame headers cannot store the Immediate turn-end rule.
    std::optional<RoundLog> log;
    if (!sim::immediate_turn_end(set_up->built->state)) {
        log.emplace(RoundLog::Round{.request = request->request,
                                    .map_block = map_block(request->request.map, std::move(live.map_thm)),
                                    .started = sdl::utc_seconds().value_or(0),
                                    .kind = RecordingKind::OFFLINE,
                                    .before = rounds_before});
    }

    auto playing = std::make_unique<Playing>(std::move(set_up->built->state), set_up->built->settings,
                                             set_up->start_checksum, game_folder, std::move(set_up->land_dat),
                                             std::move(heard_with), bindings, std::move(log));
    playing->offline.emplace(OfflineRound{
        .request = std::move(request->request), .launched = std::move(trace.launched), .named_map = live.named_map});
    return Match(std::move(playing));
}

std::expected<Match, std::string> Match::start_online(const OnlineRound& round,
                                                      const std::filesystem::path& game_folder,
                                                      const assets::BuiltinSchemes& builtins,
                                                      const controls::BindingSet& bindings) {
    auto launch = online_launch(round, builtins);
    if (!launch && launch.error().blocker == sim::setup::SetupBlocker::COMPUTER_TEAM) {
        return std::unexpected("computer teams don't play online yet");
    }

    if (!launch) {
        spdlog::warn("the round isn't set up: {}", launch.error().detail);
        return std::unexpected(
            setup_failure_text(launch.error(), "WORMHEAD doesn't play a round set up like this yet"));
    }

    const filesystem::GameFolder folder(game_folder);
    match_setup::SetupTrace trace;
    auto set_up = set_up_online(*launch, folder, trace);
    if (!set_up) {
        spdlog::warn("the round doesn't set up: {}", set_up.error().detail);
        return std::unexpected(setup_failure_text(set_up.error(), "the game's files don't set the round up"));
    }

    auto session = round_session(set_up->built->state.settings, round.links);
    if (!session) {
        spdlog::warn("{}", session.error());
        return std::unexpected("the round's connections don't make a session");
    }

    const auto* named = std::get_if<assets::NamedMap>(&launch->live.land);
    auto play = std::make_unique<OnlinePlay>(std::move(*session), launch->live.request, std::move(trace.launched),
                                             named ? std::optional(named->name) : std::nullopt);
    if (sim::simultaneous_active(set_up->built->state)) {
        // Draw and Sudden Death act locally without a network command source;
        // simultaneous online rounds only offer Quit and resume in Escape.
        set_up->built->settings.menu_without_draw = 1;
        set_up->built->settings.menu_without_sudden_death = 1;
        set_up->built->state.settings.menu_without_draw = true;
        set_up->built->state.settings.menu_without_sudden_death = true;
        play->enable_rounds(set_up->built->state, controls::ACTION_COUNT);
    }
    spdlog::info("{} of an online match starts, for player {} of {}",
                 round.before ? "a later round" : "the first round", round.choices.local_slot,
                 set_up->built->state.settings.participant_count);
    // WAgame headers cannot store Simultaneous turns or the Immediate turn-end rule.
    std::optional<RoundLog> log;
    if (!play->simultaneous() && !sim::immediate_turn_end(set_up->built->state)) {
        log.emplace(
            RoundLog::Round{.request = launch->live.request,
                            .map_block = map_block(launch->live.request.map, std::vector(round.choices.map_thm)),
                            .started = sdl::utc_seconds().value_or(0),
                            .kind = RecordingKind::ONLINE,
                            .before = round.rounds_before});
    }
    auto playing = std::make_unique<Playing>(std::move(set_up->built->state), set_up->built->settings,
                                             set_up->start_checksum, game_folder, std::move(set_up->land_dat), nullptr,
                                             bindings, std::move(log), std::move(play));
    if (playing->online && playing->online->simultaneous()) {
        const std::size_t peers = std::min<std::size_t>(playing->online->session().peers(), sim::SessionPeers::SLOTS);
        for (std::size_t peer = 0; peer < peers; ++peer) {
            playing->online_peers.present.at(peer) = true;
            playing->online_peers.playing.at(peer) = true;
        }
    }
    playing->unheard = launch->live.request;
    return Match(std::move(playing));
}

Match::Match(std::unique_ptr<Playing> playing) : playing_(std::move(playing)) {}

void Match::restart() {
    Playing& old = *playing_;
    // The HUD's text objects go with the old manager and are made again. A
    // fresh set draws as the old one would: the board's line, the one faded
    // text, starts its picture over with each line, and the others redraw
    // whenever what they show changes. The old objects' pictures go with
    // them, rather than outliving them.
    if (old.resources) {
        if (const auto remade = old.resources->start_over(); !remade) {
            spdlog::warn("the recording doesn't play again: {}", remade.error());
            return;
        }
    }

    // The restart rebuilds the match from the start state kept since it was
    // loaded, and the sounds stop as the old objects go and as the sound is
    // stopped whole; the music plays on. It keeps the speed and the step state,
    // the mark, the skip, what is left of a frame, and the screen's modes but
    // the energy bars, which go back to the option. The camera starts over,
    // unless this machine looked around freely.
    if (old.sound) {
        old.sound->reload();
        old.sound->end_replay_slowdown();
    }

    auto state = std::make_unique<sim::MatchState>(*old.start);
    auto next = std::make_unique<Playing>(std::vector(old.commands), std::move(*state), old.settings,
                                          old.start_checksum, old.engine_frames, old.folder.root(),
                                          std::vector<std::uint8_t>{}, std::move(old.sound), old.bindings_kept);
    next->start = std::move(old.start);
    next->backend = old.backend;
    // The keys go on being read as they were, so a held R is not pressed
    // again.
    next->watching = std::move(old.watching);
    next->clock = old.clock;
    next->timing = old.timing;
    next->mark = old.mark;
    next->skipping = old.skipping;
    next->restart_camera = old.restart_camera;
    // A match not shown yet keeps its land for when it is.
    next->land_dat = std::move(old.land_dat);
    if (old.world && old.shown) {
        MatchLook look = old.world->look();
        look.energy_bars = old.shown->look.energy_bars;
        if (old.world->free_look()) {
            next->restart_camera = old.world->kept_camera();
        }

        next->resources = std::move(old.resources);
        next->show_world(old.shown->width, old.shown->height, look);
        if (old.sizes) {
            next->world->resize(*old.sizes);
            next->sizes = old.sizes;
        }

        next->world->keep_tags_of(*old.world);
        next->world->set_free_look(old.world->free_look());
        if (next->restart_camera) {
            next->world->place_camera(*next->restart_camera);
        }
    }

    spdlog::info("the recording plays again from its start{}",
                 next->mark != 0 ? std::format(", fast to frame {}", next->mark) : std::string());
    playing_ = std::move(next);
}

Match::Match(Match&&) noexcept = default;

Match& Match::operator=(Match&&) noexcept = default;

Match::~Match() = default;

std::int32_t Match::load_total() const {
    return match_engine::LoadProgress::total_steps(true, playing_->settings.team_count);
}

std::expected<void, std::string> Match::load_sound(const MatchLoadSteps& steps) {
    Playing& playing = *playing_;
    if (!playing.unheard || playing.resources || playing.world) {
        return std::unexpected("a match's sound is loaded once, before its art");
    }

    playing.sound = sound_loaded(*playing.unheard, playing.settings, playing.folder, steps);
    playing.heard.sound = playing.sound.get();
    playing.unheard.reset();
    return {};
}

Match::LoadingPeers Match::loading_peers() {
    OnlinePlay* const play = playing_->online.get();
    if (play == nullptr) {
        return {};
    }

    return [play](std::int32_t percent, std::uint64_t now_ms) { play->tell_loading(percent, now_ms); };
}

std::expected<void, std::string> Match::load_art(std::int32_t width, const assets::LoadStep& step) {
    Playing& playing = *playing_;
    if (playing.resources || playing.world || playing.steps != 0) {
        return std::unexpected("a match's art is loaded once, before it is shown");
    }

    auto resources = MatchResources::load(playing.folder, assets::BASE_LANGUAGE, std::move(playing.land_dat),
                                          playing.settings, width, step);
    if (!resources) {
        return std::unexpected(std::move(resources.error()));
    }

    playing.resources = std::move(*resources);
    return {};
}

std::expected<void, std::string> Match::show(std::int32_t width, std::int32_t height, const MatchLook& look) {
    Playing& playing = *playing_;
    if (playing.world || playing.steps != 0) {
        return std::unexpected("a match is shown once, before its first step");
    }

    if (playing.unheard) {
        if (auto heard = load_sound(); !heard) {
            return heard;
        }
    }

    if (!playing.resources) {
        if (auto loaded = load_art(width); !loaded) {
            return loaded;
        }
    }

    playing.show_world(width, height, look);
    // The music's playlist, drawn as WA's front end draws it.
    if (playing.sound) {
        playing.sound->start_music(sound::music_playlist([] { return sdl::random_bits(); }));
    }

    if (simultaneous() && playing.gated()) {
        // The match goes on to its first round's gate before anybody records.
        const sim::MatchState& state = playing.engine.match();
        NobodyPlays nobody(playing.online_peers);
        while (!sim::round_waiting(state)) {
            const sim::RoundEndQuery round_end = sim::round_end_query(state);
            if (round_end.decided || round_end.seen_over ||
                playing.engine.phase() != match_engine::EnginePhase::PLAYING) {
                break;
            }

            const std::size_t steps = playing.engine.frame(nobody);
            playing.steps += steps;
            if (playing.stops_unported() || steps == 0) {
                break;
            }
        }

        playing.engine.set_live_input(playing.keys.get());
    }

    return {};
}

void Match::Playing::show_world(std::int32_t width, std::int32_t height, const MatchLook& look) {
    world = std::make_unique<MatchWorld>(*resources, settings, engine.match(), width, height, look, backend,
                                         look.global_illumination_on());
    heard.world = world.get();
    shown = Shown{.width = width, .height = height, .look = look};
    // The weapon panel measures font 15 once the round's fonts are loaded,
    // before the match's first step.
    if (keys) {
        controls::MatchInput& input = keys->input;
        input.set_panel_line_height(resources->panel_line_height());
        set_up_chat(input.chat(), settings, online != nullptr, height);
        chat_host = std::make_unique<ScreenChatHost>(width, height, resources->fonts());
        input.set_chat_host(chat_host.get());
        world->show_chat(input.chat());
    }
}

void Match::resize(const PictureSizes& sizes) {
    if (playing_->world) {
        playing_->world->resize(sizes);
        playing_->sizes = sizes;
    }

    if (playing_->stage) {
        playing_->stage->world().resize(sizes);
    }

    // The typed line follows the HUD's width.
    if (playing_->chat_host) {
        playing_->chat_host->refit(sizes.hud.value_or(sizes.world).width);
        playing_->keys->input.chat_line_resized();
    }
}

void Match::forget() {
    if (playing_->world) {
        playing_->world->forget();
    }

    if (playing_->stage) {
        playing_->stage->world().forget();
    }
}

void Match::skip_fade_in() {
    if (playing_->stage) {
        playing_->stage->world().skip_fade_in();
    } else if (playing_->world) {
        playing_->world->skip_fade_in();
    }
}

void Match::pan_camera(std::int32_t dx, std::int32_t dy) {
    if (playing_->stage) {
        playing_->stage->world().pan_camera(dx, dy);
    } else if (playing_->world) {
        playing_->world->pan_camera(dx, dy);
    }
}

void Match::set_backend(DrawBackend backend) {
    playing_->backend = backend;
    if (playing_->world) {
        playing_->world->set_backend(backend);
    }

    if (playing_->stage) {
        playing_->stage->world().set_backend(backend);
    }
}

DrawBackend Match::backend() const { return playing_->backend; }

std::optional<MatchLook> Match::look() const {
    if (!playing_->world) {
        return std::nullopt;
    }

    return playing_->world->look();
}

void Match::advance(std::uint64_t now_ms, controls::Devices& devices) {
    Playing& playing = *playing_;
    // A finished online round plays no more: its engine's session is gone.
    if (playing.online && playing.online->finished()) {
        return;
    }

    // The session's ticks go on whatever the window does, as the network's
    // own timer does.
    if (playing.online) {
        playing.online->service(now_ms);
        if (!playing.end && playing.online->simultaneous()) {
            if (playing.online->round_phase() == protocol::session::RoundPhase::HOST_LOST) {
                if (playing.stage) {
                    if (const auto discarded = finish_recording_stage(); !discarded) {
                        spdlog::warn("could not end the recording stage after losing the host: {}", discarded.error());
                    }
                }

                playing.end_play_out();
                playing.close_escape_menu();
                playing.end = MatchEnd::HOST_LOST;
                playing.follow_end();
                spdlog::info("the host was lost during a simultaneous round at step {}", playing.steps);
                return;
            }

            if (playing.stage) {
                if (const auto completed = playing.online->take_completed_round()) {
                    if (const auto discarded = finish_recording_stage(); !discarded) {
                        spdlog::warn("could not end the recording stage for completed round: {}", discarded.error());
                    }

                    playing.start_online_play_out(*completed);
                    return;
                }
            }
        }
    }

    if (playing.stage) {
        playing.advance_stage(now_ms, devices);
        return;
    }

    if (playing.playback) {
        playing.advance_play_out(now_ms, devices);
        return;
    }

    if (playing.online && playing.online->simultaneous()) {
        playing.now_ms = now_ms;
        // After a local Quit while waiting, step the fade frames to STOPPED so
        // the match ends cleanly instead of freezing in FADING.
        if (playing.engine.phase() == match_engine::EnginePhase::FADING) {
            const std::size_t frames = playing.clock.advance(now_ms);
            if (!playing.minimized) {
                playing.tick_display(frames);
                const std::size_t taken = playing.run_frames([&playing, &devices] {
                    playing.keys->devices = &devices;
                    static_cast<void>(playing.engine.frame(*playing.keys));
                    playing.keys->devices = nullptr;
                    if (playing.engine.phase() == match_engine::EnginePhase::STOPPED) {
                        if (playing.online->session().host() && playing.online->has_pending_round_delivery()) {
                            playing.online->begin_final_drain();
                        } else {
                            playing.end = MatchEnd::ROUND_ENDED;
                            spdlog::info("the round ended while waiting at step {}", playing.steps);
                        }
                    }
                });
                playing.engine.display_frame(static_cast<std::int32_t>(taken));
                playing.follow_end();
            }

            return;
        }

        if (!playing.end && playing.engine.phase() == match_engine::EnginePhase::STOPPED) {
            if (!playing.online->final_drain_active()) {
                playing.end = MatchEnd::ROUND_ENDED;
                playing.follow_end();
                spdlog::info("the final online round drain completed at step {}", playing.steps);
            }

            return;
        }

        if (!playing.end) {
            if (const auto completed = playing.online->take_completed_round()) {
                playing.start_online_play_out(*completed);
                return;
            }
        }

        const std::size_t frames = playing.clock.advance(now_ms);
        if (playing.minimized) {
            return;
        }

        if (!playing.end) {
            playing.follow_escape_menu(devices);
        }

        playing.tick_display(frames);
        playing.follow_end();
        return;
    }

    const std::size_t frames = playing.clock.advance(now_ms);
    playing.now_ms = now_ms;

    if (!playing.keys) {
        // The keys, the display's ticks, then the steps, as WA.exe's frame
        // goes.
        if (!playing.end) {
            playing.read_playback_keys(devices);
        }

        if (std::exchange(playing.restart_asked, false)) {
            restart();
        }

        Playing& played = *playing_;
        played.tick_display(frames);
        played.playback_frames();
        played.follow_end();
        return;
    }

    // While its window is minimized WA's frame has no engine frame due and runs
    // no tick of the display: the match waits, its round's end too. The clock
    // runs on, so nothing is caught up once it's shown.
    if (playing.minimized) {
        return;
    }

    // The frame's keys, the display's ticks, then the engine frames due,
    // as WA.exe's frame goes.
    if (!playing.end) {
        playing.read_keys(devices);
    }

    playing.tick_display(frames);
    const std::size_t taken = playing.run_frames([&playing, &devices] { playing.live_frame(devices); });

    playing.engine.display_frame(static_cast<std::int32_t>(taken));
    playing.show_chat_lines();
    // What the frame's keys and steps did to the weapon panel, followed as the
    // frame is drawn: a minimized frame, which draws nothing, follows none.
    if (playing.world) {
        controls::MatchInput& input = playing.keys->input;
        playing.world->follow_panel(playing.engine.match(), input.panel(), input.focus().pointer);
    }

    playing.follow_end();
}

// The match's display suspended and back, from the window's WM_SIZE.
void Match::set_minimized(bool minimized, controls::Devices& devices) {
    Playing& playing = *playing_;
    if (!playing.keys || minimized == playing.minimized) {
        return;
    }

    playing.minimized = minimized;
    playing.engine.suspend_display(minimized);
    if (minimized) {
        devices.suspend_display();
    } else {
        devices.resume_display();
    }
}

bool Match::minimized() const { return playing_->minimized; }

void Match::show_wormhead_phase(std::string&& text) {
    playing_->wormhead_phase = simultaneous() ? std::move(text) : std::string();
}

const std::string& Match::wormhead_phase() const { return playing_->wormhead_phase; }

MatchFrame Match::frame() {
    Playing& playing = *playing_;
    if (!playing.world) {
        return {};
    }

    MatchWorld& world = playing.stage ? playing.stage->world() : *playing.world;
    const sim::MatchState& match = playing.stage ? playing.stage->match() : playing.engine.match();
    world.show_escape_menu(playing.stage ? renderer::match_view::MenuOpen::NONE : EscapeMenu::open(playing.engine));
    world.show_wormhead_phase(playing.wormhead_phase);
    FrameTimes times = playing.times();
    if (keeps_colour_ && playing.backend == DrawBackend::SDL) {
        times.round_end_fade = 0;
    }

    WorldFrame drawn = world.frame(match, times);
    return {.drawn = std::move(drawn.world),
            .hud = std::move(drawn.hud),
            .palette = world.palette(),
            .layers = world.layers(),
            .effects = std::move(drawn.effects)};
}

std::optional<MatchEnd> Match::end() const { return playing_->end; }

std::expected<void, std::string> Match::start_recording_stage() {
    Playing& playing = *playing_;
    if (playing.stage) {
        return std::unexpected("the recording stage is already running");
    }

    if (playing.playback) {
        return std::unexpected("the round is playing out");
    }

    if (playing.online && !playing.online->simultaneous()) {
        return std::unexpected("the recording stage needs an offline match or a simultaneous online round");
    }

    if (playing.online && playing.online->simultaneous() &&
        (playing.online->round_phase() != protocol::session::RoundPhase::COMMITTING ||
         playing.online->round_submitted())) {
        return std::unexpected("the online round is not accepting a new recording");
    }

    if (playing.keys == nullptr || playing.world == nullptr || !playing.shown || playing.end) {
        return std::unexpected("the match is not shown and playing");
    }

    const PictureSize stage_size = playing.sizes
                                       ? playing.sizes->hud.value_or(playing.sizes->world)
                                       : PictureSize{.width = playing.shown->width, .height = playing.shown->height};
    playing.stage_clock = FrameClock{};
    playing.stage_timing = EngineTiming(playing.engine.match().frame_time_scale);
    playing.stage_now_ms = playing.now_ms;
    playing.stage_ticks_shown = playing.ticks_shown;
    playing.stage_time_shown = playing.time_shown;
    playing.play_out_finished = false;

    playing.close_escape_menu();
    auto stage = RecordingStage::start(
        playing.engine.match(), playing.settings, sim::match_checksum(playing.engine.match()), playing.keys->input,
        *playing.resources, *playing.world, playing.sound,
        [&playing] { return playing.stage_now_ms * CLOCK_TICKS_A_SECOND / MS_A_SECOND; }, stage_size.width,
        stage_size.height, playing.online_peers, &playing.team_controls);
    if (!stage) {
        return std::unexpected(std::move(stage.error()));
    }

    playing.stage = std::move(*stage);
    return {};
}

bool Match::recording_stage() const { return playing_->stage != nullptr; }

std::expected<RoundInput, std::string> Match::finish_recording_stage() {
    Playing& playing = *playing_;
    if (!playing.stage) {
        return std::unexpected("no recording stage is running");
    }

    RoundInput input{.team = playing.stage->team(), .frames = playing.stage->log()};
    // Whoever did nothing needs no time to do it again: without a frame the
    // team's time is up as the round opens.
    if (playing.gated() && std::ranges::all_of(input.frames.frames, [](const controls::ActionFrame& frame) {
            return frame.held == controls::ActionBits{} && frame.repeated == controls::ActionBits{};
        })) {
        input.frames.frames.clear();
    }

    // Both recorders allocated TextureIds from 1 on the same GPU caches, so
    // retire the real world's ids and every id the stage still holds or queued,
    // advancing the real world's next id past them so the next upload never
    // collides with a retired id in the same frame.
    if (playing.world) {
        playing.world->forget();
        playing.world->retire_from(playing.stage->world());
    }

    playing.stage.reset();
    return input;
}

std::expected<void, std::string> Match::play_out(const RoundInputs& inputs, std::size_t round) {
    Playing& playing = *playing_;
    if (playing.stage) {
        return std::unexpected("the recording stage is still running");
    }

    if (playing.playback) {
        return std::unexpected("the round is already playing out");
    }

    if (playing.online) {
        return std::unexpected("the play-out needs an offline match");
    }

    if (playing.keys == nullptr || playing.world == nullptr || playing.end) {
        return std::unexpected("the match is not playing");
    }

    for (const RoundInput& entry : inputs) {
        if (entry.team < 1 || entry.team > 6) {
            return std::unexpected("a round input names a team outside the match's six");
        }
    }

    playing.begin_play_out(inputs, round);
    return {};
}

bool Match::playing_out() const { return playing_->playback != nullptr; }

bool Match::play_out_done() const {
    return playing_->play_out_finished || (playing_->playback != nullptr && playing_->playback->done());
}

bool Match::live() const { return playing_->keys != nullptr; }

bool Match::online() const { return playing_->online != nullptr; }

bool Match::online_host() const { return playing_->online != nullptr && playing_->online->session().host(); }

std::int32_t Match::online_local_team() const {
    const Playing& playing = *playing_;
    if (!playing.online) {
        return 0;
    }

    const sim::MatchState& match = playing.engine.match();
    return static_cast<std::int32_t>(sim::round_team(match, match.settings.local_player));
}

std::size_t Match::recording_stage_frames() const {
    return playing_->stage ? playing_->stage->log().frames.size() : std::size_t{0};
}

bool Match::recording_done() const {
    const Playing& playing = *playing_;
    if (!playing.stage) {
        return false;
    }

    return playing.stage->over() || (playing.online && (playing.online->closing() ||
                                                        recording_stage_frames() >= std::size_t{max_round_frames()}));
}

bool Match::recording_closed_early() const {
    const Playing& playing = *playing_;
    return playing.stage && playing.online && playing.online->closing() && !playing.stage->over() &&
           recording_stage_frames() < std::size_t{max_round_frames()};
}

std::optional<std::uint64_t> Match::recording_left_ms() const {
    const Playing& playing = *playing_;
    if (!playing.stage || !playing.online) {
        return std::nullopt;
    }

    const std::size_t most = max_round_frames();
    const std::uint64_t frames_left = most - std::min(recording_stage_frames(), most);
    const std::uint64_t most_left = frames_left * FrameClock::FRAME_MS;
    if (!playing.gated()) {
        return most_left;
    }

    const std::optional<std::int32_t> left = playing.stage->time_left_ms();
    if (!left) {
        return std::nullopt;
    }

    return std::min(most_left, static_cast<std::uint64_t>(std::max(*left, 0)));
}

bool Match::simultaneous() const { return playing_->online != nullptr && playing_->online->simultaneous(); }

std::uint32_t Match::round_number() const { return playing_->online ? playing_->online->round_number() : 0; }

std::uint16_t Match::max_round_frames() const {
    return playing_->online ? playing_->online->max_round_frames() : std::uint16_t{0};
}

bool Match::online_round_submitted() const { return playing_->online && playing_->online->round_submitted(); }

protocol::session::RoundPhase Match::online_round_phase() const {
    return playing_->online ? playing_->online->round_phase() : protocol::session::RoundPhase::IDLE;
}

std::expected<std::size_t, std::string> Match::submit_online_round(const RoundInput& input) {
    protocol::session::RoundNonce nonce{};
    if (!sdl::fill_random_bytes(nonce)) {
        return std::unexpected("the system random generator failed");
    }

    return submit_online_round(input, nonce);
}

std::expected<std::size_t, std::string> Match::submit_online_round(const RoundInput& input,
                                                                   const protocol::session::RoundNonce& nonce) {
    Playing& playing = *playing_;
    if (!playing.online || !playing.online->simultaneous()) {
        return std::unexpected("the match does not use simultaneous online rounds");
    }

    return playing.online->submit_round(input, nonce, sim::match_checksum(playing.engine.match()));
}

const std::vector<protocol::session::RoundFault>& Match::last_round_faults() const {
    return playing_->last_round_faults;
}

std::optional<std::uint32_t> Match::last_round_faults_round() const { return playing_->last_round_faults_round; }

bool Match::last_round_left_out() const { return playing_->last_round_left_out; }

const std::vector<std::uint8_t>& Match::parted_peers() const { return playing_->parted_peers; }

std::string Match::online_peer_name(std::uint8_t peer) const {
    const Playing& playing = *playing_;
    if (!playing.online) {
        return {};
    }

    const std::size_t count =
        std::min<std::size_t>(playing.settings.participant_count, playing.settings.participants.size());
    if (std::size_t{peer} >= count) {
        return {};
    }

    return utils::utf8_from_windows_1252(playing.settings.participants.at(std::size_t{peer}).name);
}

bool Match::typing() const {
    if (playing_->stage) {
        return playing_->stage->input().chat().open;
    }

    return playing_->keys != nullptr && playing_->keys->input.chat().open;
}

std::optional<OnlineRoundEnd> Match::finish_online(std::uint32_t random) {
    Playing& playing = *playing_;
    if (!playing.online || playing.online->finished()) {
        return std::nullopt;
    }

    std::optional<sim::RoundResults> results;
    if (playing.end == MatchEnd::ROUND_ENDED) {
        results = playing.engine.results();
    }

    OnlineRoundEnd ended = playing.online->finish(results, playing.folder, random);
    playing.stop_sound();
    spdlog::info("the online round is over at step {}", playing.steps);
    return ended;
}

std::optional<OfflineRoundEnd> Match::finish_offline(std::uint32_t random) {
    Playing& playing = *playing_;
    const std::optional<OfflineRound> taken = std::exchange(playing.offline, std::nullopt);
    if (!taken || !taken->launched) {
        return std::nullopt;
    }

    const OfflineRound& round = *taken;
    OfflineRoundEnd ended{.outcome = sim::setup::RoundOutcome::QUIT,
                          .rolling_seed = round.named_map
                                              ? match_setup::named_map_seed(playing.folder, *round.named_map, random)
                                              : round.launched->rolling_seed,
                          .winner = -1,
                          .played = std::nullopt};
    if (playing.end != MatchEnd::ROUND_ENDED) {
        return ended;
    }

    const sim::RoundResults results = playing.engine.results();
    const auto& roster = round.launched->settings.roster;
    if (const std::optional<std::size_t> winner = sim::setup::round_winner(results);
        winner && *winner < roster.size()) {
        // The team selector's alliance byte: the team's colour.
        ended.winner = roster.at(*winner).speech_bank;
    }

    auto counted = sim::setup::count_round(round.request, *round.launched, results);
    if (!counted) {
        spdlog::warn("the round isn't counted: {}", counted.error().detail);
        return ended;
    }

    ended.outcome = counted->outcome;
    if (counted->outcome != sim::setup::RoundOutcome::QUIT) {
        ended.played =
            PlayedRound{.counted = std::move(counted->request), .launched = *round.launched, .results = results};
    }

    spdlog::info(
        "the round is counted: {}",
        counted->outcome == sim::setup::RoundOutcome::NEXT_ROUND
            ? "the match goes on"
            : (counted->outcome == sim::setup::RoundOutcome::MATCH_OVER ? "the match is over" : "back to Match setup"));
    return ended;
}

bool Match::take_minimise() { return std::exchange(playing_->minimise_asked, false); }

std::optional<std::int32_t> Match::take_volume() { return std::exchange(playing_->volume_asked, std::nullopt); }

EscapeMenuShown Match::escape_menu() const {
    switch (EscapeMenu::open(playing_->engine)) {
    case renderer::match_view::MenuOpen::MENU:
        return EscapeMenuShown::MENU;
    case renderer::match_view::MenuOpen::CONFIRMATION:
        return EscapeMenuShown::CONFIRMATION;
    case renderer::match_view::MenuOpen::NONE:
        break;
    }

    return EscapeMenuShown::NONE;
}

std::shared_ptr<sound::MatchSound> Match::sound() const {
    if (playing_->stage) {
        return playing_->stage->sound_shared();
    }

    return playing_->sound;
}

std::size_t Match::steps() const { return playing_->steps; }

std::expected<std::optional<SavedRecording>, std::string> Match::save_recording() {
    Playing& playing = *playing_;
    const std::optional<RoundLog> log = std::exchange(playing.log, std::nullopt);
    if (!log) {
        return std::nullopt;
    }

    // The engine's release ends the record stream with the round's end.
    playing.engine.finish();
    const std::vector<sim::Command> recorded = playing.engine.take_recorded();
    auto saved = log->save(playing.folder, recorded);
    if (!saved) {
        return std::unexpected(std::move(saved.error()));
    }

    spdlog::info("the round's recording is saved as {}", saved->name);
    return *std::move(saved);
}

std::uint32_t Match::checksum() const { return sim::match_checksum(playing_->engine.match()); }

}  // namespace wh::game
