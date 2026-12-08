// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>
#include <commands/pixels.hh>
#include <commands/producers.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/messages/aim_position.hh>
#include <wh/sim/messages/set_cursor_way.hh>
#include <wh/sim/messages/set_target_handle.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/worm_state.hh>

#include <algorithm>
#include <cstdint>

namespace wh::controls {

namespace {

// The girder's and the bridge kit's shapes run 1..18, and from 0 once the
// worm has shot this turn under a shot limit.
constexpr std::int32_t LAST_SHAPE = 18;
constexpr std::int32_t FAST_CURSOR_FACTOR = 4;
// The pointer's left and right buttons: what the cursor consumes.
constexpr PointerButtons CLICKS = PointerButtons::from_bits(3);

[[nodiscard]] bool is_girder(sim::Weapon weapon) {
    return weapon == sim::Weapon::GIRDER || weapon == sim::Weapon::BRIDGEKIT;
}

// The cursor kept on the map; the water's line is subtracted and shifted with
// WA.exe's wrap.
void clamp(const sim::MatchState& match, Cursor& cursor) {
    const std::int32_t left = match.setup.map_left.raw();
    const std::int32_t right = match.setup.map_right.raw();
    const std::int32_t water = match.data.frame.water_level;

    if (match.settings.rules().wide_cursor()) {
        cursor.x = std::max(cursor.x, math::wrapping_add(left, -4 * math::Fixed::ONE_RAW));
        cursor.x = std::min(cursor.x, math::wrapping_add(right, 4 * math::Fixed::ONE_RAW - 1));
        cursor.y = std::min(cursor.y, to_fixed(math::wrapping_add(water, -2)));
    } else {
        cursor.x = std::max(cursor.x, left);
        cursor.x = std::min(cursor.x, math::wrapping_add(right, -8 * math::Fixed::ONE_RAW));
        cursor.y = std::min(cursor.y, to_fixed(math::wrapping_add(water, -24)));
    }

    const std::int32_t top = match.setup.has_border ? 0 : -0x100 * math::Fixed::ONE_RAW;
    cursor.y = std::max(cursor.y, top);
}

// A click while the team may choose re-selects the weapon in hand, which takes
// the cursor up again. WA.exe asks again that the turn is not running and the
// team does not aim with the cursor, which its one caller has.
void reselect_on_click(ProduceContext& context, const sim::Team& team) {
    const sim::TeamBlock& block = team.block;
    const sim::WeaponTraits& traits = team.transient.weapon_traits;
    if (block.weapon_choice_open == 0 || block.weapon == sim::Weapon::NONE ||
        (traits.aims_at_point == 0 && traits.aims_with_direction == 0)) {
        return;
    }

    const PointerReading reading = context.pointer.read(context.devices);
    if (!reading.buttons.has(PointerButton::PRIMARY)) {
        return;
    }

    context.pointer.consume(context.devices, CLICKS);
    Pointer::commit(context.devices);
    select_weapon(context, team, block.weapon);
}

}  // namespace

void produce_cursor(ProduceContext& context, const sim::Team& team, TeamInput& input) {
    const sim::MatchState& match = context.match;
    const sim::TeamBlock& block = team.block;
    const sim::WormRecord* record = worm_record(match, block.team, block.worm);
    if (record == nullptr || record->turn_running != 0 || !input.turn.held() ||
        !context.focus.turn.on_top(input.turn)) {
        return;
    }

    if (!input.aims_with_cursor) {
        reselect_on_click(context, team);
        return;
    }

    if (!input.keyboard.held() || !input.pointer.held()) {
        return;
    }

    const sim::Worm* worm = find_worm(match, block.team, block.worm);
    if (worm == nullptr) {
        context.note("the cursor without the team's worm (WA.exe reads a worm that is not there)");
        return;
    }

    const bool zero_shape_allowed = worm->block.shot_limit > 0 && worm->block.shots > 0;
    const sim::WeaponTraits& traits = team.transient.weapon_traits;

    if (context.focus.keyboard.on_top(input.keyboard)) {
        if (input.place_when_ready && record->control_state == sim::WormState::AWAITING_SPAWN) {
            context.push(sim::SetTarget{.team = block.team,
                                        .worm = block.worm,
                                        .target_x = static_cast<std::int16_t>(context.cursor.x >> 16),
                                        .target_y = static_cast<std::int16_t>(context.cursor.y >> 16),
                                        .direction = 1,
                                        .handle = 1});
            context.push(sim::TeamMessage<sim::MessageId::FIRE>{.team = block.team});
            return;
        }

        bool turned = false;

        if (traits.aims_with_direction != 0) {
            if (context.pressed_once(Action::DIRECTION_LEFT)) {
                context.push(sim::SetCursorWay{.team = block.team, .direction = -1});
                turned = true;
            } else if (context.pressed_once(Action::DIRECTION_RIGHT)) {
                context.push(sim::SetCursorWay{.team = block.team, .direction = 1});
                turned = true;
            }
        }

        if (!turned && is_girder(block.weapon)) {
            std::int32_t shape = team.unhashed.target_handle;

            if (context.pressed(Action::SHAPE_PREVIOUS)) {
                shape = math::wrapping_add(shape, -1);

                if (shape < (zero_shape_allowed ? 0 : 1)) {
                    shape = LAST_SHAPE;
                }

                context.push(sim::SetTargetHandle{.team = block.team, .value = shape});
            }

            if (context.pressed(Action::SHAPE_NEXT)) {
                shape = math::wrapping_add(shape, 1);

                if (shape > LAST_SHAPE) {
                    shape = zero_shape_allowed ? 0 : 1;
                }

                context.push(sim::SetTargetHandle{.team = block.team, .value = shape});
            }
        }
    }

    const PointerReading reading = context.pointer.read(context.devices);
    Pointer::commit(context.devices);

    if (!context.focus.pointer.on_top(input.pointer)) {
        return;
    }

    context.pointer.consume(context.devices, CLICKS);
    std::int32_t dx = reading.motion.dx;
    std::int32_t dy = reading.motion.dy;

    if (reading.buttons.has(PointerButton::TERTIARY)) {
        dx = math::wrapping_mul(dx, FAST_CURSOR_FACTOR);
        dy = math::wrapping_mul(dy, FAST_CURSOR_FACTOR);
    }

    if (context.held(Action::CURSOR_FAST)) {
        dx = math::wrapping_mul(dx, FAST_CURSOR_FACTOR);
        dy = math::wrapping_mul(dy, FAST_CURSOR_FACTOR);
    }

    Cursor& cursor = context.cursor;

    if (!reading.buttons.has(PointerButton::PRIMARY)) {
        cursor.x = saturated(cursor.x, to_fixed(dx));
        cursor.y = saturated(cursor.y, to_fixed(dy));
        clamp(match, cursor);

        if (!keep_girder_in_view(match, team, cursor)) {
            context.note("a girder's cursor without its target image");
        }

        if (dx != 0 || dy != 0 || cursor.x != cursor.sent_x || cursor.y != cursor.sent_y) {
            cursor.sent_x = cursor.x;
            cursor.sent_y = cursor.y;
            context.push(sim::AimPosition{.team = block.team, .x = cursor.x >> 16, .y = cursor.y >> 16});
        }

        return;
    }

    // A click: the target, then the shot.
    const auto state = static_cast<sim::WormState>(worm->entity.block.state);
    const bool keeps_control = sim::keeps_weapon_control(state);

    if (is_girder(block.weapon) && !match.settings.rules().girder_click_untested()) {
        // Whether the landscape takes the girder before logic version -1.
        context.note("a girder tested against the landscape before logic version -1");
        return;
    }

    if (block.weapon == sim::Weapon::TELEPORT) {
        // The game moves the cursor to where the worm fits; from logic version
        // 2 the target goes where the cursor is whether it fits or not.
        const sim::PlacementProbe probe{.worm = find_worm_id(match, block.team, block.worm),
                                        .x = math::Fixed::from_raw(cursor.x),
                                        .y = math::Fixed::from_raw(cursor.y)};
        context.probes.push_back(probe);

        if (const auto spot = sim::placement_spot(match, probe)) {
            cursor.x = spot->x.raw();
            cursor.y = spot->y.raw();
        } else if (!match.settings.rules().teleport_click_anywhere()) {
            context.note("a placement the landscape refused before logic version 2");
            return;
        }
    }

    context.push(sim::SetTarget{.team = block.team,
                                .worm = block.worm,
                                .target_x = static_cast<std::int16_t>(cursor.x >> 16),
                                .target_y = static_cast<std::int16_t>(cursor.y >> 16),
                                .direction = team.unhashed.cursor_way,
                                .handle = team.unhashed.target_handle});

    // WA.exe plays sound 119 here.
    if (traits.uses_cursor == 0) {
        return;
    }

    if (state == sim::WormState::KNOCKED && match.settings.super_weapons != sim::SuperWeapons::OFF &&
        match.settings.rules().flying_click_launches_super_weapon()) {
        context.push(sim::TeamMessage<sim::MessageId::JUMP>{.team = block.team});
        return;
    }

    if (state == sim::WormState::AIMING || keeps_control || state == sim::WormState::AWAITING_SPAWN) {
        context.push(sim::TeamMessage<sim::MessageId::FIRE>{.team = block.team});
    }
}

}  // namespace wh::controls
