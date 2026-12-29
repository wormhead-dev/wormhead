// SPDX-License-Identifier: GPL-3.0-or-later
// The match as it plays (match/match_play.hh).
#include <match/match_play.hh>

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
    , stage_timing(state.frame_time_scale)
    , heard(nullptr)
    , checks(std::in_place, first_checksum)
    , engine(std::move(state), first_checksum, told(), match_engine::ReplaySteps(commands, runs_frames)) {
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
    , stage_timing(state.frame_time_scale)
    , online(std::move(round))
    , log(std::move(round_log))
    , heard(&keys->input)
    , engine(std::move(state), first_checksum, told(), live_source()) {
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

void MatchPlay::stage_tick_display(std::size_t ticks) {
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

void MatchPlay::advance_stage(std::uint64_t now, controls::Devices& devices) {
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

void MatchPlay::advance_play_out(std::uint64_t now, controls::Devices& devices) {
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

void MatchPlay::close_escape_menu() {
    while (engine.menu() != match_engine::EngineMenu::CLOSED) {
        engine.close_menu();
    }

    if (keys) {
        escape_menu.release_focus(keys->input.focus());
    }
}

void MatchPlay::start_online_play_out(const protocol::session::RoundResult& result) {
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

void MatchPlay::begin_play_out(const RoundInputs& inputs, std::size_t round) {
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

void MatchPlay::check_peers_match(const protocol::session::RoundResult& result) {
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

void MatchPlay::end_play_out() {
    heard.extra = nullptr;
    engine.set_live_input(keys.get());
    if (playback) {
        playback->keep(team_controls);
    }

    playback.reset();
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

void MatchPlay::show_world(std::int32_t width, std::int32_t height, const MatchLook& look) {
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

}  // namespace wh::game
