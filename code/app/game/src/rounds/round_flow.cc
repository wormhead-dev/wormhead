// SPDX-License-Identifier: GPL-3.0-or-later
// The rounds of simultaneous turns on a match as it plays
// (rounds/round_flow.hh).
#include <rounds/round_flow.hh>

#include <match/engine_timing.hh>
#include <match/frame_slew.hh>
#include <match/live_keys.hh>
#include <match/match_play.hh>
#include <match/sound_hooks.hh>
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_codec.hh>
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <world/match_world.hh>

#include <wh/audio/director/listener.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/commands/recorded_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/lost_turn.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sound/match_sound.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

using protocol::session::RoundPhase;

}  // namespace

RoundFlow::RoundFlow(MatchPlay& play) : play_(play), stage_timing_(play.engine.match().frame_time_scale) {}

// The match's observer hears the play-out's controls no more.
RoundFlow::~RoundFlow() { play_.heard.extra = nullptr; }

void RoundFlow::before_frame() {
    if (!simultaneous() || play_.end) {
        clear();
        return;
    }

    // A match not shown yet has nobody at it, and its first round isn't open
    // yet: nothing is committed until it is shown, or played unseen.
    if (!play_.attended() || playing_out() || online_round_phase() != RoundPhase::COMMITTING) {
        refresh_waiting();
        return;
    }

    if (active_round_ != round_number()) {
        reset_for_round();
    }

    if (online_round_submitted()) {
        submitted_ = true;
        refresh_waiting();
        return;
    }

    if (submitted_ || discarded_ || failed_submit_ || recording_stage()) {
        refresh_waiting();
        return;
    }

    if (online_local_team() == 0) {
        submit_empty();
        refresh_waiting();
        return;
    }

    if (const auto started = start_recording_stage(); !started) {
        spdlog::warn("could not start recording stage for simultaneous round {}: {}", round_number(), started.error());
        lose_turn();
    }

    refresh_waiting();
}

void RoundFlow::after_frame() {
    if (!simultaneous() || play_.end) {
        clear();
        return;
    }

    if (playing_out()) {
        waiting_ = false;
        return;
    }

    const RoundPhase phase = online_round_phase();
    if (phase != RoundPhase::COMMITTING) {
        if (recording_stage()) {
            if (const auto discarded = finish_recording_stage(); !discarded) {
                spdlog::warn("could not discard recording stage for simultaneous round {}: {}", round_number(),
                             discarded.error());
            }

            discarded_ = true;
        }

        refresh_waiting();
        return;
    }

    // Play-out finished and incremented round_number() inside this frame;
    // the next before_frame() prepares the new round.
    if (active_round_ != round_number()) {
        waiting_ = false;
        return;
    }

    if (online_round_submitted()) {
        submitted_ = true;
    }

    if (recording_done()) {
        submit_recorded();
    }

    refresh_waiting();
}

void RoundFlow::retire() {
    if (stage_) {
        if (const auto discarded = finish_recording_stage(); !discarded) {
            spdlog::warn("could not end the recording stage as the match finished: {}", discarded.error());
        }
    }

    if (playback_) {
        end_play_out();
    }

    clear();
    lost_turn_.reset();
}

bool RoundFlow::frame(std::uint64_t now_ms, controls::Devices& devices) {
    if (play_.online && !play_.end && play_.online->simultaneous()) {
        if (play_.online->round_phase() == protocol::session::RoundPhase::HOST_LOST) {
            if (stage_) {
                if (const auto discarded = finish_recording_stage(); !discarded) {
                    spdlog::warn("could not end the recording stage after losing the host: {}", discarded.error());
                }
            }

            end_play_out();
            play_.close_escape_menu();
            play_.end = MatchEnd::HOST_LOST;
            play_.follow_end();
            spdlog::info("the host was lost during a simultaneous round at step {}", play_.steps);
            return true;
        }

        if (stage_) {
            if (const auto completed = play_.online->take_completed_round()) {
                if (const auto discarded = finish_recording_stage(); !discarded) {
                    spdlog::warn("could not end the recording stage for completed round: {}", discarded.error());
                }

                start_online_play_out(*completed);
                return true;
            }
        }
    }

    if (stage_) {
        advance_stage(now_ms, devices);
        return true;
    }

    if (playback_) {
        advance_play_out(now_ms, devices);
        return true;
    }

    if (!play_.online || !play_.online->simultaneous()) {
        return false;
    }

    advance_waiting(now_ms, devices);
    return true;
}

