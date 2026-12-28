// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_playback.hh>

#include <wh/math/fixed.hh>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

const sim::Team* find_team(const sim::MatchState& match, std::int32_t team_number) {
    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && team->block.team == team_number) {
            return team;
        }
    }

    return nullptr;
}

}  // namespace

void seed_placement_cursor(controls::MatchInput& input, const sim::MatchState& match, std::int32_t team) {
    input.on_event(sim::CursorTaken{.team = team,
                                    .x = math::Fixed::from_int(match.setup.map_width).raw() / 2,
                                    .y = math::Fixed::from_int(match.setup.map_height).raw() / 2});
}

RoundPlayback::RoundPlayback(const sim::MatchState& match, const RoundInputs& inputs, std::int32_t local_team,
                             std::size_t round, std::int32_t panel_line_height, bool verified_only)
    : local_team_(local_team)
    , round_(round)
    , verified_only_(verified_only) {
    for (const RoundInput& entry : inputs) {
        const sim::Team* team = find_team(match, entry.team);
        const std::optional<std::int32_t> player = team != nullptr ? std::optional(team->block.player) : std::nullopt;
        Team added{.number = entry.team,
                   .input = controls::RecordedInput(entry.frames, entry.team, player, true, true)};
        added.input.input().set_panel_line_height(panel_line_height);
        if (team != nullptr && team->block.has_turn != 0) {
            // A play-out started mid-match gets no fresh TurnStarts event for
            // teams already holding a turn.
            added.input.input().on_event(sim::TurnStarts{.team = entry.team});
            if (verified_only_ && match.data.teams.worm_awaiting_spawn != 0) {
                seed_placement_cursor(added.input.input(), match, entry.team);
            }
        }

        teams_.push_back(std::move(added));
    }
}

std::vector<sim::Command> RoundPlayback::produce(const sim::MatchState& match) {
    std::vector<sim::Command> commands = std::exchange(initial_commands_, {});
    if (teams_.empty()) {
        ++frame_;
        return commands;
    }

    // The starting team turns each round, not each frame: the same order
    // holds for every frame of this round.
    const std::size_t first = round_ % teams_.size();
    for (std::size_t offset = 0; offset < teams_.size(); ++offset) {
        Team& team = teams_.at((first + offset) % teams_.size());
        if (verified_only_ && team.input.done()) {
            continue;
        }

        std::vector<sim::Command> made = team.input.produce(match);
        std::ranges::move(made, std::back_inserter(commands));
    }

    ++frame_;
    return commands;
}

sim::LocalInput RoundPlayback::keys(const sim::MatchState& match) {
    sim::LocalInput input;
    input.peers = initial_commands_.empty() ? peers_ : initial_peers_;
    for (Team& team : teams_) {
        if (team.number != local_team_) {
            continue;
        }

        // Keep the cursor of the frame just produced, including the last
        // verified one. A team that has already skipped a frame has no cursor.
        if (verified_only_ && team.input.frame_index() < frame_) {
            break;
        }

        // Ask the recorded input for the current frame so the cursor is
        // settled whether keys comes before or after produce.
        input.cursor = team.input.keys(match).cursor;
        break;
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
}

bool RoundPlayback::done() const {
    return initial_commands_.empty() && std::ranges::all_of(teams_, [](const Team& team) { return team.input.done(); });
}

void RoundPlayback::close_window(const sim::MatchState& match) {
    teams_.clear();
    // The opening step already applied any peer departures.
    initial_peers_ = peers_;
    for (std::uint32_t team = 1; team <= sim::SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (sim::simultaneous_plays(match, team)) {
            initial_commands_.push_back(
                sim::Command{.id = sim::MessageId::END_TURN, .payload = {static_cast<std::int32_t>(team)}, .size = 4});
        }
    }
}

controls::MatchInput* RoundPlayback::team_input(std::int32_t team) {
    const auto found = std::ranges::find(teams_, team, &Team::number);
    return found != teams_.end() ? &found->input.input() : nullptr;
}

}  // namespace wh::game
