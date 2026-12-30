// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/recording_stage.hh>

#include <wh/match_engine/engine_options.hh>
#include <wh/math/wrapping.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

namespace wh::game {

RecordingStage::Input::Input(const controls::MatchInput& live, const sim::MatchState& match, std::int32_t team,
                             sim::SessionPeers peers, std::int32_t panel_line_height,
                             const controls::RecordedInput* kept)
    : opening(match, static_cast<std::uint8_t>(1U << static_cast<std::uint32_t>(team - 1)))
    , controls(round_controls(match, {}, team, panel_line_height, kept))
    , live_(live)
    , capture_(live_, opening.gated())
    , peers_(peers) {
    controls.set_shown(true);
    // The chat line is shown as it was, shut: what is typed goes nowhere here.
    controls::ChatLine& chat = controls.input().chat();
    chat = live.chat();
    chat.open = false;
    chat.start_request = false;
    chat.keyboard = {};
    chat.pointer = {};
}

void RecordingStage::Input::begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame) {
    // While the round's own panel is open, a control it shares with the worm
    // is the panel's.
    live_.follow_panel(controls.input().panel());
    const controls::ActionFrame sampled = capture_.sample(devices, engine_frame);
    controls::Pointer::commit(devices);
    const controls::ActionFrame before = std::exchange(next_, sampled);
    next_.motion.dx = math::wrapping_add(before.motion.dx, sampled.motion.dx);
    next_.motion.dy = math::wrapping_add(before.motion.dy, sampled.motion.dy);
    for (std::size_t word = 0; word < controls::ACTION_WORDS; ++word) {
        next_.repeated.words().at(word) |= before.repeated.words().at(word);
    }

    next_.engine.elapsed = static_cast<std::int32_t>(
        std::clamp<std::int64_t>(std::int64_t{before.engine.elapsed} + std::int64_t{sampled.engine.elapsed}, 0,
                                 protocol::session::ROUND_MAX_FRAME_ELAPSED));
}

std::vector<sim::Command> RecordingStage::Input::produce(const sim::MatchState& state) {
    std::vector<sim::Command> commands;
    if (opening.holds(state, commands)) {
        return commands;
    }

    controls.push(next_);
    next_.motion = {};
    next_.repeated = {};
    next_.engine.elapsed = 0;
    std::ranges::move(controls.produce(state), std::back_inserter(commands));
    return commands;
}

sim::LocalInput RecordingStage::Input::keys(const sim::MatchState& state) {
    // The controls have nothing to show before their first frame.
    sim::LocalInput local = controls.log().empty() ? sim::LocalInput{} : controls.keys(state);
    local.peers = peers_;
    return local;
}

void RecordingStage::Observer::on_event(const sim::MatchEvent& event) noexcept {
    if (stage->input_) {
        stage->input_->hear(event);
    }

    if (stage->world_) {
        stage->world_->on_event(event);
    }

    if (stage->sound_) {
        stage->sound_->on_event(event);
    }
}

RecordingStage::RecordingStage(Picture picture, std::unique_ptr<Input> input, std::int32_t team,
                               std::uint32_t start_checksum)
    : start_checksum_(start_checksum)
    , team_(team)
    , resources_(std::move(picture.resources))
    , world_(std::move(picture.world))
    , sound_(std::move(picture.sound))
    , input_(std::move(input)) {}

RecordingStage::~RecordingStage() {
    if (sound_) {
        sound_->end();
    }
}

std::expected<std::unique_ptr<RecordingStage>, std::string> RecordingStage::start(
    const sim::MatchState& real_match, const sim::SettingsBlock& settings, std::uint32_t start_checksum,
    const controls::MatchInput& live_input, MatchResources& resources, const MatchWorld& world,
    const std::shared_ptr<sound::MatchSound>& sound, match_engine::Clock clock, std::int32_t width, std::int32_t height,
    sim::SessionPeers peers, const TeamControls* kept) {
    const auto team = static_cast<std::int32_t>(sim::round_team(real_match, real_match.settings.local_player));
    if (team == 0) {
        return std::unexpected("the recording stage has no local team");
    }

    // Value-copy directly so ObjectIds stay aligned with MatchTransient,
    // MatchView and ClassicDirector rather than being renumbered by read_state.
    auto copy = std::make_unique<sim::MatchState>(real_match);

    auto resources_copy = resources.clone_for_stage(settings, live_input.chat(), width, height);
    if (!resources_copy) {
        return std::unexpected(std::move(resources_copy.error()));
    }

    auto world_copy = world.clone_for_stage(*copy, **resources_copy);
    std::shared_ptr<sound::MatchSound> sound_copy;
    if (sound) {
        sound_copy = sound->copy();
    }

    auto input = std::make_unique<Input>(live_input, real_match, team, peers, (*resources_copy)->panel_line_height(),
                                         kept != nullptr ? kept->of(team) : nullptr);
    return play(
        std::move(copy),
        {.resources = std::move(*resources_copy), .world = std::move(world_copy), .sound = std::move(sound_copy)},
        std::move(input), team, start_checksum, std::move(clock));
}