void RoundFlow::advance_waiting(std::uint64_t now_ms, controls::Devices& devices) {
    play_.now_ms = now_ms;
    // After a local Quit while waiting, step the fade frames to STOPPED so
    // the match ends cleanly instead of freezing in FADING.
    if (play_.engine.phase() == match_engine::EnginePhase::FADING) {
        const std::size_t frames = play_.clock.advance(now_ms);
        if (!play_.minimized) {
            play_.tick_display(frames);
            const std::size_t taken = play_.run_frames([this, &devices] {
                play_.keys->devices = &devices;
                static_cast<void>(play_.engine.frame(*play_.keys));
                play_.keys->devices = nullptr;
                if (play_.engine.phase() == match_engine::EnginePhase::STOPPED) {
                    if (play_.online->session().host() && play_.online->has_pending_round_delivery()) {
                        play_.online->begin_final_drain();
                    } else {
                        play_.end = MatchEnd::ROUND_ENDED;
                        spdlog::info("the round ended while waiting at step {}", play_.steps);
                    }
                }
            });
            play_.engine.display_frame(static_cast<std::int32_t>(taken));
            play_.follow_end();
        }

        return;
    }

    if (!play_.end && play_.engine.phase() == match_engine::EnginePhase::STOPPED) {
        if (!play_.online->final_drain_active()) {
            play_.end = MatchEnd::ROUND_ENDED;
            play_.follow_end();
            spdlog::info("the final online round drain completed at step {}", play_.steps);
        }

        return;
    }

    // A round closed before the match is shown waits for that: a match can't be
    // shown once it has played a step.
    if (!play_.end && play_.attended()) {
        if (const auto completed = play_.online->take_completed_round()) {
            start_online_play_out(*completed);
            return;
        }
    }

    const std::size_t frames = play_.clock.advance(now_ms);
    if (play_.minimized) {
        return;
    }

    if (!play_.end) {
        play_.follow_escape_menu(devices);
    }

    play_.tick_display(frames);
    play_.follow_end();
}

std::expected<void, std::string> RoundFlow::start_recording_stage() {
    if (stage_) {
        return std::unexpected("the recording stage is already running");
    }

    if (playback_) {
        return std::unexpected("the round is playing out");
    }

    if (play_.online && !play_.online->simultaneous()) {
        return std::unexpected("the recording stage needs an offline match or a simultaneous online round");
    }

    if (play_.online && play_.online->simultaneous() &&
        (play_.online->round_phase() != protocol::session::RoundPhase::COMMITTING || play_.online->round_submitted())) {
        return std::unexpected("the online round is not accepting a new recording");
    }

    if (play_.keys == nullptr || !play_.attended() || play_.end) {
        return std::unexpected("nobody plays the match");
    }

    stage_clock_ = FrameClock{};
    stage_timing_ = EngineTiming(play_.engine.match().frame_time_scale);
    stage_now_ms_ = play_.now_ms;
    stage_ticks_shown_ = play_.ticks_shown;
    stage_time_shown_ = play_.time_shown;
    play_out_finished_ = false;

    play_.close_escape_menu();
    auto stage = make_stage();
    if (!stage) {
        return std::unexpected(std::move(stage.error()));
    }

    stage_ = std::move(*stage);
    return {};
}

