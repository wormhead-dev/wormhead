// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/highlights/analyze.hh>

#include <wh/highlights/find_moments.hh>
#include <wh/highlights/recorder.hh>
#include <wh/sim/match_observer.hh>

#include <utility>

namespace wh::highlights {

namespace {

// The recorder, and the caller's observer after it.
class Both final : public sim::MatchObserver {
public:
    Both(Recorder& recorder, sim::MatchObserver* also) : recorder_(&recorder), also_(also) {}

    void delivered(sim::ObjectId id, const sim::Message& message) noexcept override {
        if (also_ != nullptr) {
            also_->delivered(id, message);
        }
    }

    void on_event(const sim::MatchEvent& event) noexcept override {
        recorder_->on_event(event);

        if (also_ != nullptr) {
            also_->on_event(event);
        }
    }

    void pushed(const sim::Command& command) noexcept override {
        if (also_ != nullptr) {
            also_->pushed(command);
        }
    }

private:
    Recorder* recorder_;
    sim::MatchObserver* also_;
};

}  // namespace

Analysis analyze(sim::MatchState& state, std::span<const protocol::wagame::RecordedCommand> recorded,
                 std::uint32_t start_checksum, const match_engine::PlaybackOptions& options) {
    Recorder recorder;
    Both both(recorder, options.observer);
    match_engine::PlaybackOptions watched = options;
    watched.observer = &both;
    watched.after_step = [&](const sim::MatchState& played) {
        recorder.after_step(played);

        if (options.after_step) {
            options.after_step(played);
        }
    };

    Analysis analysis;
    analysis.playback = match_engine::play_back(state, recorded, start_checksum, watched);
    analysis.facts = std::move(recorder).finish();
    analysis.moments = find_moments(analysis.facts);
    return analysis;
}

}  // namespace wh::highlights
