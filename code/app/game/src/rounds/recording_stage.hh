// SPDX-License-Identifier: GPL-3.0-or-later
// The recording stage's private copy of a round: the match state copied from
// the real match, the land and picture through a cloned MatchWorld and the sound
// through a copied MatchSound. Only this machine's local team supplies input;
// every step's held actions are recorded as one ActionFrame. The real match,
// its world and its sound are never advanced, so ending the stage puts the
// real picture back at once.
#pragma once

#include <resources/match_resources.hh>
#include <world/match_world.hh>

#include <wh/controls/commands/match_input.hh>
#include <wh/controls/commands/recorded_input.hh>
#include <wh/match_engine/engine.hh>
#include <wh/sound/match_sound.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace wh::game {

class RecordingStage {
public:
    // Starts the private copy of `real_match` as it is now. `live_input` is
    // this machine's controls at the round start (its cursor, panel and chat
    // line are copied); `resources`, `world` and `sound` are the real
    // picture's, which stay untouched. `clock` is the engine's timing clock.
    [[nodiscard]] static std::expected<std::unique_ptr<RecordingStage>, std::string> start(
        const sim::MatchState& real_match, const sim::SettingsBlock& settings, std::uint32_t start_checksum,
        const controls::MatchInput& live_input, MatchResources& resources, const MatchWorld& world,
        const std::shared_ptr<sound::MatchSound>& sound, match_engine::Clock clock, std::int32_t width,
        std::int32_t height, sim::SessionPeers peers = {});

    RecordingStage(const RecordingStage&) = delete;
    RecordingStage& operator=(const RecordingStage&) = delete;
    ~RecordingStage();

    // The first living team the match's local player plays, 1..6; none when
    // the match has no living local team.
    [[nodiscard]] static std::optional<std::int32_t> local_team(const sim::MatchState& match);

    // One displayed frame's input before its due engine steps: samples the
    // held actions and pointer motion once, updates the private controls
    // (input.frame) once, and prepares the per-step frames that follow.
    void begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame);

    // One private engine step of the displayed frame; logs one ActionFrame
    // (motion and repeated strokes belong to the first step only) when a step
    // was taken.
    match_engine::EngineFrame step();

    [[nodiscard]] sim::MatchState& match() { return engine_->match(); }

    [[nodiscard]] const sim::MatchState& match() const { return engine_->match(); }

    [[nodiscard]] match_engine::Engine& engine() { return *engine_; }

    [[nodiscard]] MatchWorld& world() { return *world_; }

    [[nodiscard]] sound::MatchSound* sound() const { return sound_.get(); }

    [[nodiscard]] std::shared_ptr<sound::MatchSound> sound_shared() const { return sound_; }

    [[nodiscard]] controls::MatchInput& input() { return input_->input; }

    [[nodiscard]] const controls::ActionLog& log() const { return log_; }

    [[nodiscard]] std::int32_t team() const { return team_; }

    [[nodiscard]] std::uint32_t start_checksum() const { return start_checksum_; }

    void hear_sound_queued(const sim::SoundQueued& queued);

private:
    class Input final : public match_engine::LiveInput {
    public:
        Input(const controls::MatchInput& live, std::int32_t team, sim::SessionPeers peers);

        void begin_frame(const sim::MatchState& state, controls::Devices& live_devices,
                         const controls::EngineFrame& engine_frame);
        void prepare_step();
        void commit_step();
        std::vector<sim::Command> produce(const sim::MatchState& state) override;
        sim::LocalInput keys(const sim::MatchState& state) override;
        std::vector<sim::PlacementProbe> probes() override;

        [[nodiscard]] sim::SessionPeers peers() const override { return peers_; }

        void hear(const sim::MatchEvent& event) { input.on_event(event); }

        [[nodiscard]] const controls::ActionFrame& captured() const { return frame_; }

        controls::MatchInput input;
        controls::Devices fallback_devices;
        controls::Devices* devices = &fallback_devices;
        controls::ActionCapture capture;

    private:
        sim::SessionPeers peers_{};
        controls::ActionFrame first_frame_{};
        controls::ActionFrame frame_{};
        controls::PointerMotion last_uncommitted_motion_{};
        controls::PointerMotion pending_motion_{};
        controls::ActionBits pending_repeated_{};
        std::int32_t pending_elapsed_ = 0;
        std::size_t step_index_ = 0;
    };

    class Observer final : public sim::MatchObserver {
    public:
        explicit Observer(RecordingStage& owner) : stage(&owner) {}

        void on_event(const sim::MatchEvent& event) noexcept override;

        void pushed(const sim::Command& command) noexcept override {
            if (listener != nullptr) {
                listener->pushed(command);
            }
        }

        void delivered(sim::ObjectId target, const sim::Message& message) noexcept override {
            if (listener != nullptr) {
                listener->delivered(target, message);
            }
        }

        RecordingStage* stage = nullptr;
        sim::MatchObserver* listener = nullptr;
    };

    explicit RecordingStage(std::unique_ptr<MatchResources> resources, std::unique_ptr<MatchWorld> world,
                            std::shared_ptr<sound::MatchSound> sound, std::unique_ptr<Input> input,
                            std::unique_ptr<match_engine::Engine> engine, std::int32_t team,
                            std::uint32_t start_checksum);

    std::uint32_t start_checksum_ = 0;
    std::int32_t team_ = 0;
    std::unique_ptr<MatchResources> resources_;
    std::unique_ptr<MatchWorld> world_;
    std::shared_ptr<sound::MatchSound> sound_;
    std::unique_ptr<Input> input_;
    Observer observer_{*this};
    std::unique_ptr<match_engine::Engine> engine_;
    controls::ActionLog log_;
};

}  // namespace wh::game