std::expected<std::unique_ptr<RecordingStage>, std::string> RoundFlow::make_stage() {
    const sim::MatchState& match = play_.engine.match();
    const std::uint32_t start_checksum = sim::match_checksum(match);
    match_engine::Clock clock = [this] { return MatchPlay::clock_ticks(stage_now_ms_); };
    if (!play_.shown) {
        return RecordingStage::start_unseen(match, start_checksum, play_.keys->input, play_.panel_line_height,
                                            std::move(clock), play_.online_peers, &team_controls_);
    }

    const PictureSize size = play_.sizes ? play_.sizes->hud.value_or(play_.sizes->world)
                                         : PictureSize{.width = play_.shown->width, .height = play_.shown->height};
    return RecordingStage::start(match, play_.settings, start_checksum, play_.keys->input, *play_.resources,
                                 *play_.world, play_.sound, std::move(clock), size.width, size.height,
                                 play_.online_peers, &team_controls_);
}

bool RoundFlow::recording_stage() const { return stage_ != nullptr; }

std::expected<RoundInput, std::string> RoundFlow::finish_recording_stage() {
    if (!stage_) {
        return std::unexpected("no recording stage is running");
    }

    RoundInput input{.team = stage_->team(), .frames = stage_->log()};
    // Whoever did nothing needs no time to do it again: without a frame the
    // team's time is up as the round opens.
    if (play_.gated() && std::ranges::all_of(input.frames.frames, [](const controls::ActionFrame& frame) {
            return frame.held == controls::ActionBits{} && frame.repeated == controls::ActionBits{};
        })) {
        input.frames.frames.clear();
    }

    // Both recorders allocated TextureIds from 1 on the same GPU caches, so
    // retire the real world's ids and every id the stage still holds or queued,
    // advancing the real world's next id past them so the next upload never
    // collides with a retired id in the same frame.
    if (MatchWorld* const world = stage_->world(); world != nullptr && play_.world) {
        play_.world->forget();
        play_.world->retire_from(*world);
    }

    stage_.reset();
    return input;
}

std::expected<void, std::string> RoundFlow::play_out(const RoundInputs& inputs, std::size_t round) {
    if (stage_) {
        return std::unexpected("the recording stage is still running");
    }

    if (playback_) {
        return std::unexpected("the round is already playing out");
    }

    if (play_.online) {
        return std::unexpected("the play-out needs an offline match");
    }

    if (play_.keys == nullptr || play_.world == nullptr || play_.end) {
        return std::unexpected("the match is not playing");
    }

    for (const RoundInput& entry : inputs) {
        if (entry.team < 1 || entry.team > 6) {
            return std::unexpected("a round input names a team outside the match's six");
        }
    }

    begin_play_out(inputs, round);
    return {};
}

bool RoundFlow::playing_out() const { return playback_ != nullptr; }

bool RoundFlow::play_out_done() const { return play_out_finished_ || (playback_ != nullptr && playback_->done()); }

std::int32_t RoundFlow::online_local_team() const {
    if (!play_.online) {
        return 0;
    }

    const sim::MatchState& match = play_.engine.match();
    return static_cast<std::int32_t>(sim::round_team(match, match.settings.local_player));
}

std::size_t RoundFlow::recording_stage_frames() const { return stage_ ? stage_->log().frames.size() : std::size_t{0}; }

bool RoundFlow::recording_done() const {
    if (!stage_) {
        return false;
    }

    return stage_->over() ||
           (play_.online && (play_.online->closing() || recording_stage_frames() >= std::size_t{max_round_frames()}));
}

bool RoundFlow::recording_closed_early() const {
    return stage_ && play_.online && play_.online->closing() && !stage_->over() &&
           recording_stage_frames() < std::size_t{max_round_frames()};
}

std::optional<std::uint64_t> RoundFlow::recording_left_ms() const {
    if (!stage_ || !play_.online) {
        return std::nullopt;
    }

    const std::size_t most = max_round_frames();
    const std::uint64_t frames_left = most - std::min(recording_stage_frames(), most);
    const std::uint64_t most_left = frames_left * FrameClock::FRAME_MS;
    if (!play_.gated()) {
        return most_left;
    }

    const std::optional<std::int32_t> left = stage_->time_left_ms();
    if (!left) {
        return std::nullopt;
    }

    return std::min(most_left, static_cast<std::uint64_t>(std::max(*left, 0)));
}