std::expected<std::unique_ptr<RecordingStage>, std::string> RecordingStage::start_unseen(
    const sim::MatchState& real_match, std::uint32_t start_checksum, const controls::MatchInput& live_input,
    std::int32_t panel_line_height, match_engine::Clock clock, sim::SessionPeers peers, const TeamControls* kept) {
    const auto team = static_cast<std::int32_t>(sim::round_team(real_match, real_match.settings.local_player));
    if (team == 0) {
        return std::unexpected("the recording stage has no local team");
    }

    auto input = std::make_unique<Input>(live_input, real_match, team, peers, panel_line_height,
                                         kept != nullptr ? kept->of(team) : nullptr);
    return play(std::make_unique<sim::MatchState>(real_match), {}, std::move(input), team, start_checksum,
                std::move(clock));
}

std::unique_ptr<RecordingStage> RecordingStage::play(std::unique_ptr<sim::MatchState> copy, Picture picture,
                                                     std::unique_ptr<Input> input, std::int32_t team,
                                                     std::uint32_t start_checksum, match_engine::Clock clock) {
    auto stage =
        std::unique_ptr<RecordingStage>(new RecordingStage(std::move(picture), std::move(input), team, start_checksum));

    match_engine::EngineOptions options;
    options.clock = std::move(clock);
    options.observer = &stage->observer_;
    options.after_step = [owner = stage.get()](const sim::MatchState& state, const match_engine::TakenStep& /*step*/) {
        if (owner->world_) {
            owner->world_->after_step(state);
        }

        if (owner->sound_) {
            owner->sound_->end_step(state);
        }
    };
    options.after_reload = [owner = stage.get()](const sim::MatchState&) {
        if (owner->world_) {
            owner->world_->reloaded();
        }

        if (owner->sound_) {
            owner->sound_->reload();
        }
    };
    options.display_tick = [owner = stage.get()](const sim::MatchState& state) {
        if (owner->world_) {
            owner->world_->display_tick(state);
            for (const sim::SoundQueued& queued : owner->world_->take_sounds()) {
                owner->hear_sound_queued(queued);
            }
        }
    };

    stage->engine_ = std::make_unique<match_engine::Engine>(std::move(*copy), start_checksum, std::move(options));
    return stage;
}

void RecordingStage::begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame) {
    input_->begin_frame(devices, engine_frame);
}

match_engine::EngineFrame RecordingStage::step() {
    const std::size_t steps = engine_->frame(*input_);
    return {.steps = steps,
            .outcome = steps != 0 ? match_engine::FrameOutcome::STEPPED : match_engine::FrameOutcome::HELD};
}

bool RecordingStage::over() const {
    const RoundOpening& opening = input_->opening;
    if (!opening.gated()) {
        // A surrender can stop the private match before Settle's frame limit.
        return engine_->phase() == match_engine::EnginePhase::STOPPED;
    }

    return engine_->phase() != match_engine::EnginePhase::PLAYING || opening.over(match()) ||
           (opening.opened(match()) && match().data.frame.turn_team == 0);
}

std::optional<std::int32_t> RecordingStage::time_left_ms() const {
    const RoundOpening& opening = input_->opening;
    if (!opening.gated() || !opening.opened(match())) {
        return std::nullopt;
    }

    return sim::round_time_left_ms(match(), static_cast<std::uint32_t>(team_));
}

void RecordingStage::hear_sound_queued(const sim::SoundQueued& queued) {
    if (sound_) {
        sound_->on_event(queued);
    }
}

}  // namespace wh::game
