// SPDX-License-Identifier: GPL-3.0-or-later
// A round's play-out on the real match: every team's recorded held actions
// are merged frame by frame, each team's producers making its commands from
// the real state. Within a frame the teams take turns in a rotating order, so
// no team wins every tie. Teams without an input entry supply none.
#pragma once

#include <wh/controls/commands/recorded_input.hh>
#include <wh/game/match/match.hh>
#include <wh/match_engine/engine.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::game {

// Private recording and verified playback start a placement with the same cursor.
void seed_placement_cursor(controls::MatchInput& input, const sim::MatchState& match, std::int32_t team);

class RoundPlayback final : public match_engine::LiveInput, public sim::MatchObserver {
public:
    // `inputs` names each team and its recorded frames; `match` gives each
    // team's player. `local_team` is this machine's team for cursor input;
    // `round` picks the team that goes first, kept for every frame of this
    // round and advanced by the caller for the next round. `panel_line_height`
    // is font 15's line height for each team's weapon panel. With
    // `verified_only`, a team stops supplying controls at the end of its log.
    RoundPlayback(const sim::MatchState& match, const RoundInputs& inputs, std::int32_t local_team,
                  std::size_t round = 0, std::int32_t panel_line_height = 0, bool verified_only = false);

    RoundPlayback(const RoundPlayback&) = delete;
    RoundPlayback& operator=(const RoundPlayback&) = delete;
    RoundPlayback(RoundPlayback&&) = delete;
    RoundPlayback& operator=(RoundPlayback&&) = delete;
    ~RoundPlayback() override = default;

    // LiveInput: merged commands in this frame's team order, this machine's
    // cursor, and every team's placement probes.
    [[nodiscard]] std::vector<sim::Command> produce(const sim::MatchState& match) override;
    [[nodiscard]] sim::LocalInput keys(const sim::MatchState& match) override;
    [[nodiscard]] std::vector<sim::PlacementProbe> probes() override;

    [[nodiscard]] sim::SessionPeers peers() const override {
        return initial_commands_.empty() ? peers_ : initial_peers_;
    }

    // MatchObserver: every team's controls hear the step's events.
    void on_event(const sim::MatchEvent& event) noexcept override;

    [[nodiscard]] std::size_t frames() const { return frame_; }

    [[nodiscard]] std::size_t round() const { return round_; }

    [[nodiscard]] bool done() const;

    // After the verified input is exhausted, finish the active teams' turns
    // on a neutral step. Later steps have no recorded controls.
    void close_window(const sim::MatchState& match);

    [[nodiscard]] controls::MatchInput* team_input(std::int32_t team);

    void set_initial_commands(std::vector<sim::Command> commands) { initial_commands_ = std::move(commands); }

    void set_peers(sim::SessionPeers after_leave) {
        peers_ = after_leave;
        initial_peers_ = after_leave;
    }

    void set_peers(sim::SessionPeers after_leave, sim::SessionPeers before_leave) {
        peers_ = after_leave;
        initial_peers_ = before_leave;
    }

private:
    struct Team {
        std::int32_t number = 0;
        controls::RecordedInput input;
    };

    std::vector<Team> teams_;
    std::vector<sim::Command> initial_commands_;
    sim::SessionPeers peers_;
    sim::SessionPeers initial_peers_;
    std::int32_t local_team_ = 0;
    std::size_t round_ = 0;
    std::size_t frame_ = 0;
    bool verified_only_ = false;
};

}  // namespace wh::game
