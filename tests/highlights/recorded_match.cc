// SPDX-License-Identifier: GPL-3.0-or-later
#include <recorded_match.hh>

#include <wh/highlights/recorder.hh>
#include <wh/sim/match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <utility>

namespace wh::highlights::testing {

namespace recording = sim::recording;

bool playable(const recording::Recording& match) {
    const auto as_played = [](const recording::Step& step) {
        sim::LocalInput keys = step.input;
        keys.display_ticks = sim::LocalInput{}.display_ticks;
        return !step.before && keys == sim::LocalInput{};
    };

    return match.start_checksum.has_value() && std::ranges::all_of(match.steps, as_played);
}

Facts facts_of(const recording::Recording& match) {
    auto state = recording::starting_state(match);
    REQUIRE(state.has_value());
    Recorder recorder;

    for (const recording::Step& step : match.steps) {
        if (step.before) {
            state = recording::state_of(match, *step.before);
            REQUIRE(state.has_value());
        }

        sim::MatchState& played = state.value();
        sim::before_recorded_step(played);
        sim::step(played, step.commands, step.input, &recorder);
        recorder.after_step(played);
    }

    return std::move(recorder).finish();
}

}  // namespace wh::highlights::testing