bool RoundFlow::simultaneous() const { return play_.online != nullptr && play_.online->simultaneous(); }

std::uint32_t RoundFlow::round_number() const { return play_.online ? play_.online->round_number() : 0; }

std::uint16_t RoundFlow::max_round_frames() const {
    return play_.online ? play_.online->max_round_frames() : std::uint16_t{0};
}

bool RoundFlow::online_round_submitted() const { return play_.online && play_.online->round_submitted(); }

protocol::session::RoundPhase RoundFlow::online_round_phase() const {
    return play_.online ? play_.online->round_phase() : protocol::session::RoundPhase::IDLE;
}

std::expected<std::size_t, std::string> RoundFlow::submit_online_round(const RoundInput& input) {
    protocol::session::RoundNonce nonce{};
    if (!sdl::fill_random_bytes(nonce)) {
        return std::unexpected("the system random generator failed");
    }

    return submit_online_round(input, nonce);
}

std::expected<std::size_t, std::string> RoundFlow::submit_online_round(const RoundInput& input,
                                                                       const protocol::session::RoundNonce& nonce) {
    if (!play_.online || !play_.online->simultaneous()) {
        return std::unexpected("the match does not use simultaneous online rounds");
    }

    return play_.online->submit_round(input, nonce, sim::match_checksum(play_.engine.match()));
}

const std::vector<protocol::session::RoundFault>& RoundFlow::last_round_faults() const { return last_round_faults_; }

std::optional<std::uint32_t> RoundFlow::last_round_faults_round() const { return last_round_faults_round_; }

bool RoundFlow::last_round_left_out() const { return last_round_left_out_; }

const std::vector<std::uint8_t>& RoundFlow::parted_peers() const { return parted_peers_; }

std::vector<protocol::session::RoundFault> RoundFlow::take_new_round_faults() {
    const std::optional<std::uint32_t> fault_round = last_round_faults_round();
    if (!simultaneous() || !fault_round || fault_round == announced_fault_round_) {
        return {};
    }

    announced_fault_round_ = fault_round;
    return last_round_faults();
}

std::optional<LostTurn> RoundFlow::take_lost_turn() {
    const std::optional<std::uint32_t> round = last_round_faults_round();
    if (simultaneous() && round && last_round_left_out() && round != announced_left_out_round_) {
        announced_left_out_round_ = round;
        lost_turn_ = LostTurn{.loss = TurnLoss::LEFT_OUT};
    }

    return std::exchange(lost_turn_, std::nullopt);
}

std::vector<std::uint8_t> RoundFlow::take_parted_peers() {
    if (!simultaneous() || parted_peers().empty() || std::exchange(parted_announced_, true)) {
        return {};
    }

    return parted_peers();
}

MatchWorld* RoundFlow::stage_world() { return stage_ ? stage_->world() : nullptr; }

FrameTimes RoundFlow::times() const {
    if (!stage_) {
        return play_.times();
    }

    const match_engine::Engine& active = stage_->engine();
    return {// An ended match stays where its last step left it.
            .toward_next = play_.end ? 0 : stage_timing_.toward_next(),
            .ticks = static_cast<std::int32_t>(stage_ticks_shown_),
            .time = static_cast<std::int32_t>(stage_time_shown_),
            .frame_count_offset = active.frame_count_offset(),
            .replay_armed_frame = static_cast<std::int32_t>(active.replay_armed_frame()),
            .round_end_fade = active.round_end_fade(),
            .replay_fade = active.replay_fade()};
}

