// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>
#include <commands/producers.hh>

#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/worm_state.hh>

namespace wh::controls {

void produce_team(ProduceContext& context, const sim::Team& team, TeamInput& input) {
    const sim::MatchState& match = context.match;
    const sim::TeamBlock& block = team.block;
    if (!match.setup.has_display || context.player != block.player || match.transient.sync.replaying != 0 ||
        block.has_turn == 0) {
        return;
    }

    if (block.busy != 0) {
        produce_held(context, team, input);
    }

    if (block.worm_done == 0) {
        if (block.walking_shots != 0 && match.settings.rules().walking_shot_reads_keys()) {
            produce_worm_keys(context, team, input, true);
        }

        if (block.walking_shots == 0) {
            produce_automatic(context, team, input);
            produce_panel(context, team, input);
            produce_cursor(context, team, input);
            produce_active_worm(context, team, input);
            return;
        }
    }

    produce_panel(context, team, input);
}

void produce_held(ProduceContext& context, const sim::Team& team, TeamInput& input) {
    const sim::TeamBlock& block = team.block;

    if (!input.keyboard.held() || !context.focus.keyboard.on_top(input.keyboard)) {
        return;
    }

    const sim::Worm* worm = find_worm(context.match, block.team, block.worm);

    // Without the worm the game does nothing under these rules and crashes
    // otherwise.
    if (worm == nullptr) {
        if (!(context.match.settings.retreat_on_timeout && !context.match.settings.rules().walking_shot_reads_keys())) {
            context.note("a team's held keys without its worm (WA.exe reads a worm that is not there)");
        }

        return;
    }

    const auto state = static_cast<sim::WormState>(worm->entity.block.state);
    const bool swapped = sim::keeps_weapon_control(state) || worm->block.rope_used != 0;
    const Action fire = swapped ? Action::JUMP : Action::FIRE;

    if (block.detonators_out != 0) {
        if (input.fire_held && !context.taken(input.fire_action)) {
            input.fire_held = false;
        }

        // The press is asked for even when a detonation was requested.
        const bool pressed = context.pressed_once(fire);
        if (pressed || input.detonate_requested) {
            context.push(sim::Detonate{.team = block.team});
        }
    }

    input.detonate_requested = false;

    if (block.walking_shots != 0) {
        if (context.held(Action::WALK_LEFT)) {
            context.push(sim::TeamMessage<sim::MessageId::STEER_LEFT>{.team = block.team});
        }

        if (context.held(Action::WALK_RIGHT)) {
            context.push(sim::TeamMessage<sim::MessageId::STEER_RIGHT>{.team = block.team});
        }
    }
}

void produce_active_worm(ProduceContext& context, const sim::Team& team, TeamInput& input) {
    if (!input.keyboard.held() || !context.focus.keyboard.on_top(input.keyboard)) {
        return;
    }

    const sim::WormRecord* record = worm_record(context.match, team.block.team, team.block.worm);
    if (record == nullptr || record->control_state == sim::WormState::AWAITING_SPAWN) {
        return;
    }

    if (team.block.weapon_choice_open != 0) {
        produce_weapon_keys(context, team);
    }

    produce_worm_keys(context, team, input, false);
}

void reset_latches(ProduceContext& context, TeamInput& input) {
    input.fire_held = false;
    input.aim_hold = AimHold::NONE;
    input.place_when_ready = false;
    input.reselect_weapon = sim::Weapon::NONE;
    input.detonate_requested = false;

    // While another part has the keyboard, a press of the fire key's Space is
    // taken and dropped.
    if (input.keyboard.held() && !context.focus.keyboard.on_top(input.keyboard)) {
        static_cast<void>(context.pressed_once(Action::FIRE));
    }
}

}  // namespace wh::controls
