// SPDX-License-Identifier: GPL-3.0-or-later
// WA's sequential turn mode: the one team's turn, its timeout and retreat,
// and the turn's own weapon-used and worm-choice messages.
#include <turn/sequential_turn_policy.hh>

#include <manager/crate_drop.hh>
#include <manager/lines.hh>
#include <manager/manager_internal.hh>
#include <manager/manager_sound.hh>
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <objects/drop_point.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <weapons/traits.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

// A worm still to be placed when the turn's time runs out is placed for its
// team: where a 9 by 16 box fits clear of the worms, or anywhere, or failing
// that in the middle above the water on a map with a border, or at random
// across the top of one without; the team then aims its Teleport there and
// fires it. Below logic version 2 the box is a crate's, 24 by 29, a bordered
// map's fallback shows no error, and the target goes with no direction or
// handle.
void place_on_timeout(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ManagerTurnBlock& turn = manager.turn;
    const bool by_respawn = match.settings.rules().timeout_places_by_respawn();
    std::optional<DropPoint> point;
    if (by_respawn) {
        point = pick_worm_respawn_position(match, DropRandom::MATCH);
    } else {
        point = find_drop_point(match, false, true, CRATE_BOX);

        if (!point) {
            point = find_drop_point(match, false, false, CRATE_BOX);
        }

        if (!point) {
            point = fallback_drop_point(match, DropRandom::MATCH);
        }
    }

    if (!point) {
        return;
    }

    const auto team = static_cast<std::int32_t>(turn.team);
    const std::int32_t aimed = by_respawn ? 1 : 0;
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    SetTarget{.team = team,
                              .worm = static_cast<std::int32_t>(turn.worm),
                              .target_x = static_cast<std::int16_t>(point->x.whole()),
                              .target_y = static_cast<std::int16_t>(point->y.whole()),
                              .direction = aimed,
                              .handle = aimed},
                    20);
    send_registered(delivery, 0, RegistryKind::MANAGER, FireKey{.team = team}, 4);
    send_registered(delivery, 0, RegistryKind::MANAGER, FireReleased{.team = team}, 4);

    // The camera looks at it, unless it is below where a worm may be
    // placed.
    if (point->y.whole() < match.data.frame.lowest_spawn_y) {
        set_focus(match, point->x, point->y);
    }
}