void RoundFlow::stage_tick_display(std::size_t ticks) {
    for (std::size_t tick = 0; tick < ticks; ++tick) {
        stage_->engine().display_tick();
    }

    MatchWorld* const world = stage_->world();
    if (stage_->sound() != nullptr) {
        stage_->sound()->set_fade(stage_->engine().round_end_fade());
        stage_->sound()->set_silence(play_.skipping, play_.mark);
        stage_->sound()->frame(stage_->match(),
                               world != nullptr ? world->listener(stage_->match()) : audio::Listener{});
        for (std::size_t tick = 0; tick < ticks; ++tick) {
            stage_->sound()->presentation(stage_->match());
        }
    }

    if (world == nullptr) {
        return;
    }

    for (std::size_t tick = 0; tick < ticks; ++tick) {
        world->display_tick(stage_->match());
        ++stage_ticks_shown_;
    }

    for (const sim::SoundQueued& queued : world->take_sounds()) {
        stage_->hear_sound_queued(queued);
    }

    const FrameSlew slew = frame_slew(stage_clock_.passed_ms());
    stage_time_shown_ += static_cast<std::uint32_t>(slew.slew.slice);
    world->chat_timing(stage_now_ms_, static_cast<std::int32_t>(ticks), slew);
    world->ease(stage_->match(), slew);
}

void RoundFlow::advance_stage(std::uint64_t now, controls::Devices& devices) {
    const std::size_t frames = stage_clock_.advance(now);
    stage_now_ms_ = now;
    play_.now_ms = now;
    if (play_.minimized) {
        return;
    }

    controls::MatchInput& input = stage_->input();
    MatchWorld* const world = stage_->world();
    stage_->begin_frame(devices, {.elapsed = stage_timing_.elapsed(stage_clock_.passed_ms()),
                                  .records = false,
                                  .online = false,
                                  .replay_again = stage_->engine().reload_due(),
                                  .pan_threshold = MatchPlay::pan_threshold(devices),
                                  .camera_rest = world != nullptr ? world->camera_rest() : 0,
                                  .phase = std::to_underlying(stage_->engine().phase())});
    stage_tick_display(frames);
    const std::size_t taken = run_stage_frames();
    if (taken > 0 && play_.online) {
        play_.online->note_progress();
    }

    // What the recorded frames asked of the screen.
    const std::vector<controls::LocalAction> actions = input.take_local_actions();
    hear_keys(actions, stage_->sound());
    hear_panel(input.take_cues(), stage_->sound());
    stage_->engine().display_frame(static_cast<std::int32_t>(taken));
    if (world == nullptr) {
        return;
    }

    for (const controls::LocalAction& action : actions) {
        if (const auto* pan = std::get_if<controls::CameraPan>(&action)) {
            world->pan_camera(pan->dx, pan->dy);
        } else if (const auto* faces = std::get_if<controls::CursorArrowFaces>(&action)) {
            world->cursor_moved(stage_->match(), faces->team, faces->x);
        } else if (const auto* cycled = std::get_if<controls::CycleScreenMode>(&action)) {
            world->cycle_screen_mode(stage_->match(), cycled->mode);
        } else if (std::holds_alternative<controls::ToggleEnergyBars>(action)) {
            world->toggle_energy_bars();
        } else if (std::holds_alternative<controls::CloseChat>(action) ||
                   std::holds_alternative<controls::CloseChatHistory>(action)) {
            world->hush_phone();
        }
    }

    world->set_free_look(input.camera_tracking());
    world->follow_chat(input.chat(), input.away());
    world->follow_panel(stage_->match(), input.panel(), input.focus().pointer);
}

