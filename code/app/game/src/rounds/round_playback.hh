// SPDX-License-Identifier: GPL-3.0-or-later
// A round's play-out on the real match: every team's recorded held actions
// are merged frame by frame, each team's producers making its commands from
// the real state. Within a frame the teams take turns in a rotating order, so
// no team wins every tie. Teams without an input entry supply none.
//
// In a match that waits between its rounds (sim::RoundGate) the play-out opens
// the round first, and a team whose frames have run out has its time run out
// too: its worm finishes what it is doing and has the scheme's retreat. A team
// without an entry has no such retreat: its turn ends as the round opens, so it
// uses nothing up. Only in a round that places a worm does the placing team's
// turn go on without one, until its time is cut and the game places the worm.
//
// Each team's controls go on from what the last play-out left of them
// (TeamControls), and a team that plays nothing this round still hears what
// the match tells it, so its controls know the match when it next plays.
#pragma once

#include <rounds/round_controls.hh>
#include <rounds/round_input.hh>
#include <rounds/team_controls.hh>

#include <wh/controls/commands/match_input.hh>
#include <wh/controls/commands/recorded_input.hh>
#include <wh/match_engine/engine.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::game {

// What a play-out may be told beyond its match and its recordings.
struct RoundPlaybackOptions {
    // Picks the team that goes first, kept for every frame of this round and
    // advanced by the caller for the next round.
    std::size_t round = 0;
    // Font 15's line height, for each team's weapon panel.
    std::int32_t panel_line_height = 0;
};

class RoundPlayback final : public match_engine::LiveInput, public sim::MatchObserver {
public:
    // `inputs` names each team and its recorded frames; `match` gives each
    // team's player. `local_team` is this machine's team for cursor input. In
    // a round that places a worm only the placing team's entry is played.
    // `kept` holds the teams' controls of the play-out before; without, every
    // team's are new.
    RoundPlayback(const sim::MatchState& match, const RoundInputs& inputs, std::int32_t local_team,
                  const RoundPlaybackOptions& options = {}, const TeamControls* kept = nullptr);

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

    // Every recorded frame has been played.
    [[nodiscard]] bool done() const;

    // Whether the round is over in `match`: it waits for the next one, or, in a
    // match without the wait, the frames are played and the land has settled.
    [[nodiscard]] bool over(const sim::MatchState& match) const;

    [[nodiscard]] controls::MatchInput* team_input(std::int32_t team);

    // Leaves every team's controls in `kept` for the next round. The play-out
    // plays no more after it.
    void keep(TeamControls& kept);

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

    // Cuts the time of every team without a frame left to play.
    void end_time(const sim::MatchState& match, std::vector<sim::Command>& commands);

    RoundOpening opening_;
    std::vector<Team> teams_;
    // The teams with controls that play no frames this round.
    std::vector<Team> listeners_;
    std::vector<sim::Command> initial_commands_;
    sim::SessionPeers peers_;
    sim::SessionPeers initial_peers_;
    std::int32_t local_team_ = 0;
    std::size_t round_ = 0;
    std::size_t frame_ = 0;
    bool placement_ended_ = false;
};

}  // namespace wh::game
