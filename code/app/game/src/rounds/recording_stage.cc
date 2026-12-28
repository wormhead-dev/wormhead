// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/recording_stage.hh>

#include <rounds/round_playback.hh>

#include <wh/match_engine/engine_options.hh>
#include <wh/math/wrapping.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace wh::game {

std::optional<std::int32_t> RecordingStage::local_team(const sim::MatchState& match) {
    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && team->block.player == match.settings.local_player &&
            team->block.team >= 1 && team->block.team <= 6 &&
            match.data.teams.teams.at(static_cast<std::size_t>(team->block.team - 1)).eliminated == 0) {
            if (match.defer_next_simultaneous_window && match.data.teams.worm_awaiting_spawn != 0 &&
                static_cast<std::uint32_t>(team->block.team) != match.data.frame.turn_team) {
                continue;
            }

            return team->block.team;
        }
    }

    return std::nullopt;
}

RecordingStage::Input::Input(const controls::MatchInput& live, std::int32_t team, sim::SessionPeers peers)
    : input(live)
    , capture(input)
    , peers_(peers) {
    // The private copy has no chat host: a typed character is not measured
    // against the real front end's screen, and only this team's commands are
    // made.
    input.set_chat_host(nullptr);
    input.set_only_team(team);
}

void RecordingStage::Input::begin_frame(const sim::MatchState& state, controls::Devices& live_devices,
                                        const controls::EngineFrame& engine_frame) {
    devices = &live_devices;
    const controls::ActionFrame sampled = capture.sample(live_devices, engine_frame);
    const std::int32_t dx = math::wrapping_sub(sampled.motion.dx, last_uncommitted_motion_.dx);
    const std::int32_t dy = math::wrapping_sub(sampled.motion.dy, last_uncommitted_motion_.dy);
    pending_motion_.dx = math::wrapping_add(pending_motion_.dx, dx);
    pending_motion_.dy = math::wrapping_add(pending_motion_.dy, dy);
    for (std::size_t word = 0; word < controls::ACTION_WORDS; ++word) {
        pending_repeated_.words().at(word) |= sampled.repeated.words().at(word);
    }

    const std::int64_t next_elapsed = std::int64_t{pending_elapsed_} + std::int64_t{sampled.engine.elapsed};
    pending_elapsed_ = static_cast<std::int32_t>(
        std::clamp<std::int64_t>(next_elapsed, 0, protocol::session::ROUND_MAX_FRAME_ELAPSED));
    first_frame_ = sampled;
    first_frame_.motion = pending_motion_;
    first_frame_.repeated = pending_repeated_;
    first_frame_.engine.elapsed = pending_elapsed_;
    input.frame(state, live_devices, engine_frame);
    last_uncommitted_motion_ = live_devices.motion();
    step_index_ = 0;
    frame_ = first_frame_;
}

void RecordingStage::Input::prepare_step() {
    if (step_index_ == 0) {
        frame_ = first_frame_;
    } else {
        // The pointer's motion, repeated strokes and elapsed time belong to
        // the first logged step; later steps hold the same actions.
        frame_ = first_frame_;
        frame_.motion = {};
        frame_.repeated = {};
        frame_.engine.elapsed = 0;
    }
}

void RecordingStage::Input::commit_step() {
    pending_motion_ = {};
    pending_repeated_ = {};
    pending_elapsed_ = 0;
    ++step_index_;
}

std::vector<sim::Command> RecordingStage::Input::produce(const sim::MatchState& state) {
    std::vector<sim::Command> commands = input.produce(state, *devices);
    // produce_cursor may commit motion that input.frame() left uncommitted.
    last_uncommitted_motion_ = devices->motion();
    return commands;
}

sim::LocalInput RecordingStage::Input::keys(const sim::MatchState& state) {
    sim::LocalInput local = input.local_input(state, *devices);
    local.peers = peers_;
    return local;
}

std::vector<sim::PlacementProbe> RecordingStage::Input::probes() { return input.take_probes(); }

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

RecordingStage::RecordingStage(std::unique_ptr<MatchResources> resources, std::unique_ptr<MatchWorld> world,
                               std::shared_ptr<sound::MatchSound> sound, std::unique_ptr<Input> input,
                               std::unique_ptr<match_engine::Engine> engine, std::int32_t team,
                               std::uint32_t start_checksum)
    : start_checksum_(start_checksum)
    , team_(team)
    , resources_(std::move(resources))
    , world_(std::move(world))
    , sound_(std::move(sound))
    , input_(std::move(input))
    , engine_(std::move(engine)) {}

RecordingStage::~RecordingStage() {
    if (sound_) {
        sound_->end();
    }
}

std::expected<std::unique_ptr<RecordingStage>, std::string> RecordingStage::start(
    const sim::MatchState& real_match, const sim::SettingsBlock& settings, std::uint32_t start_checksum,
    const controls::MatchInput& live_input, MatchResources& resources, const MatchWorld& world,
    const std::shared_ptr<sound::MatchSound>& sound, match_engine::Clock clock, std::int32_t width, std::int32_t height,
    sim::SessionPeers peers) {
    const std::optional<std::int32_t> team = local_team(real_match);
    if (!team) {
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

    auto input = std::make_unique<Input>(live_input, *team, peers);
    if (real_match.defer_next_simultaneous_window && real_match.data.teams.worm_awaiting_spawn != 0) {
        seed_placement_cursor(input->input, real_match, *team);
    }
    auto stage = std::unique_ptr<RecordingStage>(new RecordingStage(std::move(*resources_copy), std::move(world_copy),
                                                                    std::move(sound_copy), std::move(input), nullptr,
                                                                    *team, start_checksum));

    match_engine::EngineOptions options;
    options.clock = std::move(clock);
    options.observer = &stage->observer_;
    options.after_step = [owner = stage.get()](const sim::MatchState& state, const match_engine::TakenStep& /*step*/) {
        owner->world_->after_step(state);
        if (owner->sound_) {
            owner->sound_->end_step(state);
        }
    };
    options.after_reload = [owner = stage.get()](const sim::MatchState&) {
        owner->world_->reloaded();
        if (owner->sound_) {
            owner->sound_->reload();
        }
    };
    options.display_tick = [owner = stage.get()](const sim::MatchState& state) {
        owner->world_->display_tick(state);
        for (const sim::SoundQueued& queued : owner->world_->take_sounds()) {
            owner->hear_sound_queued(queued);
        }
    };

    stage->engine_ = std::make_unique<match_engine::Engine>(std::move(*copy), start_checksum, std::move(options));
    return stage;
}

void RecordingStage::begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame) {
    input_->begin_frame(engine_->match(), devices, engine_frame);
}

match_engine::EngineFrame RecordingStage::step() {
    input_->prepare_step();
    const std::size_t steps = engine_->frame(*input_);
    if (steps != 0) {
        log_.frames.push_back(input_->captured());
        input_->commit_step();
    }

    return {.steps = steps,
            .outcome = steps != 0 ? match_engine::FrameOutcome::STEPPED : match_engine::FrameOutcome::HELD};
}

void RecordingStage::hear_sound_queued(const sim::SoundQueued& queued) {
    if (sound_) {
        sound_->on_event(queued);
    }
}

}  // namespace wh::game