void RoundFlow::advance_play_out(std::uint64_t now, controls::Devices& devices) {
    const std::size_t frames = play_.clock.advance(now);
    play_.now_ms = now;
    // The play-out goes on while the window is minimised, unseen: the other
    // players wait for this machine's next recording.
    if (play_.minimized) {
        play_.engine.suspend_display(false);
    } else {
        play_.tick_display(frames);
    }

    const std::uint64_t allowed_ns = play_.timing.allowance_ns(play_.clock.passed_ms());
    const std::uint64_t started_ns = sdl::ticks_ns();
    const std::size_t due = play_.timing.frames(play_.clock.passed_ms());
    std::size_t taken = 0;
    while (taken < due && !play_.end && playback_) {
        play_.hear_fade();
        const std::size_t play_steps = play_.engine.frame(*playback_);
        if (play_steps > 0) {
            play_.keys->input.settle(play_.engine.match(), devices);
        }

        play_.steps += play_steps;
        ++taken;
        if (play_.stops_unported()) {
            end_play_out();
            break;
        }

        if (play_.engine.phase() == match_engine::EnginePhase::STOPPED) {
            end_play_out();
            if (play_.online && play_.online->simultaneous() && play_.online->session().host() &&
                play_.online->has_pending_round_delivery()) {
                play_.online->begin_final_drain();
                spdlog::info("draining final online round messages before ending at step {}", play_.steps);
            } else {
                play_.end = MatchEnd::ROUND_ENDED;
                spdlog::info("the round ended during play-out at step {}", play_.steps);
            }
            break;
        }

        // Once the round is decided, keep stepping through manager_update's
        // announcements and the engine's FADING frames until STOPPED.
        const sim::RoundEndQuery round_end = sim::round_end_query(play_.engine.match());
        if (play_.engine.phase() == match_engine::EnginePhase::PLAYING && !round_end.decided && !round_end.seen_over &&
            playback_->over(play_.engine.match())) {
            play_out_finished_ = true;
            end_play_out();
            if (play_.online && play_.online->simultaneous()) {
                play_.online->next_round();
            }

            spdlog::info("the play-out finished at step {}", play_.steps);
            break;
        }

        if (sdl::ticks_ns() - started_ns > allowed_ns) {
            break;
        }
    }

    if (taken > 0 && play_.online) {
        play_.online->note_progress();
    }

    play_.engine.suspend_display(play_.minimized);
    play_.engine.display_frame(static_cast<std::int32_t>(taken));
    play_.show_chat_lines();
    play_.follow_end();
}

void RoundFlow::start_online_play_out(const protocol::session::RoundResult& result) {
    play_.close_escape_menu();
    last_round_faults_ = result.left_peers;
    last_round_faults_round_ = result.round;
    const std::int32_t local_player = play_.engine.match().settings.local_player;
    last_round_left_out_ =
        sim::round_team(play_.engine.match(), local_player) != 0 &&
        std::ranges::none_of(result.accepted, [&](const auto& entry) { return entry.peer == local_player; });
    check_peers_match(result);
    const RoundInputs inputs = decode_round_inputs(result.verified);

    // Every surviving machine applies the exact same leaves, and the play-out
    // makes the leavers' teams surrender at the same step on all of them. Until
    // then it has the leavers as still playing, so that no machine makes their
    // teams surrender by itself, as a match does whose session lost a player.
    const sim::SessionPeers peers_before_leave = play_.online_peers;
    std::vector<std::int32_t> leavers;
    const sim::Settings& match_settings = play_.engine.match().settings;
    const std::size_t team_count = std::min<std::size_t>(match_settings.team_count, match_settings.roster.size());
    for (const protocol::session::RoundFault& fault : result.left_peers) {
        if (fault.peer < play_.online_peers.present.size()) {
            play_.online_peers.present.at(fault.peer) = false;
            play_.online_peers.playing.at(fault.peer) = false;
        }

        sim::peer_left(play_.engine.match(), static_cast<std::int32_t>(fault.peer), sim::LeaveReason::LEFT);
        for (std::size_t team = 0; team < team_count; ++team) {
            if (match_settings.roster.at(team).player == static_cast<std::int8_t>(fault.peer) &&
                play_.engine.match().data.teams.teams.at(team).eliminated == 0) {
                leavers.push_back(static_cast<std::int32_t>(team + 1));
            }
        }
    }

    begin_play_out(inputs, result.round);
    playback_->set_leavers(play_.engine.match(), std::move(leavers));
    playback_->set_peers(play_.online_peers, peers_before_leave);
}

void RoundFlow::begin_play_out(const RoundInputs& inputs, std::size_t round) {
    const sim::MatchState& match = play_.engine.match();
    const auto local_team = static_cast<std::int32_t>(sim::round_team(match, match.settings.local_player));
    play_.clock = FrameClock{};
    play_.timing.drop_left();
    play_out_finished_ = false;
    playback_ = std::make_unique<RoundPlayback>(
        match, inputs, local_team, RoundPlaybackOptions{.round = round, .panel_line_height = play_.panel_line_height},
        &team_controls_);
    play_.heard.extra = playback_.get();
}

