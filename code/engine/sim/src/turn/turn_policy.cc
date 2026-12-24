// SPDX-License-Identifier: GPL-3.0-or-later
// The turn policy selection and the queued-reaction helper the two policies
// share at the turn's end.
#include <turn/turn_policy.hh>

#include <manager/lines.hh>
#include <teams/team_records.hh>
#include <turn/sequential_turn_policy.hh>
#include <turn/simultaneous_turn_policy.hh>

#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>

namespace wh::sim {

TurnPolicy::~TurnPolicy() = default;

const TurnPolicy& sequential_policy() {
    static const SequentialTurnPolicy POLICY;
    return POLICY;
}

const TurnPolicy& simultaneous_policy() {
    static const SimultaneousTurnPolicy POLICY;
    return POLICY;
}

const TurnPolicy& turn_policy(const MatchState& match) {
    return simultaneous_active(match) ? simultaneous_policy() : sequential_policy();
}

bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm) {
    MatchState& match = delivery.context();
    WormRecord& record = worm_record(match, team, worm);
    const auto reaction = static_cast<std::int32_t>(record.queued_reactions);
    record.queued_reactions = 0;

    if (reaction == 0) {
        return false;
    }

    const std::int32_t table = reaction >= 0x0E ? 0x0D : reaction - 1;
    say_reaction(delivery, ~(table + 5), team_line_kind(match.settings.roster[team - 1].speech_bank), record.name,
                 QUEUED_REACTION_LISTS + table, reaction);
    return true;
}

}  // namespace wh::sim
