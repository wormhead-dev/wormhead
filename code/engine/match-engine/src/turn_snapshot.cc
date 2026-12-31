// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/turn_snapshot.hh>

#include <wh/sim/reload.hh>

#include <memory>
#include <variant>

namespace wh::match_engine {

void TurnSnapshot::take(sim::MatchState& match) {
    match.terrain_undo = {.armed = true};

    if (sim::plays_wormhead_rules(match)) {
        kept_ = std::make_unique<const sim::MatchState>(match);
        return;
    }

    // The landscape's undo copy, and the board kept with it.
    kept_ = Image{.state = sim::write_state(match), .landscape = match.landscape, .lines = match.transient.lines};
}

bool TurnSnapshot::put_back(sim::MatchState& match) {
    if (const auto* const whole = std::get_if<Whole>(&kept_)) {
        sim::rewind(match, **whole);
        return true;
    }

    auto* const image = std::get_if<Image>(&kept_);
    return image != nullptr && put_back(match, *image);
}

bool TurnSnapshot::put_back(sim::MatchState& match, Image& image) {
    // The landscape's undo puts back what it saved. Every edit since the
    // snapshot saved its rectangle, so what it saved is the snapshot's
    // landscape there; with no undo since Space gave it up, it holds nothing.
    // Then the undo is armed again.
    if (match.terrain_undo.armed) {
        match.landscape = image.landscape;
    }

    image.landscape = match.landscape;
    match.terrain_undo = {.armed = true};

    if (sim::reload(match, image.state)) {
        return false;
    }

    match.transient.lines = image.lines;
    return true;
}

}  // namespace wh::match_engine
