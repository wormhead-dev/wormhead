// SPDX-License-Identifier: GPL-3.0-or-later
// The game manager, the root of the object tree: the manager's handler,
// falling through to its base, which passes what it does not keep to
// everything below.
#include <manager/lines.hh>
#include <manager/manager_frame.hh>
#include <manager/manager_internal.hh>
#include <manager/manager_sound.hh>
#include <manager/manager_update.hh>
#include <manager/rising_water.hh>
#include <manager/scales.hh>
#include <manager/turn.hh>
#include <match/handlers.hh>
#include <match/round_gate.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <turn/attack_scope.hh>
#include <turn/immediate_shots.hh>
#include <turn/shot_policy.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_flow_policy.hh>
#include <turn/turn_policy.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/crate_bonus.hh>
#include <wh/sim/messages/earthquake.hh>
#include <wh/sim/messages/explosion_hit.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/hold_camera.hh>
#include <wh/sim/messages/old_rule_on.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/set_wind_target.hh>
#include <wh/sim/messages/status_line.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/turn_time_extended.hh>
#include <wh/sim/messages/utility_effect.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/messages/worm_message.hh>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

namespace wh::sim {

std::uint32_t weapon_retreat_ms(const MatchState& match, Weapon weapon, std::uint32_t total,
                                std::optional<WormState> state) {
    const Settings& settings = match.settings;
    const WeaponDef& definition = weapon_def(match.setup, weapon);
    const auto least = static_cast<std::int32_t>(1000u * settings.min_retreat_seconds);
    std::uint32_t retreat = 0;
    if (definition.retreat_time >= 0) {
        const std::int32_t rounded = math::wrapping_mul(definition.retreat_time, 1000) / 1000;
        const std::int32_t floor = settings.rules().scheme_retreat_floor()
                                       ? static_cast<std::int32_t>(1000u * settings.retreat_seconds)
                                       : static_cast<std::int32_t>(total);
        retreat = static_cast<std::uint32_t>(rounded <= floor ? floor : rounded);
    }

    if (!state) {
        return retreat;
    }

    bool keeps_control = keeps_weapon_control(*state);
    if (*state == WormState::KNOCKED && settings.super_weapons != SuperWeapons::OFF &&
        settings.rules().knocked_super_worm_keeps_control()) {
        keeps_control = true;
    }

    if (keeps_control) {
        const auto retreat_ms = static_cast<std::int32_t>(retreat);
        retreat = static_cast<std::uint32_t>(retreat_ms > least ? retreat_ms : least);
    }

    return retreat;
}

namespace {

// Message PRE_PHYSICS: everything below runs its part, then the world's physics
// pass.
void pre_physics(Manager& manager, const Message& message, MatchDelivery& delivery) {
    manager.frame.in_step = 1;
    delivery.forward(message);
    run_physics(delivery);
}

// Message FRAME: everything below runs its frame, then the manager's own
// frame work and the turn's update. Without a display, a played
// recording whose physics has settled ends the round.
void frame(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    if (settings.plays_recording && manager.turn.drop_falling != 0 && !settings.recorded_online) {
        manager.turn.drop_announced = 0;
    }

    delivery.forward(message);
    manager_frame_work(manager, delivery);
    manager.frame.in_step = 0;
    update_turn(manager, delivery);

    if (match.data.frame.physics_countdown == 0 && match.transient.lose_control_timer == 0 &&
        !match.setup.has_display && settings.plays_recording && settings.recorded_online) {
        match.data.random.game_state = GameState::PLAYBACK_SETTLED;
    }
}

// Message HEALTH_LOST (the turn statistics, and the kill statistics): a worm
// lost health, perhaps for good: the statistics of the turn's shooter and of
// its victim.
void record_damage(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const ShotPolicy& policy = turn_policy(match).shots();
    std::int32_t shooter_team = static_cast<std::int32_t>(turn.last_team);
    std::int32_t shooter_worm = static_cast<std::int32_t>(turn.last_worm);
    bool environmental = false;
    const ImmediateShotTurn* const shot_turn = immediate_damage_source(match);
    const bool late_hit = shot_turn != nullptr && shot_turn->closed;
    if (shot_turn != nullptr) {
        shooter_team = static_cast<std::int32_t>(shot_turn->team);
        shooter_worm = static_cast<std::int32_t>(shot_turn->worm);
    } else {
        policy.resolve_damage_source(match, turn, shooter_team, shooter_worm, environmental);
    }

    if (shooter_team == 0 || shooter_worm == 0) {
        return;
    }

    const auto lost = decode<HealthLost>(message);
    const std::int32_t victim_team = lost.team;
    const std::int32_t victim_worm = lost.worm;
    const std::int32_t damage = lost.amount;
    const std::int32_t knocked_out = lost.counts;
    if (victim_team < 1 || victim_team > 6 || victim_worm < 1 || victim_worm > 8) {
        match.unported.note("message HEALTH_LOST for a worm past the roster");
        return;
    }

    // The match's per-team damage and kill totals are the game log's.
    WormRecord& victim =
        worm_record(match, static_cast<std::uint32_t>(victim_team), static_cast<std::uint32_t>(victim_worm));
    const auto bits = static_cast<std::uint32_t>(damage);
    bool counted = true;
    if (victim.health == 0) {
        if (knocked_out == 0) {
            counted = false;
        } else {
            ++match.data.teams.turn_kills;
        }
    }

    if (counted && knocked_out != 0) {
        auto& turn_damage = match.data.teams.teams[0].previous_alliance_group;
        turn_damage = static_cast<std::int32_t>(static_cast<std::uint32_t>(turn_damage) + bits);
        victim.damage_received += bits;
        WormRecord& source =
            worm_record(match, static_cast<std::uint32_t>(shooter_team), static_cast<std::uint32_t>(shooter_worm));

        if (alliance_of(match, static_cast<std::uint32_t>(shooter_team)) ==
            alliance_of(match, static_cast<std::uint32_t>(victim_team))) {
            source.damage_to_allies += bits;

            if (victim.health == 0) {
                ++source.allies_killed;
            }
        } else {
            victim.killer_slot = static_cast<std::uint32_t>(shooter_worm);
            victim.killer_team = static_cast<std::uint32_t>(shooter_team);
            source.damage_to_enemies += bits;

            if (victim.health == 0) {
                ++source.kills;
                ++source.queued_reactions;
            }
        }
    }

    if (knocked_out == 0) {
        return;
    }

    if (shot_turn != nullptr) {
        record_immediate_shot_damage(match, bits, victim.health == 0);
        if (late_hit) {
            delivery.forward(message);
            return;
        }
    }

    // The kill statistics.
    if (turn.highest_damage_team == 0 || static_cast<std::uint32_t>(damage) > turn.highest_damage) {
        turn.highest_damage = static_cast<std::uint32_t>(damage);
        turn.highest_damage_team = static_cast<std::uint32_t>(victim_team);
    }

    const Settings& settings = match.settings;
    const std::int32_t victim_alliance = settings.roster[static_cast<std::size_t>(victim_team - 1)].alliance;
    const std::int32_t shooter_alliance = settings.roster[static_cast<std::size_t>(shooter_team - 1)].alliance;
    // A revenge: the victim's worm was the last to hurt the shooter's
    // (the kill statistics, reads the shooter's worm record).
    const WormRecord& shooter =
        worm_record(match, static_cast<std::uint32_t>(shooter_team), static_cast<std::uint32_t>(shooter_worm));
    if (static_cast<std::uint32_t>(victim_team) == shooter.killer_team &&
        static_cast<std::uint32_t>(victim_worm) == shooter.killer_slot) {
        turn.killed_by_team = static_cast<std::uint32_t>(shooter_team);
    }

    if (victim_alliance == shooter_alliance) {
        if (victim_team == shooter_team && shooter_worm == victim_worm) {
            turn.self_kill_team = static_cast<std::uint32_t>(shooter_team);
        } else {
            turn.ally_kill_team = static_cast<std::uint32_t>(shooter_team);
        }
    }

    turn.damage_dealt += static_cast<std::uint32_t>(damage);

    if (victim.health == 0) {
        ++turn.kills;
    }

    if (shot_turn == nullptr) {
        policy.record_shot_damage(match, turn, static_cast<std::uint32_t>(shooter_team),
                                  static_cast<std::uint32_t>(shooter_worm), bits, victim.health == 0, environmental);
    }

    delivery.forward(message);
}

// Message UTILITY_EFFECT: a utility's effect, by its weapon kind. The Damage x2 and the
// Crate Spy each set a bit in the team's flags, and the Damage x2 sets the
// frame's multiplier (movement_speed) to 2 at once; the Double Time gives
// more turn time.
void utility_effect(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const auto effect = decode<UtilityEffect>(message);
    const Weapon utility = effect.code;
    if (utility == Weapon::DAMAGEX2 || utility == Weapon::CRATESPY) {
        if (utility == Weapon::DAMAGEX2 && !rounds_gated(match)) {
            match.data.frame.movement_speed = 2;
        }

        const std::int32_t team = effect.team;
        if (team < 1 || team > 6) {
            match.unported.note("message UTILITY_EFFECT for a team past the roster");
            return;
        }

        // The Crate Spy's display flag is a frontend's.
        if (utility == Weapon::CRATESPY) {
            delivery.emit(CratesShown{.team = team});
        }

        team_record(match, static_cast<std::uint32_t>(team)).flags |=
            1u << (weapon_def(match.setup, utility).parameter & 0x1F);
        return;
    }

    if (utility != Weapon::DOUBLE_TIME) {
        return;
    }

    const std::uint8_t limit = match.settings.utility_turn_limit;
    std::uint32_t& doublings =
        turn_policy(match).teams().turn_time_doublings(match, turn, static_cast<std::uint32_t>(effect.team));
    if (limit != 0 && static_cast<std::int32_t>(doublings) >= limit) {
        return;
    }

    ++doublings;

    if (!match.settings.rules().turn_time_extension_reported()) {
        return;
    }

    send_registered(delivery, 0, RegistryKind::MANAGER,
                    TurnTimeExtended{.team = static_cast<std::int32_t>(turn.team),
                                     .amount = 1,
                                     .doublings = static_cast<std::int32_t>(doublings)});
}

}  // namespace

// The base handler.
void receive_base(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerFrameBlock& frame = manager.frame;

    switch (message.id) {
    case MessageId::PRE_PHYSICS:
        pre_physics(manager, message, delivery);
        return;
    case MessageId::OLD_RULE_ON:
        if (match.settings.rules().old_rule_message_ignored()) {
            return;
        }

        // Before the rules ignore it, word 0 turns one of the old rules
        // on.
        switch (decode<OldRuleOn>(message).rule) {
        case OldRule::DROP_EXCLUSION_SHIFTED:
            match.data.random.excluded_drop_kind_shift = 1;
            break;
        case OldRule::PARTICLE_VARIANT:
            match.data.random.particle_event_variant = 1;
            break;
        case OldRule::SCORE_SPENDING_BLOCKED:
            match.data.random.score_spending_blocked = 1;
            break;
        default:
            break;
        }

        delivery.forward(message);
        return;
    case MessageId::CAMERA:  // the camera holds
        delivery.emit(CameraHold{.frames = math::wrapping_neg(decode<HoldCamera>(message).frames)});
        return;
    case MessageId::SELECT_WEAPON:
    case MessageId::TURN_STARTS:
    case MessageId::SWITCH_WORM:
    case MessageId::NEXT_WORM:
        // The camera holds no longer.
        delivery.emit(CameraHold{.frames = 0});
        delivery.forward(message);
        return;
    case MessageId::ROUND_OVER:
        finish_immediate_round_shots(match);
        delivery.forward(message);
        frame.crowd_called = 1;
        return;
    case MessageId::SET_WIND_TARGET:
        match.world.water.wind = decode<SetWindTarget>(message).wind.raw();
        delivery.forward(message);
        return;
    case MessageId::STATUS_LINE: {
        const auto words = decode<StatusLineWords>(message);
        if (const auto slot = post_line(match, words.line.kind, words.line.clear != 0)) {
            delivery.emit(LineQueued{.line = words.line, .text = words.text, .slot = *slot});
        }

        return;
    }
    case MessageId::WATER_RISE: {
        const WaterRise rise = rise_taken(match, frame, decode<WaterRise>(message));
        frame.water_rise_seconds = rise.seconds;
        frame.water_rise_from = math::Fixed::from_int(match.data.frame.water_level).raw();
        frame.water_rise_to = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(math::wrapping_sub(match.data.frame.water_level, rise.pixels)) << 16);
        frame.water_rise_to = std::max(frame.water_rise_to, 0);
        frame.water_rise_progress = 0;
        hold_physics(match, 12);
        return;
    }
    case MessageId::FLASH:
        delivery.emit(decode<Flash>(message));
        say_random_line(delivery, MATCH_LINE, FLASH_LIST);
        frame.flash_seconds = decode<Flash>(message).seconds;
        frame.flash_progress = 0;
        return;
    case MessageId::RAIN: {
        delivery.emit(decode<Rain>(message));
        match.data.random.event_this_turn = 1;

        if (match.setup.announce_events != 0) {
            say_random_line(delivery, MATCH_LINE, 0);
        }

        const Rain rain = decode<Rain>(message);
        frame.rain_parameter = rain.parameter;
        match.immediate_shots.rain_shot = rain.count == 0 ? 0 : match.immediate_shot_in_scope;
        frame.rain_left = rain.count;
        frame.rain_timer_ms = 0;
        frame.rain_interval_ms = rain.interval_ms;
        frame.rain_weapon = rain.weapon;
        return;
    }
    case MessageId::EARTHQUAKE: {
        delivery.emit(decode<Earthquake>(message));
        match.data.random.event_this_turn = 1;
        const auto quake = decode<Earthquake>(message);
        frame.quake_seconds = quake.seconds;
        frame.quake_progress = 0;
        match.data.random.active_team = quake.active_team;

        if (match.setup.announce_events != 0) {
            say_random_line(delivery, MATCH_LINE, 0);
        }

        return;
    }
    case MessageId::SCALES_OF_JUSTICE: {
        // Their sound is queued on the screen at priority 5 once the message
        // has passed on.
        constexpr std::int32_t SCALES_PRIORITY = 5;
        balance_health(delivery);
        delivery.forward(message);
        queue_screen_sound(delivery, ids::EffectSample::SCALES_OF_JUSTICE, SCALES_PRIORITY);
        return;
    }
    default:
        // 3, 4, 5, 28, 72, 130 and 132 also drive the camera,
        // the sound, the replay's speed or the local input on the way.
        delivery.forward(message);
        return;
    }
}

