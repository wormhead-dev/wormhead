// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/recording_stage.hh>

#include <wh/match_engine/engine_options.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/state_stream.hh>

#include <utility>

namespace wh::game {

namespace {

// The private state: the stream read back, then the fields the stream keeps
// outside it, copied from `real` without changing it (the reload's list).
sim::MatchState copied_state(const sim::MatchState& real, const sim::StateImage& image, bool& ok) {
    auto read = sim::read_state(image, real.settings);
    if (!read) {
        ok = false;
        return {};
    }

    sim::MatchState copy = std::move(*read);
    copy.setup = real.setup;
    copy.landscape = real.landscape;
    copy.terrain_undo = real.terrain_undo;
    copy.spawn_keys = real.spawn_keys;
    copy.transient = real.transient;
    copy.local_input = real.local_input;
    copy.unported = real.unported;
    copy.deviations = real.deviations;
    copy.wormhead_rules = real.wormhead_rules;
    copy.simultaneous_turns = real.simultaneous_turns;
    ok = true;
    return copy;
}

}  // namespace

std::optional<std::int32_t> RecordingStage::local_team(const sim::MatchState& match) {
    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && team->block.player == match.settings.local_player &&
            team->block.team >= 1 && team->block.team <= 6) {
            return team->block.team;
        }
    }

    return std::nullopt;
}

RecordingStage::Input::Input(const controls::MatchInput& live, std::int32_t team) : input(live), capture(input) {
    // The private copy has no chat host: a typed character is not measured
    // against the real front end's screen, and only this team's commands are
    // made.
    input.set_chat_host(nullptr);
    input.set_only_team(team);
}

void RecordingStage::Input::begin_frame(const sim::MatchState& state, controls::Devices& live_devices,
                                        const controls::EngineFrame& engine_frame) {
    devices = &live_devices;
    first_frame_ = capture.sample(live_devices, engine_frame);
    input.frame(state, live_devices, engine_frame);
    step_index_ = 0;
    frame_ = first_frame_;
}

void RecordingStage::Input::prepare_step() {
    if (step_index_ == 0) {
        frame_ = first_frame_;
    } else {
        // The pointer's motion and a displayed frame's repeats belong to its
        // first engine step; later steps hold the same actions.
        frame_ = first_frame_;
        frame_.motion = {};
        frame_.repeated = {};
    }

    ++step_index_;
}

std::vector<sim::Command> RecordingStage::Input::produce(const sim::MatchState& state) {
    return input.produce(state, *devices);
}

sim::LocalInput RecordingStage::Input::keys(const sim::MatchState& state) { return input.local_input(state, *devices); }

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
                               std::uint32_t start_checksum, sim::StateImage image)
    : image_(std::move(image))
    , start_checksum_(start_checksum)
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
    const std::shared_ptr<sound::MatchSound>& sound, match_engine::Clock clock, std::int32_t width,
    std::int32_t height) {
    const std::optional<std::int32_t> team = local_team(real_match);
    if (!team) {
        return std::unexpected("the recording stage has no local team");
    }

    sim::StateImage image = sim::write_state(real_match);
    bool ok = false;
    sim::MatchState copy = copied_state(real_match, image, ok);
    if (!ok) {
        return std::unexpected("the private round state doesn't read back");
    }

    auto resources_copy = resources.clone_for_stage(settings, live_input.chat(), width, height);
    if (!resources_copy) {
        return std::unexpected(std::move(resources_copy.error()));
    }

    auto world_copy = world.clone_for_stage(copy, **resources_copy);
    std::shared_ptr<sound::MatchSound> sound_copy;
    if (sound) {
        sound_copy = sound->copy();
    }

    auto input = std::make_unique<Input>(live_input, *team);
    auto stage = std::unique_ptr<RecordingStage>(new RecordingStage(std::move(*resources_copy), std::move(world_copy),
                                                                    std::move(sound_copy), std::move(input), nullptr,
                                                                    *team, start_checksum, std::move(image)));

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

    stage->engine_ = std::make_unique<match_engine::Engine>(std::move(copy), start_checksum, std::move(options));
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
