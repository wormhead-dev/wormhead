// SPDX-License-Identifier: GPL-3.0-or-later
// The game manager, the root of the object tree: the manager's handler,
// falling through to its base, which passes what it does not keep to
// everything below.
#include <manager/lines.hh>
#include <manager/manager_frame.hh>
#include <manager/manager_sound.hh>
#include <manager/manager_update.hh>
#include <manager/scales.hh>
#include <manager/turn.hh>
#include <match/handlers.hh>
#include <match/send.hh>
#include <match/simultaneous_turns.hh>
#include <teams/team_records.hh>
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

// The retreat a used weapon gives the turn (weapon_retreat_ms), by the state
// of the turn's worm.
void set_weapon_retreat(Manager& manager, MatchState& match, Weapon weapon) {
    ManagerTurnBlock& turn = manager.turn;
    const std::optional<WormState> state =
        turn.team == 0 ? std::nullopt : std::optional{worm_record(match, turn.team, turn.worm).control_state};
    turn.retreat_time_total_ms = weapon_retreat_ms(match, weapon, turn.retreat_time_total_ms, state);
}

// Message HEALTH_LOST (the turn statistics, and the kill statistics): a worm
// lost health, perhaps for good: the statistics of the turn's shooter and of
// its victim.
void record_damage(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const bool simultaneous = simultaneous_active(match) && match.simultaneous_turns.has_value();
    std::int32_t shooter_team = static_cast<std::int32_t>(turn.last_team);
    std::int32_t shooter_worm = static_cast<std::int32_t>(turn.last_worm);
    if (simultaneous) {
        shooter_team = match.simultaneous_turns.value().source_team;
        shooter_worm = match.simultaneous_turns.value().source_worm;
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

    if (simultaneous) {
        if (!add_simultaneous_shot_damage(match, static_cast<std::uint32_t>(shooter_team),
                                          static_cast<std::uint32_t>(shooter_worm), static_cast<std::uint32_t>(damage),
                                          victim.health == 0)) {
            SimultaneousTeamTurn& team_turn =
                match.simultaneous_turns.value().teams[static_cast<std::uint32_t>(shooter_team) - 1];
            team_turn.damage_dealt += static_cast<std::uint32_t>(damage);
            if (victim.health == 0) {
                ++team_turn.kills;
            }
        }
    }

    delivery.forward(message);
}

// Message WEAPON_USED: the turn's worm used a weapon.
void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    const auto used = decode<WeaponUsed>(message);
    if (simultaneous_turn(match)) {
        const Weapon weapon = used.weapon;
        if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
            match.unported.note("message WEAPON_USED with a weapon past the table");
            return;
        }

        const auto team = static_cast<std::uint32_t>(used.team);
        if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team)) {
            delivery.forward(message);
            return;
        }

        if (!reserve_simultaneous_ammo(match, team, weapon)) {
            return;
        }

        const WeaponDef& definition = weapon_def(match.setup, weapon);
        SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
        if (definition.ends_turn != 0) {
            add_simultaneous_team_shot(match, team, static_cast<std::uint32_t>(used.worm));
        }
        // WORMHEAD logic is past repeating_weapons_keep_retreat's cut-off:
        // only a shot without repeats sets the retreat time again.
        if (used.repeats_pending == 0) {
            const std::uint32_t active = team_record(match, team).active_worm;
            const std::optional<WormState> state = active >= 1 && active <= 8
                                                       ? std::optional{worm_record(match, team, active).control_state}
                                                       : std::nullopt;
            team_turn.retreat_time_total_ms = weapon_retreat_ms(match, weapon, team_turn.retreat_time_total_ms, state);
        }

        if (definition.ends_turn != 0) {
            team_record(match, team).flags &= ~8u;
        }

        if (team_turn.worm_turn_ended == 0 && team_turn.retreat_active == 0 && used.shots != used.shot_limit &&
            definition.ends_turn != 0 && !settings.shots_keep_turn) {
            send_manager(delivery, WormDone{.team = static_cast<std::int32_t>(team)});
            team_turn.worm_turn_ended = 1;
        }

        if (definition.ends_turn != 0) {
            team_turn.shot_ended_turn = 1;
        }

        delivery.forward(message);

        if (definition.starts_retreat != 0 && (turn.cursors.placing_worms != 0 || !settings.shots_keep_turn) &&
            decode<WeaponUsed>(message).burst_shots == 1) {
            TurnSync& sync = match.transient.sync;
            if (sync.snapshot_taken == 0 && sync.replaying == 0) {
                sync.ready = 1;
            }
        }

        if (definition.ends_turn != 0) {
            team_turn.fired = 1;
        }

        if (definition.aim_style == AimStyle::IN_PLACE && in_place_type(definition) == InPlaceType::SELECT_WORM) {
            set_worm_choice(match, team, true);
        }

        return;
    }

    const Weapon weapon = used.weapon;
    if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
        match.unported.note("message WEAPON_USED with a weapon past the table");
        return;
    }

    const WeaponDef& definition = weapon_def(match.setup, weapon);

    if (used.repeats_pending == 0 || !settings.rules().repeating_weapons_keep_retreat()) {
        set_weapon_retreat(manager, match, weapon);
    }

    if (definition.ends_turn != 0) {
        // Between turns the turn's team is 0, and WA.exe clears the bit in
        // the word before its first team record; its own matches never send
        // 73 then.
        if (turn.team == 0) {
            match.unported.note("message WEAPON_USED between turns");
        } else {
            team_record(match, turn.team).flags &= ~8u;
        }
    }

    if (turn.worm_turn_ended == 0 && turn.retreat_active == 0 && used.shots != used.shot_limit &&
        definition.ends_turn != 0 && !settings.shots_keep_turn) {
        send_manager(delivery, WormDone{.team = static_cast<std::int32_t>(turn.team)});
        turn.worm_turn_ended = 1;
    }

    if (definition.ends_turn != 0) {
        turn.shot_ended_turn = 1;
    }

    delivery.forward(message);

    if (definition.starts_retreat != 0 && (turn.cursors.placing_worms != 0 || !settings.shots_keep_turn) &&
        decode<WeaponUsed>(message).burst_shots == 1) {  // read again after the children, as WA.exe does
        TurnSync& sync = match.transient.sync;
        if (sync.snapshot_taken == 0 && sync.replaying == 0) {
            sync.ready = 1;
        }
    }

    if (definition.ends_turn != 0) {
        turn.fired = 1;
    }

    if (definition.aim_style == AimStyle::IN_PLACE && in_place_type(definition) == InPlaceType::SELECT_WORM) {
        match.data.frame.worm_select = 1;
    }
}

