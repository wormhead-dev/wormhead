// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::Recorder -- collects a match's Facts while it plays. It
// hears the match's events as its observer, and the driver hands it the
// match after every step (after_step) for what only the state shows: where
// things are, how fast they move, which worms hang on a rope. finish() closes
// what is still open (a rope run, a projectile in the air) and gives the
// facts. It never changes the match.
//
// It is for a match played once from its start, as a playback plays it:
// steps a live match plays again for an instant replay would count twice.
#pragma once

#include <wh/highlights/facts.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

namespace wh::highlights {

class Recorder final : public sim::MatchObserver {
public:
    void on_event(const sim::MatchEvent& event) noexcept override;

    // Once after each step the match played, in order.
    void after_step(const sim::MatchState& state);

    [[nodiscard]] Facts finish() &&;

private:
    // What the recorder keeps of one worm between steps.
    struct Track {
        sim::WormState state = sim::WormState::IDLE;
        bool seen = false;
        double x = 0.0;
        double y = 0.0;
        std::optional<std::size_t> last_rope;
        std::optional<std::size_t> last_air;
        std::optional<RopeRun> run;
        std::size_t run_last_rope = 0;
        bool dead = false;
    };

    // A projectile in the air.
    struct InFlight {
        Flight flight;
        double speed_x = 0.0;
        double speed_y = 0.0;
        bool seen = false;
    };

    using WormKey = std::pair<std::int32_t, std::int32_t>;

    Second& current();
    void read_teams(const sim::MatchState& state);
    void follow_worm(Track& track, WormKey key, const sim::EntityBlock& block);
    void follow_projectile(std::uint32_t id, std::int32_t team, std::int32_t worm, const sim::EntityBlock& block);
    void land_flights();
    void note_deaths(const sim::MatchState& state);
    void note_use(const sim::WeaponUsed& used);
    void close_run(Track& track);
    void close_runs();

    Facts facts_;
    std::size_t step_ = 0;
    bool teams_read_ = false;
    std::int32_t turn_team_ = 0;       // whose turn it is, 0 before the first
    std::size_t turn_first_use_ = 0;   // the turn's first use, in the facts
    bool turn_ended_ = false;          // the turn's worm is out of its player's hands
    bool turn_over_ = false;           // the turn's damage is counted: what follows is nobody's
    std::map<WormKey, Track> tracks_;
    std::map<std::uint32_t, InFlight> in_flight_;
};

}  // namespace wh::highlights
