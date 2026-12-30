// SPDX-License-Identifier: GPL-3.0-or-later
// The recording stage's private copy of a round: the match state copied from
// the real match, the land and picture through a cloned MatchWorld and the sound
// through a copied MatchSound. Only this machine's local team supplies input:
// every step's held actions are recorded as one ActionFrame, and it is that
// frame that the team's controls play, as the play-out will. The real match,
// its world and its sound are never advanced, so ending the stage puts the
// real picture back at once.
//
// In a match that waits between its rounds (sim::RoundGate) the copy opens the
// round for the local team alone, and the recording is over when the copy ends
// that team's turn, its retreat included.
#pragma once

#include <resources/match_resources.hh>
#include <rounds/round_controls.hh>
#include <rounds/team_controls.hh>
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
    // Starts the private copy of `real_match` as it is now, for the local
    // player's team (sim::round_team). `live_input` is this machine's controls,
    // whose bindings the held actions are read with; `resources`, `world` and
    // `sound` are the real picture's, which stay untouched. `clock` is the
    // engine's timing clock. The team's controls go on from what the last
    // play-out left of them in `kept`; without, they are new.
    [[nodiscard]] static std::expected<std::unique_ptr<RecordingStage>, std::string> start(
        const sim::MatchState& real_match, const sim::SettingsBlock& settings, std::uint32_t start_checksum,
        const controls::MatchInput& live_input, MatchResources& resources, const MatchWorld& world,
        const std::shared_ptr<sound::MatchSound>& sound, match_engine::Clock clock, std::int32_t width,
        std::int32_t height, sim::SessionPeers peers, const TeamControls* kept = nullptr);

    // The same of a match nobody sees or hears (Match::play_unseen): a stage
    // with no world and no sound. `panel_line_height` is the line height of the
    // weapon panel's font, which a shown match has with its picture.
    [[nodiscard]] static std::expected<std::unique_ptr<RecordingStage>, std::string> start_unseen(
        const sim::MatchState& real_match, std::uint32_t start_checksum, const controls::MatchInput& live_input,
        std::int32_t panel_line_height, match_engine::Clock clock, sim::SessionPeers peers,
        const TeamControls* kept = nullptr);

    RecordingStage(const RecordingStage&) = delete;
    RecordingStage& operator=(const RecordingStage&) = delete;
    ~RecordingStage();

    // One displayed frame's input before its due engine steps: samples the
    // held actions and takes the pointer's motion, which wait for the next
    // recorded frame when no step is due.
    void begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame);

    // One private engine step of the displayed frame, which records and plays
    // one ActionFrame once the round is open; the pointer's motion, the repeated
    // strokes and the time passed go to the first of them.
    match_engine::EngineFrame step();

    // Whether the recording is complete: the team's turn is over, or the match.
    [[nodiscard]] bool over() const;

    // What the team has left of its turn or its retreat, in ms; none before the
    // turn starts, and in a match without the wait between rounds.
    [[nodiscard]] std::optional<std::int32_t> time_left_ms() const;

    [[nodiscard]] sim::MatchState& match() { return engine_->match(); }

    [[nodiscard]] const sim::MatchState& match() const { return engine_->match(); }

    [[nodiscard]] match_engine::Engine& engine() { return *engine_; }

    // None in a match nobody sees.
    [[nodiscard]] MatchWorld* world() { return world_.get(); }

    [[nodiscard]] sound::MatchSound* sound() const { return sound_.get(); }

    [[nodiscard]] std::shared_ptr<sound::MatchSound> sound_shared() const { return sound_; }

    [[nodiscard]] controls::MatchInput& input() { return input_->controls.input(); }

    [[nodiscard]] const controls::ActionLog& log() const { return input_->controls.log(); }

    [[nodiscard]] std::int32_t team() const { return team_; }

    [[nodiscard]] std::uint32_t start_checksum() const { return start_checksum_; }

    void hear_sound_queued(const sim::SoundQueued& queued);

private:
    class Input final : public match_engine::LiveInput {
    public:
        Input(const controls::MatchInput& live, const sim::MatchState& match, std::int32_t team,
              sim::SessionPeers peers, std::int32_t panel_line_height, const controls::RecordedInput* kept);

        void begin_frame(controls::Devices& devices, const controls::EngineFrame& engine_frame);
        std::vector<sim::Command> produce(const sim::MatchState& state) override;
        sim::LocalInput keys(const sim::MatchState& state) override;

        std::vector<sim::PlacementProbe> probes() override { return controls.take_probes(); }

        [[nodiscard]] sim::SessionPeers peers() const override { return peers_; }

        void hear(const sim::MatchEvent& event) { controls.input().on_event(event); }

        RoundOpening opening;
        controls::RecordedInput controls;

    private:
        // This machine's controls, whose bindings the capture reads.
        controls::MatchInput live_;
        controls::ActionCapture capture_;
        sim::SessionPeers peers_{};
        // The next frame to record: the actions held at the last sample, and
        // what has gathered since the last recorded frame.
        controls::ActionFrame next_{};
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

    // What the copy is shown and heard with: all none in a match nobody sees.
    struct Picture {
        std::unique_ptr<MatchResources> resources;
        std::unique_ptr<MatchWorld> world;
        std::shared_ptr<sound::MatchSound> sound;
    };

    RecordingStage(Picture picture, std::unique_ptr<Input> input, std::int32_t team, std::uint32_t start_checksum);

    // The stage that plays `copy`, the private copy of the match, with the
    // local team's controls; the rest is as start() takes it.
    [[nodiscard]] static std::expected<std::unique_ptr<RecordingStage>, std::string> play(
        std::unique_ptr<sim::MatchState> copy, Picture picture, std::uint32_t start_checksum,
        const controls::MatchInput& live_input, std::int32_t panel_line_height, match_engine::Clock clock,
        sim::SessionPeers peers, const TeamControls* kept);

    std::uint32_t start_checksum_ = 0;
    std::int32_t team_ = 0;
    std::unique_ptr<MatchResources> resources_;
    std::unique_ptr<MatchWorld> world_;
    std::shared_ptr<sound::MatchSound> sound_;
    std::unique_ptr<Input> input_;
    Observer observer_{*this};
    std::unique_ptr<match_engine::Engine> engine_;
};

}  // namespace wh::game
