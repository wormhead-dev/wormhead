// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_playback.hh>

#include <wh/sim/match/round_results.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// The teams with an entry in `inputs`, team k as bit k - 1.
std::uint8_t teams_with_entry(const RoundInputs& inputs) {
    std::uint32_t teams = 0;
    for (std::uint32_t team = 1; team <= sim::SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (std::ranges::contains(inputs, static_cast<std::int32_t>(team), &RoundInput::team)) {
            teams |= 1U << (team - 1U);
        }
    }

    return static_cast<std::uint8_t>(teams);
}

}  // namespace

RoundPlayback::RoundPlayback(const sim::MatchState& match, const RoundInputs& inputs, std::int32_t local_team,
                             const RoundPlaybackOptions& options, const TeamControls* kept)
    : opening_(match, teams_with_entry(inputs))
    , local_team_(local_team)
    , round_(options.round) {
    const auto kept_of = [kept](std::int32_t team) { return kept != nullptr ? kept->of(team) : nullptr; };
    const auto placing = static_cast<std::int32_t>(match.round_gate.placing_team);
    for (const RoundInput& entry : inputs) {
        if (placing != 0 && entry.team != placing) {
            continue;
        }

        teams_.push_back(
            {.number = entry.team,
             .input = round_controls(match, entry.frames, entry.team, options.panel_line_height, kept_of(entry.team))});
    }

    for (std::uint32_t team = 1; team <= sim::SIMULTANEOUS_TEAM_SLOTS; ++team) {
        const auto number = static_cast<std::int32_t>(team);
        const controls::RecordedInput* const before = kept_of(number);
        if (before != nullptr && !std::ranges::contains(teams_, number, &Team::number)) {
            listeners_.push_back({.number = number, .input = round_controls(match, {}, number, 0, before)});
        }
    }
}

namespace {

// Whether `match` is decided once the teams in `leavers` are out of it, by the
// simulation's own rule.
bool decided_without(const sim::MatchState& match, const std::vector<std::int32_t>& leavers) {
    const auto without = std::make_unique<sim::MatchState>(match);
    for (const std::int32_t team : leavers) {
        without->data.teams.teams.at(static_cast<std::size_t>(team - 1)).eliminated = 1;
    }

    return sim::round_end_query(*without).decided;
}

}  // namespace

void RoundPlayback::set_leavers(const sim::MatchState& match, std::vector<std::int32_t> teams) {
    leavers_ = std::move(teams);
    decided_ = !leavers_.empty() && decided_without(match, leavers_);
    if (!decided_) {
        return;
    }

    // The match sees that it is over only once everything lies still, and a
    // turn may be on until then. The recordings end here, as if their frames
    // had run out: every key is let go, and no worm acts any more.
    for (Team& team : teams_) {
        team.input.restart({});
    }
}

sim::SessionPeers RoundPlayback::peers() const {
    return {.present = peers_.present, .playing = leavers_.empty() ? peers_.playing : playing_before_};
}

bool RoundPlayback::leavers_surrender(const sim::MatchState& match, bool opens) const {
    if (decided_) {
        return true;
    }

    if (opening_.gated()) {
        return match.round_gate.placing_team != 0 ? opens : opening_.opened(match);
    }

    return recordings_over();
}

std::vector<sim::Command> RoundPlayback::produce(const sim::MatchState& match) {
    std::vector<sim::Command> commands;
    const bool waiting = opening_.holds(match, commands);
    if (!leavers_.empty() && leavers_surrender(match, !commands.empty())) {
        for (const std::int32_t team : leavers_) {
            // Once a round is over the match itself makes the teams of
            // whoever is gone surrender.
            if (match.data.teams.teams.at(static_cast<std::size_t>(team - 1)).eliminated != 0) {
                continue;
            }

            commands.push_back({.id = sim::MessageId::SURRENDER, .payload = {team}, .size = sizeof(sim::Surrender)});
        }

        leavers_.clear();
    }

    if (waiting) {
        return commands;
    }

    if (opening_.gated()) {
        end_time(match, commands);
    }

    for (Team& team : listeners_) {
        team.input.listen(match);
    }

    if (teams_.empty()) {
        ++frame_;
        return commands;
    }

    // The starting team turns each round, not each frame: the same order
    // holds for every frame of this round.
    const std::size_t first = round_ % teams_.size();
    for (std::size_t offset = 0; offset < teams_.size(); ++offset) {
        std::vector<sim::Command> made = teams_.at((first + offset) % teams_.size()).input.produce(match);
        std::ranges::move(made, std::back_inserter(commands));
    }

    ++frame_;
    return commands;
}

void RoundPlayback::end_time(const sim::MatchState& match, std::vector<sim::Command>& commands) {
    for (std::uint32_t team = 1; team <= sim::SIMULTANEOUS_TEAM_SLOTS; ++team) {
        const auto number = static_cast<std::int32_t>(team);
        const auto played = std::ranges::find(teams_, number, &Team::number);
        if (played != teams_.end() && !played->input.done()) {
            continue;
        }

        if (sim::simultaneous_plays(match, team)) {
            if (!sim::simultaneous_time_over(match, team)) {
                commands.push_back(sim::turn_time_up(number));
            }
        } else if (!sim::simultaneous_turn(match) && match.data.frame.turn_team == team &&
                   !std::exchange(placement_ended_, true)) {
            // The one turn of a round that places a worm.
            commands.push_back(sim::turn_time_up(number));
        }
    }
}

sim::LocalInput RoundPlayback::keys(const sim::MatchState& match) {
    sim::LocalInput input;
    input.peers = peers();
    const auto local = std::ranges::find(teams_, local_team_, &Team::number);
    // The recorded frames start with the round: until then there is no cursor.
    if (local != teams_.end() && opening_.opened(match)) {
        input.cursor = local->input.keys(match).cursor;
    }

    return input;
}

std::vector<sim::PlacementProbe> RoundPlayback::probes() {
    std::vector<sim::PlacementProbe> all;
    for (Team& team : teams_) {
        std::vector<sim::PlacementProbe> made = team.input.take_probes();
        std::ranges::move(made, std::back_inserter(all));
    }

    return all;
}

void RoundPlayback::on_event(const sim::MatchEvent& event) noexcept {
    for (Team& team : teams_) {
        team.input.input().on_event(event);
    }

    for (Team& team : listeners_) {
        team.input.input().on_event(event);
    }
}

bool RoundPlayback::recordings_over() const {
    return std::ranges::all_of(teams_, [](const Team& team) { return team.input.done(); });
}

bool RoundPlayback::done() const { return leavers_.empty() && recordings_over(); }

bool RoundPlayback::over(const sim::MatchState& match) const {
    return opening_.gated() ? opening_.over(match) : done() && sim::simultaneous_settled(match);
}

controls::MatchInput* RoundPlayback::team_input(std::int32_t team) {
    const auto found = std::ranges::find(teams_, team, &Team::number);
    return found != teams_.end() ? &found->input.input() : nullptr;
}

void RoundPlayback::keep(TeamControls& kept) {
    for (std::vector<Team>* const teams : {&teams_, &listeners_}) {
        for (Team& team : *teams) {
            kept.keep(team.number, std::move(team.input));
        }

        teams->clear();
    }
}

}  // namespace wh::game