// The turn's time has run out with the worm free.
void time_up(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    const std::uint32_t team = turn.team;
    const WormState state = worm_record(match, team, turn.worm).control_state;
    if (state == WormState::AWAITING_SPAWN) {
        place_on_timeout(manager, delivery);
        return;
    }

    if (!settings.retreat_on_timeout) {
        // The nearest other team, or the team itself, finds it
        // boring.
        queue_team_line(delivery, nearest_other_team_or(match, team, turn.active_worm_x, turn.active_worm_y),
                        ids::SpeechCategory::BORING);
        hold_physics(match, 12);
        end_turn(manager, delivery);
        turn.turn_end_phase = 1;
        return;
    }

    if (settings.rules().timeout_ends_dead_worms_turn() && state == WormState::DEAD) {
        hold_physics(match, 12);
        end_turn(manager, delivery);
        turn.turn_end_phase = 1;
        return;
    }

    turn.retreat_active = 1;
    const bool keeps_control = keeps_weapon_control(state);
    const std::uint8_t seconds =
        keeps_control || state == WormState::KNOCKED ? settings.min_retreat_seconds : settings.retreat_seconds;
    turn.retreat_time_total_ms = 1000u * seconds;
    turn.timer_target = 0;

    if (settings.rules().timeout_told()) {
        // One message to the team and to its worm (TIMEOUT): the send to
        // the team tells the observer, the same words to the worm do not again.
        send_registered(delivery, static_cast<std::int32_t>(team), RegistryKind::TEAM, Timeout{});
        const Payload none = encode(Timeout{});
        send_registered(delivery, static_cast<std::int32_t>(16 * turn.team + turn.worm), RegistryKind::WORM,
                        message(delivery, MessageId::TIMEOUT, none, 0));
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

// The team, the worm's move and the retreat. Returns whether the update
// stops here.
bool run_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    TurnSync& sync = match.transient.sync;
    if (sync.replaying == 0 && sync.snapshot_taken == 0 && sync.ready == 0 && turn.team != 0 &&
        worm_out_of_control(match, turn.team, turn.worm)) {
        sync.ready = 1;  // the turn's ready flag, its gates already checked
    }

    delivery.emit(CratesShownUpdated{.team = static_cast<std::int32_t>(turn.team)});
    FrameBlock& frame = match.data.frame;

    if (turn.team != 0) {
        use_team_utilities(manager, delivery, turn.team);
        const std::uint32_t flags = team_record(match, turn.team).flags;
        if ((flags & DOUBLE_DAMAGE_FLAG) != 0) {
            frame.movement_speed = 2;
        }

        if ((flags & LOW_GRAVITY_FLAG) != 0) {
            frame.gravity_percent = 50;
        } else if (settings.rules().gravity_restored()) {
            frame.gravity_percent = 100;
        }
    }

    match.world.water.gravity = math::wrapping_mul(frame.gravity_percent, settings.gravity) / 100;

    if (turn.team != 0 && turn.worm_turn_ended == 0 && turn.crate_shower_left != 0) {
        shower_crate(manager, delivery);
    }

    const std::uint32_t team = turn.team;
    if (team == 0) {
        return false;
    }

    const WormRecord& worm = worm_record(match, team, turn.worm);
    if ((worm.pending_damage != 0 || worm_out_of_control(match, team, turn.worm)) && !settings.hurt_keeps_turn) {
        // The worm lost control; once its move is over the turn ends.
        if (sync.snapshot_taken != 0 || sync.ready != 0) {
            sync.ready = 1;
        }

        hold_physics(match, 12);
        end_turn(manager, delivery);
        turn.turn_end_phase = 1;
        return true;
    }

    if (worm.control_state == WormState::DEAD) {
        hold_physics(match, 12);
        end_turn(manager, delivery);
        turn.turn_end_phase = 1;
        return true;
    }

    if (turn.retreat_active != 0 && worm.turn_running == 0) {
        const auto total = static_cast<std::int32_t>(turn.retreat_time_total_ms);
        turn.retreat_active = 0;
        turn.retreat_expired = 0;
        turn.retreat_time_ms = static_cast<std::uint32_t>(total <= 0 ? 1 : total);
        send_registered(delivery, static_cast<std::int32_t>(team), RegistryKind::TEAM, CloseWeaponChoice{});
        send_manager(delivery, RetreatStarts{.team = static_cast<std::int32_t>(turn.team)});
        return true;
    }

    if (turn.retreat_time_ms != 0) {
        turn.retreat_time_ms -= FRAME_MS;

        if (static_cast<std::int32_t>(turn.retreat_time_ms) <= 0) {
            send_manager(delivery, WormDone{.team = static_cast<std::int32_t>(turn.team)});
            turn.retreat_expired = 1;
            turn.retreat_time_ms = 0;
            turn.worm_turn_ended = 1;
            return true;
        }
    }

    if (turn.retreat_expired != 0) {
        bool busy = false;
        const ObjectId team_object = find_team(delivery.objects(), static_cast<std::int32_t>(turn.team));
        if (team_object == NO_OBJECT) {
            match.unported.note("a retreat's end without the team's object");
            return false;
        }

        delivery.call(team_object, [&](auto& object, MatchDelivery&) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Team>) {
                busy = object.block.busy != 0;
            }
        });

        if (!busy || immediate_turn_end(match)) {
            hold_physics(match, 12);
            end_turn(manager, delivery);
            turn.turn_end_phase = 1;
            return true;
        }
    }

    return false;
}

}  // namespace

std::uint32_t SequentialTurnPolicy::state_checksum(const MatchState& /*match*/) const { return 0; }

bool SequentialTurnPolicy::timer_runs(MatchState& match, const ManagerTurnBlock& turn) const {
    if (turn.worm_turn_ended != 0 || turn.retreat_active != 0 || turn.retreat_time_ms != 0) {
        return false;
    }

    if (turn.team == 0 || turn.timer_frozen != 0) {
        return false;
    }

    return !match.settings.timer_waits_for_worm || worm_record(match, turn.team, turn.worm).turn_running == 0;
}

void SequentialTurnPolicy::count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const {
    if (turn.turn_time_left_ms == 0) {
        return;
    }

    // The turn's frame counts are statistics. The time running out ticks
    // its last tick.
    turn.turn_time_left_ms = math::wrapping_sub(turn.turn_time_left_ms, FRAME_MS);

    if (turn.turn_time_left_ms <= 0) {
        turn.turn_time_left_ms = 0;
        queue_countdown_tick(delivery, 0);
    }
}

void SequentialTurnPolicy::hold_turn_time(MatchState& /*match*/, ManagerTurnBlock& turn, std::uint32_t /*team*/,
                                          bool held) const {
    turn.timer_frozen = held ? 1 : 0;
}

std::int32_t& SequentialTurnPolicy::turn_time_left_ms(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                      std::uint32_t /*team*/) const {
    return turn.turn_time_left_ms;
}

