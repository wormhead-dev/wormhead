// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>
#include <commands/producers.hh>

#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/worm_state.hh>

namespace wh::controls {

void produce_worm_keys(ProduceContext& context, const sim::Team& team, TeamInput& input, bool hold_movement) {
    const sim::TeamBlock& block = team.block;
    const sim::WormRecord* record = worm_record(context.match, block.team, block.worm);
    if (record == nullptr) {
        return;
    }

    const sim::WormState state = record->control_state;
    const sim::Rules rules = context.match.settings.rules();

    if (rules.position_lock_key() && context.pressed_once(Action::POSITION_LOCK)) {
        context.push(sim::TeamMessage<sim::MessageId::ARM_POSITION_LOCK>{.team = block.team});
    }

    // WA.exe also reads whether the weapon panel is open here; this check takes
    // it as off.
    if (input.aims_with_cursor && !rules.keys_while_cursor_aims()) {
        return;
    }

    if (context.match.data.frame.worm_select != 0 && record->turn_running == 0 &&
        context.pressed_once(Action::NEXT_WORM)) {
        context.push(sim::NextWorm{.team = block.team});
    }

    if (hold_movement || input.aims_with_cursor) {
        return;
    }

    const bool up = context.held(Action::AIM_UP);
    const bool down = context.held(Action::AIM_DOWN);
    const bool left = context.held(Action::WALK_LEFT);
    const bool right = context.held(Action::WALK_RIGHT);

    if (state == sim::WormState::WALKING) {
        // The scheme's walk pause above 0: aiming while walking holds the walk.
        if (context.match.settings.walk_pause > 0) {
            if (up || down || context.held(Action::AIM_HOLD)) {
                if (input.aim_hold == AimHold::NONE) {
                    input.aim_hold = AimHold::DEFERRING;
                }
            } else {
                input.aim_hold = AimHold::NONE;
            }
        }
    } else if (state != sim::WormState::IDLE && state != sim::WormState::IDLE_BLOCKED &&
               state != sim::WormState::AIMING) {
        input.aim_hold = AimHold::NONE;
    }

    if (left == right) {
        input.aim_hold = AimHold::NONE;
    }

    // A movement key counts even when the queue refuses its command.
    bool moved = false;

    if (input.aim_hold == AimHold::NONE) {
        if (up) {
            context.push(sim::TeamMessage<sim::MessageId::AIM_UP>{.team = block.team});
            moved = true;
        }

        if (down) {
            context.push(sim::TeamMessage<sim::MessageId::AIM_DOWN>{.team = block.team});
            moved = true;
        }
    }

    if (input.aim_hold == AimHold::DEFERRING) {
        input.aim_hold = AimHold::HOLDING;
    } else {
        if (left) {
            context.push(sim::TeamMessage<sim::MessageId::WALK_LEFT>{.team = block.team});
            moved = true;
        }

        if (right) {
            context.push(sim::TeamMessage<sim::MessageId::WALK_RIGHT>{.team = block.team});
            moved = true;
        }
    }

    if (moved && rules.lock_facing_key() && context.held(Action::LOCK_FACING)) {
        context.push(sim::TeamMessage<sim::MessageId::LOCK_FACING>{.team = block.team});
    }

    // Return and Space swap in the states that keep control of a weapon in use.
    const bool swapped = sim::keeps_weapon_control(state);
    const Action fire = swapped ? Action::JUMP : Action::FIRE;
    const Action jump = swapped ? Action::FIRE : Action::JUMP;
    if (input.fire_held && (fire != input.fire_action || !context.taken(input.fire_action))) {
        const bool hidden_aim =
            sim::hidden_move(context.match) && context.match.realtime.value().phase == sim::HiddenPhase::AIM;
        if ((state == sim::WormState::CHARGING && record->turn_running != 0) || hidden_aim) {
            context.push(sim::TeamMessage<sim::MessageId::FIRE_RELEASED>{.team = block.team});
        }

        input.fire_held = false;
    }

    if ((block.weapon != sim::Weapon::NONE || state == sim::WormState::KNOCKED) && context.pressed_once(fire)) {
        context.push(sim::TeamMessage<sim::MessageId::FIRE>{.team = block.team});
        input.fire_held = true;
        input.fire_action = fire;
    }

    if (context.pressed_once(Action::BACKFLIP)) {
        context.push(sim::TeamMessage<sim::MessageId::BACKFLIP>{.team = block.team});
    }

    if (context.pressed_once(jump)) {
        context.push(sim::TeamMessage<sim::MessageId::JUMP>{.team = block.team});
    }
}

}  // namespace wh::controls
