// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::TurnSnapshot -- what the live engine keeps of the match at
// the turn's sync point, for the turn's instant replay to go back to.
#pragma once

#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/match_transient.hh>
#include <wh/sim/state/state_stream.hh>

#include <memory>
#include <variant>

namespace wh::match_engine {

class TurnSnapshot {
public:
    // Keeps `match` as it is now in place of what was kept before, and arms its
    // landscape's undo.
    void take(sim::MatchState& match);

    [[nodiscard]] bool taken() const { return !std::holds_alternative<std::monostate>(kept_); }

    // The match goes back to what was kept, which stays for another replay of the
    // turn. False when nothing was kept or it does not read back.
    [[nodiscard]] bool put_back(sim::MatchState& match);

private:
    // What the original game keeps: the stream's image (wh::sim::reload), and
    // beside it the landscape and the message board.
    struct Image {
        sim::StateImage state;
        sim::Landscape landscape;
        sim::LineQueue lines;
    };

    // All of a match by WORMHEAD's own rules (wh::sim::rewind).
    using Whole = std::unique_ptr<const sim::MatchState>;

    [[nodiscard]] static bool put_back(sim::MatchState& match, Image& image);

    std::variant<std::monostate, Image, Whole> kept_;
};

}  // namespace wh::match_engine