std::uint32_t& SequentialTurnPolicy::turn_time_doublings(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                         std::uint32_t /*team*/) const {
    return turn.turn_time_doublings;
}

std::uint32_t SequentialTurnPolicy::message_team(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                                 const Message& /*message*/) const {
    return turn.last_team;
}

void SequentialTurnPolicy::start_turn_extension(Manager& /*manager*/, MatchDelivery& /*delivery*/) const {}

void SequentialTurnPolicy::end_turn(Manager& manager, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    // The game log's line is statistics.
    // WA.exe sends the three from one buffer; no handler writes into it, so
    // each is sent with its own words, the same.
    const auto team = static_cast<std::int32_t>(turn.team);
    send_manager(delivery, TurnEnds{.team = team});
    send_manager(delivery, WormTurnOver{.team = team});
    send_manager(delivery, RetreatEnds{.team = team});
    turn.retreat_expired = 0;
    turn.retreat_active = 0;
    turn.retreat_time_ms = 0;
    turn.team = 0;
    turn.worm = 0;
    turn.worm_turn_ended = 0;
    turn.crate_shower_left = 0;
    turn.timer_target = 0;
    reset_focus(delivery, ALL_FOCUS_REASONS);
    if (match.settings.round_ends_with_turn) {
        match.data.random.game_state = GameState::OVER;
    }

    match.data.frame.turn_team = 0;
}

void SequentialTurnPolicy::advance_turn(Manager& manager, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    // The turn's time has run out.
    const std::uint32_t team = turn.team;
    if (team != 0 && turn.turn_time_left_ms == 0 && turn.worm_turn_ended == 0 && turn.retreat_active == 0 &&
        turn.retreat_time_ms == 0 && turn.timer_frozen == 0 && worm_record(match, team, turn.worm).turn_running == 0) {
        time_up(manager, delivery);
        return;
    }

    if (run_turn(manager, delivery)) {
        return;
    }

    poll_replay_keys(delivery);

    if (turn.drop_falling != 0 && match.data.frame.physics_countdown == 0) {
        turn.drop_falling = 0;
    }

    if (turn.team != 0 && turn.setup_queue_index < settings.setup_queue_count) {
        match.unported.note("the scheme's setup queue");
    }

    if (match.data.frame.physics_countdown != 0 && !(turn.team == 0 && immediate_turn_end(match))) {
        return;
    }

    if (turn.team != 0) {
        if (round_over(manager, match)) {
            end_turn(manager, delivery);
            return;
        }

        if (turn.worm_turn_ended == 0 && turn.retreat_active == 0 && turn.retreat_time_ms == 0 &&
            damage_to_show(manager, match)) {
            const WormRecord& worm = worm_record(match, turn.team, turn.worm);
            if (worm.turn_running == 0) {
                const WormState state = worm.control_state;
                const bool keeps_control = keeps_weapon_control(state);
                if (!settings.rules().controlled_worm_keeps_turn() || !keeps_control) {
                    send_manager(delivery, WormDone{.team = static_cast<std::int32_t>(turn.team)});
                    turn.worm_turn_ended = 1;
                    return;
                }
            }
        }

        if (turn.worm_turn_ended == 0) {
            return;
        }
    }

    if (turn.retreat_time_ms != 0) {
        return;
    }

    finish_turn_frame(manager, delivery);
}

bool SequentialTurnPolicy::window_settled(const MatchState& /*match*/) const { return true; }

bool SequentialTurnPolicy::may_choose_worm(const MatchState& match, std::uint32_t /*team*/) const {
    return match.data.frame.worm_select != 0;
}

void SequentialTurnPolicy::set_worm_choice(MatchState& match, std::uint32_t /*team*/, bool allowed) const {
    match.data.frame.worm_select = allowed ? 1 : 0;
}

void SequentialTurnPolicy::clear_worm_choice_on_key(MatchState& match, std::uint32_t /*team*/) const {
    match.data.frame.worm_select = 0;
}

bool SequentialTurnPolicy::blocks_action(MatchState& /*match*/, std::uint32_t /*team*/, MessageId /*id*/) const {
    return false;
}

bool SequentialTurnPolicy::blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                std::uint32_t /*team*/) const {
    return turn.retreat_active != 0 && match.settings.rules().retreat_blocks_weapon_select();
}

