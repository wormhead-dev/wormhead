// SPDX-License-Identifier: GPL-3.0-or-later
// One worm's queued reaction line, which both turn modes say at the turn's
// end.
#include <turn/queued_reaction.hh>

#include <manager/lines.hh>
#include <teams/team_records.hh>

#include <cstdint>

namespace wh::sim {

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
