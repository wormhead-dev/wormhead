// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>
#include <commands/producers.hh>

#include <wh/sim/messages/aim_position.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/round_gate.hh>

#include <cstddef>
#include <utility>

namespace wh::controls {

void produce_automatic(ProduceContext& context, const sim::Team& team, TeamInput& input) {
    const sim::MatchState& match = context.match;
    const sim::TeamBlock& block = team.block;
    const sim::WormRecord* record = worm_record(match, block.team, block.worm);
    if (context.away && block.weapon_choice_open != 0 && block.ammo_owed == 0 && record != nullptr &&
        record->turn_running == 0 && block.detonators_out == 0) {
        const auto skip = static_cast<std::size_t>(std::to_underlying(sim::Weapon::SKIP_GO));
        const sim::AllianceInventory& inventory =
            match.data.teams.inventories[static_cast<std::size_t>(alliance_of(match, block.team))];

        // Without a Skip Go to use the team waits, and nothing else is chosen.
        if ((inventory.flags[skip] != 0 &&
             (match.data.teams.worm_awaiting_spawn == 0 ||
              sim::Rules{match.setup.weapon_rules_version}.delays_hold_while_placing())) ||
            sim::weapon_counts(match, static_cast<std::uint32_t>(block.team))[skip] == 0) {
            return;
        }

        switch (record->control_state) {
        case sim::WormState::AWAITING_SPAWN:
            // WA.exe places the worm where its respawn draws from the effects'
            // generator, whose owner is still open.
            context.note("an away player's worm placed where the game respawns it");
            break;
        case sim::WormState::JET_PACK:
        case sim::WormState::NINJA_ROPE:
        case sim::WormState::BUNGEE:
        case sim::WormState::PARACHUTE:
            if (match.setup.control_rules == 0) {
                context.push(sim::TeamMessage<sim::MessageId::JUMP>{.team = block.team});
                break;
            }

            [[fallthrough]];
        case sim::WormState::IDLE:
        case sim::WormState::WALKING:
        case sim::WormState::AIMING:
        case sim::WormState::IDLE_BLOCKED:
            select_weapon(context, team, sim::Weapon::SKIP_GO);
            context.push(sim::TeamMessage<sim::MessageId::FIRE>{.team = block.team});
            break;
        default:
            break;
        }
    }

    if (input.reselect_weapon != sim::Weapon::NONE) {
        select_weapon(context, team, input.reselect_weapon);
        context.push(sim::AimPosition{.team = block.team, .x = input.reselect_x, .y = input.reselect_y});
        input.reselect_weapon = sim::Weapon::NONE;
    }
}

}  // namespace wh::controls