void RoundFlow::check_peers_match(const protocol::session::RoundResult& result) {
    parted_peers_.clear();
    const std::uint32_t own = sim::match_checksum(play_.engine.match());
    for (const protocol::session::CloseEntry& entry : result.accepted) {
        if (entry.start_checksum != own) {
            parted_peers_.push_back(entry.peer);
            spdlog::error("round {}: the match of player {} parted from this machine's ({:08X} against {:08X})",
                          result.round, entry.peer, entry.start_checksum, own);
        }
    }
}

void RoundFlow::end_play_out() {
    play_.heard.extra = nullptr;
    play_.engine.set_live_input(play_.keys.get());
    if (playback_) {
        playback_->keep(team_controls_);
    }

    playback_.reset();
}

std::size_t RoundFlow::run_stage_frames() {
    const std::uint64_t allowed_ns = stage_timing_.allowance_ns(stage_clock_.passed_ms());
    const std::uint64_t started_ns = sdl::ticks_ns();
    const std::size_t due = stage_timing_.frames(stage_clock_.passed_ms());
    std::size_t taken = 0;
    while (taken < due && !stage_->over() && stage_->engine().phase() != match_engine::EnginePhase::STOPPED) {
        static_cast<void>(stage_->step());
        ++taken;
        if (sdl::ticks_ns() - started_ns > allowed_ns) {
            break;
        }
    }

    return taken;
}

void RoundFlow::clear() {
    active_round_.reset();
    submitted_ = false;
    discarded_ = false;
    failed_submit_ = false;
    waiting_ = false;
}

void RoundFlow::reset_for_round() {
    active_round_ = round_number();
    submitted_ = online_round_submitted();
    discarded_ = false;
    failed_submit_ = false;
    waiting_ = false;
}

void RoundFlow::submit_empty() {
    if (const auto submitted = submit_online_round({.team = 0, .frames = {}}); !submitted) {
        spdlog::warn("could not submit empty commit for simultaneous round {}: {}", round_number(), submitted.error());
        failed_submit_ = true;
        return;
    }

    submitted_ = true;
}

void RoundFlow::submit_recorded() {
    const bool closed_early = recording_closed_early();
    auto input = finish_recording_stage();
    if (!input) {
        spdlog::error("could not finish recording stage for simultaneous round {}: {}", round_number(), input.error());
        lose_turn();
        return;
    }

    // A frame that caught up several steps may have gone past the longest
    // recording.
    const std::size_t max_frames = max_round_frames();
    if (input->frames.size() > max_frames) {
        input->frames.frames.resize(max_frames);
    }

    const auto sent = submit_online_round(*input);
    if (!sent) {
        spdlog::error("could not submit simultaneous round {}: {}", round_number(), sent.error());
        lose_turn();
        return;
    }

    if (*sent < input->frames.size()) {
        lost_turn_ = LostTurn{.loss = TurnLoss::CUT_SHORT,
                              .seconds_sent = static_cast<std::uint32_t>(*sent / std::size_t{sim::FRAMES_A_SECOND})};
    } else if (closed_early) {
        lost_turn_ = LostTurn{.loss = play_.minimized ? TurnLoss::MINIMISED : TurnLoss::TIME_OVER};
    }

    submitted_ = true;
}

// The player is told, and the others don't wait for a turn that never comes.
void RoundFlow::lose_turn() {
    lost_turn_ = LostTurn{.loss = TurnLoss::NOT_SENT};
    submit_empty();
}

void RoundFlow::refresh_waiting() {
    if (playing_out() || play_.end) {
        waiting_ = false;
        return;
    }

    const RoundPhase phase = online_round_phase();
    waiting_ = phase == RoundPhase::REVEALING || (phase == RoundPhase::COMMITTING && submitted_);
}

}  // namespace wh::game