void SequentialTurnPolicy::weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    const auto used = decode<WeaponUsed>(message);
    const Weapon weapon = used.weapon;
    if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
        match.unported.note("message WEAPON_USED with a weapon past the table");
        return;
    }

    const WeaponDef& definition = weapon_def(match.setup, weapon);

    if (definition.ends_turn != 0 && used.burst_shots <= 1 && (used.shots <= 1 || settings.shots_keep_turn)) {
        start_immediate_shot(match, used.team, used.worm);
    }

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

    if (definition.ends_turn != 0 && !immediate_turn_end(match)) {
        turn.fired = 1;
    }

    if (definition.aim_style == AimStyle::IN_PLACE && in_place_type(definition) == InPlaceType::SELECT_WORM) {
        match.data.frame.worm_select = 1;
    }
}

void SequentialTurnPolicy::weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    const Weapon weapon = decode<WeaponPutAway>(message).weapon;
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

void SequentialTurnPolicy::end_turn_message(Manager& manager, const Message& /*message*/,
                                            MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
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
}

bool SequentialTurnPolicy::surrender_has_turn(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                              std::int32_t team) const {
    return team == static_cast<std::int32_t>(turn.team);
}

void SequentialTurnPolicy::finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t /*team*/) const {
    MatchState& match = delivery.context();
    end_turn(manager, delivery);
    manager.turn.turn_end_phase = 1;
    hold_physics(match, 12);
}

void SequentialTurnPolicy::next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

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
        const ObjectId worm =
            find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team), static_cast<std::int32_t>(turn.worm));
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
}

bool SequentialTurnPolicy::shot_available(const MatchState& /*match*/, std::uint32_t /*team*/, ids::Weapon /*weapon*/,
                                          bool /*repeat_shot*/) const {
    return true;
}

bool SequentialTurnPolicy::take_reserved_ammo(MatchState& /*match*/, std::uint32_t /*team*/) const { return false; }

bool SequentialTurnPolicy::rope_rethrow_starts_new_shot(const MatchState& /*match*/) const { return true; }

std::uint32_t& SequentialTurnPolicy::retreat_time_ms(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                     std::uint32_t /*team*/) const {
    return turn.retreat_time_ms;
}

bool SequentialTurnPolicy::retreat_runs(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                        std::uint32_t /*team*/) const {
    return turn.retreat_active != 0;
}

void SequentialTurnPolicy::crate_shower_started(MatchState& /*match*/, std::uint32_t /*team*/) const {}

void SequentialTurnPolicy::resolve_damage_source(const MatchState& /*match*/, const ManagerTurnBlock& /*turn*/,
                                                 std::int32_t& /*shooter_team*/, std::int32_t& /*shooter_worm*/,
                                                 bool& environmental) const {
    environmental = false;
}

void SequentialTurnPolicy::record_shot_damage(MatchState& /*match*/, const ManagerTurnBlock& /*turn*/,
                                              std::uint32_t /*shooter_team*/, std::uint32_t /*shooter_worm*/,
                                              std::uint32_t /*damage*/, bool /*kill*/, bool /*environmental*/) const {}

void SequentialTurnPolicy::finish_shot_stats(MatchState& /*match*/) const {}

bool SequentialTurnPolicy::self_kill_shot_ended(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                                std::uint32_t /*team*/) const {
    return turn.shot_ended_turn != 0;
}

bool SequentialTurnPolicy::say_queued_reaction(Manager& manager, MatchDelivery& delivery) const {
    const std::uint32_t team = manager.turn.last_team;
    if (team == 0) {
        return false;
    }

    return say_queued_reaction_worm(delivery, team, manager.turn.last_worm);
}

void SequentialTurnPolicy::clear_damage_source(MatchState& /*match*/) const {}

bool SequentialTurnPolicy::opens_strike_scope(const MatchState& /*match*/) const { return false; }

std::uint32_t SequentialTurnPolicy::mine_shot_worm(const MatchState& /*match*/, const MineBlock& /*mine*/) const {
    return 0;
}

void SequentialTurnPolicy::begin_attack_binding(MatchState& /*match*/, TurnPolicy::AttackBindingState& state,
                                                std::uint32_t /*worm*/, bool /*environmental*/,
                                                std::int32_t /*source_team*/, bool /*preserve*/) const {
    state = {};
}

void SequentialTurnPolicy::end_attack_binding(MatchState& /*match*/,
                                              const TurnPolicy::AttackBindingState& /*state*/) const {}

void SequentialTurnPolicy::begin_attack_scope(MatchState& /*match*/, TurnPolicy::AttackScopeState& state,
                                              std::int32_t /*team*/) const {
    state = {};
}

void SequentialTurnPolicy::end_attack_scope(MatchState& /*match*/, TurnPolicy::AttackScopeState& /*state*/) const {}

}  // namespace wh::sim
