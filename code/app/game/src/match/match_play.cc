// SPDX-License-Identifier: GPL-3.0-or-later
// The match as it plays (match/match_play.hh).
#include <match/match_play.hh>

#include <match/chat_host.hh>
#include <match/engine_timing.hh>
#include <match/escape_menu.hh>
#include <match/frame_slew.hh>
#include <match/live_keys.hh>
#include <match/sound_hooks.hh>
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/round_log.hh>
#include <world/match_world.hh>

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
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/network.hh>
#include <wh/match_engine/replay_checks.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/math/fixed.hh>
#include <wh/protocol/wagame.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/teams/teams_seen.hh>
#include <wh/sdl/clock.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/volume.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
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

// The timing report's clock counts 64ths of a second.
constexpr std::uint64_t CLOCK_TICKS_A_SECOND = 64;
constexpr std::uint64_t MS_A_SECOND = 1000;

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
    case Kind::NO_SYNC_POINT:
        break;
    }

    return "the recording has a checksum for a frame that was no sync point in the match";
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

}  // namespace

MatchPlay::MatchPlay(std::vector<protocol::wagame::RecordedCommand>&& recorded, sim::MatchState&& state,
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
    , heard(nullptr)
    , checks(std::in_place, first_checksum)
    , engine(std::move(state), first_checksum, told(), match_engine::ReplaySteps(commands, runs_frames))
    , rounds(*this) {
    heard.sound = sound.get();
}

MatchPlay::MatchPlay(sim::MatchState&& state, const sim::SettingsBlock& set_up_with, std::uint32_t first_checksum,
                     const std::filesystem::path& game_folder, std::vector<std::uint8_t>&& land,
                     std::shared_ptr<sound::MatchSound>&& heard_with, const controls::BindingSet& bindings,
                     std::optional<RoundLog>&& round_log, std::unique_ptr<OnlinePlay> round)
    : settings(set_up_with)
    , folder(game_folder)
    , land_dat(std::move(land))
    , sound(std::move(heard_with))
    , keys(std::make_unique<LiveKeys>(bindings))
    , timing(state.frame_time_scale)
    , online(std::move(round))
    , log(std::move(round_log))
    , heard(&keys->input)
    , engine(std::move(state), first_checksum, told(), live_source())
    , rounds(*this) {
    heard.sound = sound.get();
}

match_engine::CommandSource MatchPlay::live_source() {
    if (online && !online->simultaneous()) {
        return match_engine::NetworkSource{.session = &online->session(), .input = keys.get()};
    }

    return match_engine::LiveSource{.input = keys.get()};
}

match_engine::EngineOptions MatchPlay::told() {
    match_engine::EngineOptions options{.clock = [this] { return clock_ticks(now_ms); },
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

// The pointer's motion that moves the camera at rest: WA's, faster than its
// camera unlock speed (CameraUnlockMouseSpeed), but any a gamepad's stick
// made, whose few pixels a frame, on a fast screen or zoomed in, never are
// as fast. A mouse's motion in a frame the stick moved the pointer too goes
// with it. A camera that may not move (camera_rest below 0) stays put.
std::int32_t MatchPlay::pan_threshold(const controls::Devices& devices) {
    return devices.steered() ? 0 : controls::camera_unlock_threshold(controls::DEFAULT_CAMERA_UNLOCK_SPEED);
}

std::uint64_t MatchPlay::clock_ticks(std::uint64_t ms) { return ms * CLOCK_TICKS_A_SECOND / MS_A_SECOND; }

// From the first checksum that differs the match is no longer the recorded
// one: the recorded keys play on in a match that went another way.
void MatchPlay::check(const sim::MatchState& state, std::span<const match_engine::FedCommand> fed) {
    // Only a recording's steps are checked.
    match_engine::ReplayChecks& recorded = checks.value();
    if (recorded.divergence() || recorded.heard(state, fed)) {
        return;
    }

    const match_engine::Divergence& parted = recorded.divergence().value();
    spdlog::warn("the match parts from its recording at step {}: {}; from here on it may not show what was played",
                 parted.step + 1, parting(parted));
}

void MatchPlay::tick_display(std::size_t ticks) {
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

void MatchPlay::hear_view() {
    for (const sim::SoundQueued& queued : world->take_sounds()) {
        if (heard.sound != nullptr) {
            heard.sound->on_event(queued);
        }
    }
}

void MatchPlay::hear_fade() {
    if (heard.sound != nullptr) {
        heard.sound->set_fade(engine.round_end_fade());
    }
}

void MatchPlay::follow_end() {
    if (end) {
        stop_sound();
    }
}

void MatchPlay::stop_sound() {
    if (heard.sound != nullptr) {
        heard.sound->end();
        heard.sound = nullptr;
        sound.reset();
    }
}

void MatchPlay::follow_escape_menu(controls::Devices& devices) {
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

void MatchPlay::read_keys(controls::Devices& devices) {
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

void MatchPlay::show_action(const controls::LocalAction& action) {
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

void MatchPlay::read_playback_keys(controls::Devices& devices) {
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

void MatchPlay::show_chat_lines() {
    const std::vector<sim::Command> lines = engine.take_heard_lines();
    if (world && keys) {
        world->hear_chat(lines, keys->input.chat());
    }
}

void MatchPlay::playback_frames() {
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

bool MatchPlay::fast() const { return skipping || engine.match().data.frame.frame < mark; }

FrameTimes MatchPlay::times() const {
    return {// An ended match stays where its last step left it.
            .toward_next = end ? 0 : timing.toward_next(),
            .ticks = static_cast<std::int32_t>(ticks_shown),
            .time = static_cast<std::int32_t>(time_shown),
            .frame_count_offset = engine.frame_count_offset(),
            .replay_armed_frame = static_cast<std::int32_t>(engine.replay_armed_frame()),
            .round_end_fade = engine.round_end_fade(),
            .replay_fade = engine.replay_fade()};
}

void MatchPlay::frame() {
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

void MatchPlay::live_frame(controls::Devices& devices) {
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

void MatchPlay::close_escape_menu() {
    while (engine.menu() != match_engine::EngineMenu::CLOSED) {
        engine.close_menu();
    }

    if (keys) {
        escape_menu.release_focus(keys->input.focus());
    }
}

bool MatchPlay::stops_unported() {
    const auto& unported = engine.match().unported.parts;
    if (unported.empty()) {
        return false;
    }

    end = MatchEnd::UNPORTED_STEP;
    spdlog::warn("the match stops at step {}: the sim doesn't do {} yet", steps, joined(unported));
    return true;
}

void MatchPlay::warn_of_unported(std::span<const std::string_view> unported) {
    if (!unported.empty() && !std::exchange(input_warned, true)) {
        spdlog::warn("this machine's keys reached what they don't do yet: {}", joined(unported));
    }
}

void MatchPlay::reach_first_gate() {
    const sim::MatchState& state = engine.match();
    NobodyPlays nobody(online_peers);
    while (!sim::round_waiting(state)) {
        const sim::RoundEndQuery round_end = sim::round_end_query(state);
        if (round_end.decided || round_end.seen_over || engine.phase() != match_engine::EnginePhase::PLAYING) {
            break;
        }

        const std::size_t taken = engine.frame(nobody);
        steps += taken;
        if (stops_unported() || taken == 0) {
            break;
        }
    }

    engine.set_live_input(keys.get());
}

void MatchPlay::show_world(std::int32_t width, std::int32_t height, const MatchLook& look) {
    world = std::make_unique<MatchWorld>(*resources, settings, engine.match(), width, height, look, backend,
                                         look.global_illumination_on());
    heard.world = world.get();
    shown = Shown{.width = width, .height = height, .look = look};
    // The weapon panel measures font 15 once the round's fonts are loaded,
    // before the match's first step.
    if (keys) {
        controls::MatchInput& input = keys->input;
        panel_line_height = resources->panel_line_height();
        input.set_panel_line_height(panel_line_height);
        set_up_chat(input.chat(), settings, online != nullptr, height);
        chat_host = std::make_unique<ScreenChatHost>(width, height, resources->fonts());
        input.set_chat_host(chat_host.get());
        world->show_chat(input.chat());
    }
}

}  // namespace wh::game