// Message WEAPON_PUT_AWAY: the weapon is done with; the retreat starts.
void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    const Weapon weapon = decode<WeaponPutAway>(message).weapon;
    if (simultaneous_turn(match)) {
        if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
            match.unported.note("message WEAPON_PUT_AWAY with a weapon past the table");
            return;
        }

        const auto team = static_cast<std::uint32_t>(decode<WeaponPutAway>(message).team);
        if (team >= 1 && team <= SIMULTANEOUS_TEAM_SLOTS && simultaneous_plays(match, team)) {
            const WeaponDef& definition = weapon_def(match.setup, weapon);
            SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
            if (definition.starts_retreat != 0 && (turn.cursors.placing_worms != 0 || !settings.shots_keep_turn)) {
                team_turn.retreat_active = 1;

                // WORMHEAD logic is past repeating_weapons_keep_retreat's
                // cut-off: a repeated placed weapon keeps its retreat time.
                if (!(definition.aim_style == AimStyle::PLACED && placed_type(definition) != PlacedType::SINGLE)) {
                    const std::uint32_t active = team_record(match, team).active_worm;
                    const std::optional<WormState> state =
                        active >= 1 && active <= 8 ? std::optional{worm_record(match, team, active).control_state}
                                                   : std::nullopt;
                    team_turn.retreat_time_total_ms =
                        weapon_retreat_ms(match, weapon, team_turn.retreat_time_total_ms, state);
                }

                if (team == turn.team) {
                    turn.timer_target = 0;
                }
            }
        }

        delivery.forward(message);
        return;
    }

    if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
        match.unported.note("message WEAPON_PUT_AWAY with a weapon past the table");
        return;
    }

    const WeaponDef& definition = weapon_def(match.setup, weapon);
    if (definition.starts_retreat != 0 && (turn.cursors.placing_worms != 0 || !settings.shots_keep_turn)) {
        turn.retreat_active = 1;

        if (!(definition.aim_style == AimStyle::PLACED && placed_type(definition) != PlacedType::SINGLE &&
              settings.rules().repeating_weapons_keep_retreat())) {
            set_weapon_retreat(manager, match, weapon);
        }

        turn.timer_target = 0;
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
        if (utility == Weapon::DAMAGEX2) {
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
    if (limit != 0 && static_cast<std::int32_t>(turn.turn_time_doublings) >= limit) {
        return;
    }

    ++turn.turn_time_doublings;

    if (!match.settings.rules().turn_time_extension_reported()) {
        return;
    }

    send_registered(delivery, 0, RegistryKind::MANAGER,
                    TurnTimeExtended{.team = static_cast<std::int32_t>(turn.team),
                                     .amount = 1,
                                     .doublings = static_cast<std::int32_t>(turn.turn_time_doublings)});
}

// The actual shooter of an attack message's damage in a simultaneous window:
// the attack's team and that team's worm, restored when the message has been
// passed on.
class SimultaneousDamageSource {
public:
    SimultaneousDamageSource(MatchState& match, std::int32_t team)
        : match_(match)
        , active_(simultaneous_active(match) && match.simultaneous_turns.has_value()) {
        if (!active_) {
            return;
        }

        SimultaneousTurnState& state = match_.simultaneous_turns.value();
        previous_team_ = state.source_team;
        previous_worm_ = state.source_worm;
        previous_shot_ = state.source_shot;
        previous_depth_ = state.source_depth;
        if (team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS)) {
            selected_team_ = static_cast<std::uint8_t>(team);
            selected_shot_ = begin_simultaneous_attack(match_, static_cast<std::uint32_t>(team));
        } else {
            state.source_team = 0;
            state.source_worm = 0;
            state.source_shot = 0;
            state.source_depth = previous_depth_ + 1;
        }
    }

    ~SimultaneousDamageSource() {
        if (!active_) {
            return;
        }

        if (selected_shot_ != 0 && finish_simultaneous_attack(match_, selected_team_, selected_shot_)) {
            return;
        }

        restore_simultaneous_source(match_, previous_team_, previous_worm_, previous_shot_, previous_depth_);
    }

    SimultaneousDamageSource(const SimultaneousDamageSource&) = delete;
    SimultaneousDamageSource& operator=(const SimultaneousDamageSource&) = delete;

private:
    MatchState& match_;
    bool active_ = false;
    std::uint8_t previous_team_ = 0;
    std::uint8_t previous_worm_ = 0;
    std::uint32_t previous_shot_ = 0;
    std::uint32_t previous_depth_ = 0;
    std::uint8_t selected_team_ = 0;
    std::uint32_t selected_shot_ = 0;
};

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
        const auto rise = decode<WaterRise>(message);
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

}  // namespace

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
        const SimultaneousDamageSource source(match, blast.team);
        receive_base(manager, message, delivery);
        return;
    }
    case MessageId::PUSH: {
        const auto push = decode<Push>(message);
        const SimultaneousDamageSource source(match, push.team);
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
        if (simultaneous_turn(match)) {
            const std::int32_t word = decode<EndTurn>(message).team;
            if (word < 1 || word > static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS)) {
                return;
            }

            const auto team = static_cast<std::uint32_t>(word);
            if (!simultaneous_plays(match, team)) {
                return;
            }

            if (match.simultaneous_turns.value().teams[team - 1].shot_ended_turn == 0) {
                queue_team_line(delivery, nearest_other_team_or(match, team, turn.active_worm_x, turn.active_worm_y),
                                ids::SpeechCategory::COWARD);
            }

            hold_physics(match, 12);
            end_simultaneous_team(manager, delivery, team);
            return;
        }

        if (turn.team == 0) {
            return;
        }

        // A turn ended without a shot: a coward, says the nearest other
        // team.
        if (turn.shot_ended_turn == 0) {
            queue_team_line(delivery, nearest_other_team_or(match, turn.team, turn.active_worm_x, turn.active_worm_y),
                            ids::SpeechCategory::COWARD);
        }

        hold_physics(match, 12);
        end_turn(manager, delivery);
        turn.turn_end_phase = 1;
        return;
    case MessageId::SURRENDER: {
        // A team surrenders; when it has the turn, the turn ends too.
        const std::int32_t team = decode<Surrender>(message).team;
        if (simultaneous_turn(match)) {
            const bool playing = team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS) &&
                                 simultaneous_plays(match, static_cast<std::uint32_t>(team));
            receive_base(manager, message, delivery);

            if (playing) {
                end_simultaneous_team(manager, delivery, static_cast<std::uint32_t>(team));
                hold_physics(match, 12);
            }

            queue_team_line(
                delivery,
                nearest_other_team_or(match, static_cast<std::uint32_t>(team), turn.active_worm_x, turn.active_worm_y),
                ids::SpeechCategory::COWARD);
            return;
        }

        const bool has_turn = team == static_cast<std::int32_t>(turn.team);
        receive_base(manager, message, delivery);

        if (has_turn) {
            end_turn(manager, delivery);
            turn.turn_end_phase = 1;
            hold_physics(match, 12);
        }

        // And the nearest other team calls it a coward.
        queue_team_line(
            delivery,
            nearest_other_team_or(match, static_cast<std::uint32_t>(team), turn.active_worm_x, turn.active_worm_y),
            ids::SpeechCategory::COWARD);
        return;
    }
    case MessageId::SELECT_WEAPON:
        if (simultaneous_turn(match)) {
            const auto choice = decode<SelectWeapon>(message);
            const auto team = static_cast<std::uint32_t>(choice.team);
            // WORMHEAD logic is past retreat_blocks_weapon_select's cut-off.
            if (team >= 1 && team <= SIMULTANEOUS_TEAM_SLOTS && simultaneous_plays(match, team)) {
                const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
                if (team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0) {
                    return;
                }
            }

            receive_base(manager, message, delivery);
            return;
        }

        if (turn.retreat_active != 0 && settings.rules().retreat_blocks_weapon_select()) {
            return;
        }

        receive_base(manager, message, delivery);
        return;
    case MessageId::SUDDEN_DEATH:
        if (!settings.no_team_draw_after_delay) {
            turn.sudden_death_turns = 1;
        }

        turn.round_time_left_ms = 0;
        return;
    case MessageId::NEXT_WORM: {
        if (simultaneous_turn(match)) {
            const auto team = static_cast<std::uint32_t>(decode<NextWorm>(message).team);
            if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team) ||
                !may_choose_worm(match, team) || match.simultaneous_turns.value().expired != 0) {
                return;
            }

            const bool holder = team == turn.team;
            const std::uint32_t worm = holder ? turn.worm : team_record(match, team).active_worm;
            if (worm == 0 || worm_record(match, team, worm).turn_running != 0) {
                return;
            }

            // WORMHEAD logic is past placing_blocks_next_worm's cut-off.
            if (turn.cursors.placing_worms != 0) {
                return;
            }

            receive_base(manager, message, delivery);

            if (match.data.random.game_state != GameState::FAULT) {
                match.simultaneous_turns.value().teams[team - 1].worm =
                    static_cast<std::uint8_t>(team_record(match, team).active_worm);
            }

            if (!holder || match.data.random.game_state == GameState::FAULT) {
                return;
            }

            const TeamRecord& record = team_record(match, turn.team);
            turn.worm = record.active_worm;

            if (turn.worm >= 1 && turn.worm <= 8 &&
                worm_record(match, turn.team, turn.worm).control_state != WormState::AWAITING_SPAWN) {
                const ObjectId active = find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team),
                                                  static_cast<std::int32_t>(turn.worm));
                if (active != NO_OBJECT) {
                    delivery.call(active, [&](auto& object, MatchDelivery&) {
                        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                            turn.active_worm_x = object.entity.block.x;
                            turn.active_worm_y = object.entity.block.y;
                        }
                    });
                }
            }

            turn.last_team = turn.team;
            turn.last_worm = turn.worm;
            return;
        }

        if (match.data.frame.worm_select == 0) {
            return;
        }

        if (decode<NextWorm>(message).team != static_cast<std::int32_t>(turn.team)) {
            return;
        }

        if (worm_record(match, turn.team, turn.worm).turn_running != 0) {
            return;
        }

        if (settings.rules().placing_blocks_next_worm() && turn.cursors.placing_worms != 0) {
            return;
        }

        receive_base(manager, message, delivery);

        if (match.data.random.game_state == GameState::FAULT) {
            return;
        }

        const TeamRecord& record = team_record(match, turn.team);
        turn.worm = record.active_worm;

        if (worm_record(match, turn.team, turn.worm).control_state != WormState::AWAITING_SPAWN) {
            const ObjectId worm = find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team),
                                            static_cast<std::int32_t>(turn.worm));
            if (worm != NO_OBJECT) {
                delivery.call(worm, [&](auto& object, MatchDelivery&) {
                    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                        turn.active_worm_x = object.entity.block.x;
                        turn.active_worm_y = object.entity.block.y;
                    }
                });
            }
        }

        turn.last_team = turn.team;
        turn.last_worm = turn.worm;
        return;
    }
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
            if (simultaneous_turn(match)) {
                set_worm_choice(match, static_cast<std::uint32_t>(decode<KeyPressed>(message).team), false);
            } else {
                match.data.frame.worm_select = 0;
            }
        }

        receive_base(manager, message, delivery);
        return;
    case MessageId::HEALTH_LOST:
        record_damage(manager, message, delivery);
        return;
    case MessageId::WEAPON_USED:
        weapon_used(manager, message, delivery);
        return;
    case MessageId::WEAPON_PUT_AWAY:
        weapon_done(manager, message, delivery);
        return;
    case MessageId::CRATE_BONUS: {
        const std::uint32_t team = turn.last_team;
        if (team == 0) {
            return;
        }

        TeamRecord& record = team_record(match, team);
        record.hud_figure = math::wrapping_add(record.hud_figure, decode<CrateBonus>(message).figure);
        receive_base(manager, message, delivery);
        // Read again after the children, as WA.exe does.
        const auto seconds = static_cast<std::uint32_t>(decode<CrateBonus>(message).seconds);
        turn.turn_time_left_ms =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(turn.turn_time_left_ms) + 1000u * seconds);
        return;
    }
    case MessageId::WAIT:
        turn.timer_frozen = 1;
        return;
    case MessageId::TEAM_READY:
        turn.timer_frozen = 0;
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