void receive(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    switch (message.id) {
    case MessageId::FRAME:
        frame(manager, message, delivery);
        return;
    case MessageId::WORM_DIED:
        if (turn.last_team != 0) {
            turn.worm_died = 1;
        }

        return;
    case MessageId::HOME_RUN:
        if (turn.last_team == 0 || turn.last_worm == 0) {
            match.unported.note("message HOME_RUN without a shown worm");
            return;
        }

        ++worm_record(match, turn.last_team, turn.last_worm).home_runs;
        return;
    case MessageId::EXPLOSION: {
        const auto blast = decode<Explosion>(message);
        turn.active_worm_x = blast.x;
        turn.active_worm_y = blast.y;
        const AttackScope source(match, blast.team);
        receive_base(manager, message, delivery);
        return;
    }
    case MessageId::PUSH: {
        const auto push = decode<Push>(message);
        const AttackScope source(match, push.team);
        receive_base(manager, message, delivery);
        return;
    }
    case MessageId::EXPLOSION_HIT: {
        const std::uint32_t team = turn.last_team;
        if (team == 0 || settings.rules().explosion_hit_ignored()) {
            return;
        }

        const std::int32_t code = decode<ExplosionHit>(message).hit_percent;
        if (code >= 100) {
            turn.status_teams[0] = team;
        } else if (code >= 80) {
            turn.status_teams[1] = team;
        } else if (code >= 65) {
            turn.status_teams[2] = team;
        } else if (code >= 50) {
            turn.status_teams[3] = team;
        }

        return;
    }
    case MessageId::END_TURN:
        turn_policy(match).flow().end_turn_message(manager, message, delivery);
        return;
    case MessageId::SURRENDER: {
        // A team surrenders; when it has the turn, the turn ends too.
        const std::int32_t team = decode<Surrender>(message).team;
        const TurnFlowPolicy& policy = turn_policy(match).flow();
        const bool has_turn = policy.surrender_has_turn(match, turn, team);
        receive_base(manager, message, delivery);

        if (has_turn) {
            policy.finish_surrender(manager, delivery, team);
        }

        // And the nearest other team calls it a coward.
        queue_team_line(
            delivery,
            nearest_other_team_or(match, static_cast<std::uint32_t>(team), turn.active_worm_x, turn.active_worm_y),
            ids::SpeechCategory::COWARD);
        return;
    }
    case MessageId::SELECT_WEAPON: {
        const auto team = static_cast<std::uint32_t>(decode<SelectWeapon>(message).team);
        if (turn_policy(match).teams().blocks_weapon_select(match, turn, team)) {
            return;
        }

        receive_base(manager, message, delivery);
        return;
    }
    case MessageId::SUDDEN_DEATH:
        if (!settings.no_team_draw_after_delay) {
            turn.sudden_death_turns = 1;
        }

        turn.round_time_left_ms = 0;
        return;
    case MessageId::NEXT_WORM:
        turn_policy(match).flow().next_worm(manager, message, delivery);
        return;
    case MessageId::SHOW_DAMAGE: {
        receive_base(manager, message, delivery);

        if (react_to_turn(manager, delivery) && settings.rules().shown_damage_cuts_waits()) {
            match.data.frame.physics_countdown = std::min(match.data.frame.physics_countdown, -100);
            match.transient.lose_control_timer = std::min(match.transient.lose_control_timer, -100);
        }

        turn.reacted = 1;
        return;
    }
    case MessageId::KEY_PRESSED:
        if (manager.frame.panel_hide_delay == 0) {
            manager.frame.panel_hide_delay = 50;
        }

        if (!settings.worm_select_after_moving) {
            turn_policy(match).teams().clear_worm_choice_on_key(
                match, static_cast<std::uint32_t>(decode<KeyPressed>(message).team));
        }

        receive_base(manager, message, delivery);
        return;
    case MessageId::HEALTH_LOST:
        record_damage(manager, message, delivery);
        return;
    case MessageId::WEAPON_USED:
        turn_policy(match).flow().weapon_used(manager, message, delivery);
        return;
    case MessageId::WEAPON_PUT_AWAY:
        turn_policy(match).flow().weapon_done(manager, message, delivery);
        return;
    case MessageId::CRATE_BONUS: {
        const TeamTurnPolicy& policy = turn_policy(match).teams();
        const std::uint32_t team = policy.message_team(match, turn, message);
        if (team == 0) {
            return;
        }

        TeamRecord& record = team_record(match, team);
        record.hud_figure = math::wrapping_add(record.hud_figure, decode<CrateBonus>(message).figure);
        receive_base(manager, message, delivery);
        // Read again after the children, as WA.exe does.
        const auto seconds = static_cast<std::uint32_t>(decode<CrateBonus>(message).seconds);
        std::int32_t& time_left_ms = policy.turn_time_left_ms(match, turn, team);
        time_left_ms = static_cast<std::int32_t>(static_cast<std::uint32_t>(time_left_ms) + 1000u * seconds);
        return;
    }
    case MessageId::WAIT:
    case MessageId::TEAM_READY: {
        const TeamTurnPolicy& policy = turn_policy(match).teams();
        const std::uint32_t team = policy.message_team(match, turn, message);
        policy.hold_turn_time(match, turn, team, message.id == MessageId::WAIT);
        return;
    }
    case MessageId::OPEN_ROUND:
        receive_open_round(match, message);
        return;
    case MessageId::TURN_TIME_UP:
        receive_turn_time_up(manager, match, message);
        return;
    case MessageId::UTILITY_EFFECT:
        utility_effect(manager, message, delivery);
        return;
    default:
        receive_base(manager, message, delivery);
        return;
    }
}

}  // namespace wh::sim
