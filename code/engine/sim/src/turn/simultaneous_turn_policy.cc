// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn policy: the shared turn window's frame update,
// manager message handling, shot accounting and damage attribution.
#include <turn/simultaneous_turn_policy.hh>

#include <manager/crate_drop.hh>
#include <manager/lines.hh>
#include <manager/manager_internal.hh>
#include <manager/manager_sound.hh>
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <match/simultaneous_turns.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <weapons/traits.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/state/mine.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace wh::sim {

namespace {

// Shows a worm's lost health at once and consumes its pending damage, so a
// paused worm is not held for damage that never shows.
void show_worm_damage(MatchDelivery& delivery, std::uint32_t team, std::uint32_t active);

void free_done_worms(Manager& manager, MatchDelivery& delivery);

// Whether each team in the window has a clock of its own (IMMEDIATE).
bool keeps_own_clocks(const MatchState& match) { return simultaneous_turn(match) && immediate_turn_end(match); }

// Whether `team`'s own clock runs in this frame, as the turn's does in a
// sequential turn: not in the hot seat delay, once the worm is done or, when
// the scheme says so, while the worm acts.
bool team_clock_runs(const MatchState& match, std::uint32_t team) {
    if (!simultaneous_clock_shown(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.timer_held != 0 || team_turn.worm_turn_ended != 0) {
        return false;
    }

    const TeamRecord& record = match.data.teams.teams[team - 1];
    return !match.settings.timer_waits_for_worm || record.active_worm < 1 || record.active_worm > record.worms.size() ||
           record.worms[record.active_worm - 1].turn_running == 0;
}

// Whether `team`'s worm has come to rest after what hurt it.
bool worm_at_rest(const MatchState& match, std::uint32_t team, std::uint32_t worm) {
    const auto* const node =
        match.objects.find(find_worm(match.objects, static_cast<std::int32_t>(team), static_cast<std::int32_t>(worm)));
    const Worm* const object = node == nullptr ? nullptr : std::get_if<Worm>(&node->kind);
    return !worm_out_of_control(match, team, worm) && (object == nullptr || !physically_active(object->entity.block));
}

// The team in the window whose own object, or whose worm, sent `message`; 0
// for none.
std::uint32_t sender_team(const MatchState& match, const Message& message) {
    const auto* const node = message.sender == NO_OBJECT ? nullptr : match.objects.find(message.sender);
    if (node == nullptr) {
        return 0;
    }

    std::uint32_t team = 0;
    if (const auto* const sender = std::get_if<Team>(&node->kind)) {
        team = static_cast<std::uint32_t>(sender->block.team);
    } else if (const auto* const worm = std::get_if<Worm>(&node->kind)) {
        team = worm->block.team;
    }

    return simultaneous_plays(match, team) ? team : 0;
}

// Ends one team's turn of a simultaneous window: its turn's own end and
// checks, with its retreat and turn-end marks kept beside WA's stream.
void run_simultaneous_team_turn(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    const auto number = static_cast<std::int32_t>(team);
    const std::uint32_t active = team_record(match, team).active_worm;
    if (active < 1 || active > 8) {
        end_simultaneous_team(manager, delivery, team);
        return;
    }

    const WormRecord& worm = worm_record(match, team, active);
    if ((worm.pending_damage != 0 || worm_out_of_control(match, team, active)) && !settings.hurt_keeps_turn) {
        hold_physics(match, 12);
        end_simultaneous_team(manager, delivery, team);
        return;
    }

    // A fatal hit ends this turn on landing, even while another team's
    // movement keeps the shared physics countdown running.
    if (rounds_gated(match) && worm.health <= 0 && worm.turn_running == 0 && worm_at_rest(match, team, active)) {
        if (worm.pending_damage != 0) {
            show_worm_damage(delivery, team, active);
        }

        hold_physics(match, 12);
        end_simultaneous_team(manager, delivery, team);
        return;
    }

    if (worm.control_state == WormState::DEAD) {
        hold_physics(match, 12);
        end_simultaneous_team(manager, delivery, team);
        return;
    }

    if (team_turn.retreat_active != 0 && worm.turn_running == 0) {
        const auto total = static_cast<std::int32_t>(team_turn.retreat_time_total_ms);
        team_turn.retreat_active = 0;
        team_turn.retreat_expired = 0;
        team_turn.retreat_time_ms = static_cast<std::uint32_t>(total <= 0 ? 1 : total);
        if (worm.pending_damage != 0) {
            show_worm_damage(delivery, team, active);
        }

        if (worm.health > 0) {
            send_manager(delivery, WormFree{.team = number});
        } else {
            send_manager(delivery, WormDone{.team = number});
            team_turn.worm_turn_ended = 1;
        }

        send_registered(delivery, number, RegistryKind::TEAM, CloseWeaponChoice{});
        send_registered(delivery, number, RegistryKind::TEAM, RetreatStarts{.team = number});
        return;
    }

    if (team_turn.retreat_time_ms != 0) {
        team_turn.retreat_time_ms -= FRAME_MS;

        if (static_cast<std::int32_t>(team_turn.retreat_time_ms) <= 0) {
            send_manager(delivery, WormDone{.team = number});
            team_turn.retreat_expired = 1;
            team_turn.retreat_time_ms = 0;
            team_turn.worm_turn_ended = 1;
        }

        return;
    }

    if (team_turn.retreat_expired != 0) {
        const ObjectId team_object = find_team(delivery.objects(), number);
        if (team_object == NO_OBJECT) {
            match.unported.note("a retreat's end without the team's object");
            return;
        }

        bool busy = false;
        delivery.call(team_object, [&](auto& object, MatchDelivery&) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Team>) {
                busy = object.block.busy != 0;
            }
        });

        if (!busy || immediate_turn_end(match)) {
            hold_physics(match, 12);
            end_simultaneous_team(manager, delivery, team);
        }
    }
}

// Shows a worm's lost health at once and consumes its pending damage, so a
// paused worm is not held for damage that never shows.
void show_worm_damage(MatchDelivery& delivery, std::uint32_t team, std::uint32_t active) {
    MatchState& match = delivery.context();
    const ObjectId worm =
        find_worm(delivery.objects(), static_cast<std::int32_t>(team), static_cast<std::int32_t>(active));
    delivery.send(worm, Message{.id = MessageId::SHOW_DAMAGE, .sender = delivery.self()});
    worm_record(match, team, active).pending_damage = 0;
}

// `team`'s time has run out with its worm free: the worm gets the scheme's
// retreat. Returns false when the turn ends at once instead: the scheme gives
// no retreat, or the worm is dead or done.
bool start_timeout_retreat(MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    const auto number = static_cast<std::int32_t>(team);
    const std::uint32_t active = team_record(match, team).active_worm;
    if (active < 1 || active > 8) {
        return false;
    }

    // WORMHEAD logic is past timeout_ends_dead_worms_turn's cut-off.
    const WormRecord& worm = worm_record(match, team, active);
    const WormState worm_state = worm.control_state;
    if (worm_state == WormState::DEAD || worm.health <= 0) {
        return false;
    }

    if (!settings.retreat_on_timeout || team_turn.worm_turn_ended != 0) {
        return false;
    }

    team_turn.retreat_active = 1;
    const bool keeps_control = keeps_weapon_control(worm_state);
    const std::uint8_t seconds =
        keeps_control || worm_state == WormState::KNOCKED ? settings.min_retreat_seconds : settings.retreat_seconds;
    team_turn.retreat_time_total_ms = 1000u * seconds;
    // WORMHEAD logic is past timeout_told's cut-off.
    send_registered(delivery, number, RegistryKind::TEAM, Timeout{});
    const Payload none = encode(Timeout{});
    send_registered(delivery, static_cast<std::int32_t>(16 * team + active), RegistryKind::WORM,
                    message(delivery, MessageId::TIMEOUT, none, 0));
    return true;
}

// The other teams find `team`'s wasted turn boring, when the scheme gives no
// retreat at the turn's end.
void say_boring(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    const ManagerTurnBlock& turn = manager.turn;
    if (!match.settings.retreat_on_timeout) {
        queue_team_line(delivery, nearest_other_team_or(match, team, turn.active_worm_x, turn.active_worm_y),
                        ids::SpeechCategory::BORING);
    }
}

// IMMEDIATE's teams each run out of time by themselves. As in a turn of its
// own, a team's time is up only once its worm is free again: a shot being
// charged, or the shots left in a burst, come first.
void end_overdue_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (!simultaneous_time_over(match, team) || !simultaneous_clock_shown(match, team)) {
            continue;
        }

        const std::uint32_t active = team_record(match, team).active_worm;
        if (active >= 1 && active <= 8) {
            const WormRecord& worm = worm_record(match, team, active);
            const bool between_shots =
                match.simultaneous_turns.value().teams[team - 1].worm_turn_ended != 0 && worm.health > 0;
            if (worm.turn_running != 0 || between_shots) {
                continue;
            }
        }

        say_boring(manager, delivery, team);
        if (!start_timeout_retreat(delivery, team)) {
            hold_physics(match, 12);
            end_simultaneous_team(manager, delivery, team);
        }
    }
}

// The turn's time has run out for every team in the window.
void time_up_simultaneous(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    say_boring(manager, delivery, turn.team);
    state.ending = 1;
    turn.timer_target = 0;
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    std::array<std::uint32_t, SIMULTANEOUS_TEAM_SLOTS> ended{};
    std::size_t ended_count = 0;

    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (simultaneous_clock_shown(match, team) && !start_timeout_retreat(delivery, team)) {
            ended[ended_count++] = team;
        }
    }

    for (std::size_t index = 0; index < ended_count; ++index) {
        hold_physics(match, 12);
        end_simultaneous_team(manager, delivery, ended[index]);
    }
}

// Each frame of a simultaneous window: every team in play runs its own turn
// beside the holder's, its clock and physics settle, and the window ends when
// no team is playing or the round is over.
void update_simultaneous_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);

    if (immediate_turn_end(match)) {
        end_overdue_turns(manager, delivery);
        if (!simultaneous_turn(match)) {
            return;
        }

        show_team_clocks(match, turn);
    } else if (state.ending == 0 && state.expired == 0 && turn.turn_time_left_ms == 0 && turn.timer_frozen == 0) {
        state.expired = 1;
    }

    if (state.ending == 0 && state.expired != 0) {
        bool running = false;
        for (std::uint32_t team = 1; team <= teams && !running; ++team) {
            if (!simultaneous_plays(match, team)) {
                continue;
            }

            const std::uint32_t active = team_record(match, team).active_worm;
            running = active >= 1 && active <= 8 && worm_record(match, team, active).turn_running != 0;
        }

        if (!running) {
            time_up_simultaneous(manager, delivery);
            return;
        }
    }

    const auto holder_playing = [&] { return simultaneous_plays(match, turn.team); };

    if (holder_playing()) {
        TurnSync& sync = match.transient.sync;
        if (sync.replaying == 0 && sync.snapshot_taken == 0 && sync.ready == 0 && turn.worm >= 1 && turn.worm <= 8 &&
            worm_out_of_control(match, turn.team, turn.worm)) {
            sync.ready = 1;
        }
    }

    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (simultaneous_plays(match, team)) {
            delivery.emit(CratesShownUpdated{.team = static_cast<std::int32_t>(team)});
        }
    }

    FrameBlock& frame = match.data.frame;
    std::uint32_t flags = 0;
    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (!simultaneous_plays(match, team)) {
            continue;
        }

        use_team_utilities(manager, delivery, team);
        // A round's teams each keep their own effects (teams/team_effects.hh).
        flags |= rounds_gated(match) ? 0U : team_record(match, team).flags;
    }

    if ((flags & DOUBLE_DAMAGE_FLAG) != 0) {
        frame.movement_speed = 2;
    }

    if ((flags & LOW_GRAVITY_FLAG) != 0) {
        frame.gravity_percent = 50;
    } else {
        frame.gravity_percent = 100;
    }

    if (rounds_gated(match)) {
        for (std::uint32_t team = 1; team <= teams; ++team) {
            RoundShower& shower = match.round_gate.showers[team - 1];
            if (shower.left != 0 && simultaneous_plays(match, team) && state.teams[team - 1].worm_turn_ended == 0) {
                const HandlingScope<MatchState> of_team(match, object_of_team(match, static_cast<std::int32_t>(team)));
                shower_crate(delivery, shower.timer_ms, shower.left);
            }
        }
    } else if (turn.crate_shower_left != 0) {
        const std::uint32_t owner = state.crate_shower_team != 0 ? state.crate_shower_team : turn.team;
        if (simultaneous_plays(match, owner) && state.teams[owner - 1].worm_turn_ended == 0) {
            const HandlingScope<MatchState> of_team(match, object_of_team(match, static_cast<std::int32_t>(owner)));
            shower_crate(manager, delivery);
        }
    }

    match.world.water.gravity = math::wrapping_mul(frame.gravity_percent, settings.gravity) / 100;
    const std::uint8_t playing = state.playing;
    for (std::uint32_t team = 1; team <= teams; ++team) {
        if ((playing & static_cast<std::uint8_t>(1U << (team - 1U))) == 0) {
            continue;
        }

        run_simultaneous_team_turn(manager, delivery, team);
    }

    if (!simultaneous_turn(match)) {
        return;
    }

    poll_replay_keys(delivery);
    if (turn.drop_falling != 0 && frame.physics_countdown == 0) {
        turn.drop_falling = 0;
    }

    if (frame.physics_countdown != 0) {
        // IMMEDIATE's turns don't wait for each other's blasts: a worm goes on
        // with its burst as soon as its own shot is over.
        if (immediate_turn_end(match)) {
            free_done_worms(manager, delivery);
        }

        return;
    }

    if (round_over(manager, match)) {
        end_turn(manager, delivery);
        return;
    }

    bool told = false;
    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (!simultaneous_plays(match, team)) {
            continue;
        }

        SimultaneousTeamTurn& team_turn = state.teams[team - 1];
        const std::uint32_t active = team_record(match, team).active_worm;
        if (team_turn.worm_turn_ended != 0 || team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0) {
            continue;
        }

        const WormRecord& worm = worm_record(match, team, active);
        if (worm.pending_damage == 0 || worm.turn_running != 0) {
            continue;
        }

        // WORMHEAD logic is past controlled_worm_keeps_turn's cut-off.
        if (keeps_weapon_control(worm.control_state)) {
            continue;
        }

        send_manager(delivery, WormDone{.team = static_cast<std::int32_t>(team)});
        team_turn.worm_turn_ended = 1;
        told = true;
        show_worm_damage(delivery, team, active);
    }

    if (told) {
        return;
    }

    free_done_worms(manager, delivery);
}

// The worms that are done with a shot but not with their turn may act again:
// the next shot of a burst. IMMEDIATE lets each go once its own shot is over.
// A worm out of health never acts again: IMMEDIATE's turn is over once it
// lies still, for its clock no longer runs to end it.
void free_done_worms(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    const bool immediate = immediate_turn_end(match);
    bool freed = false;
    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (!simultaneous_plays(match, team)) {
            continue;
        }

        SimultaneousTeamTurn& team_turn = state.teams[team - 1];
        if (team_turn.worm_turn_ended == 0 || team_turn.retreat_active != 0 || team_turn.retreat_expired != 0 ||
            team_turn.retreat_time_ms != 0) {
            continue;
        }

        const std::uint32_t active = team_record(match, team).active_worm;
        WormRecord& worm = worm_record(match, team, active);
        if (immediate && worm.turn_running != 0) {
            continue;
        }

        if (worm.pending_damage != 0) {
            show_worm_damage(delivery, team, active);
        }

        if (worm.health <= 0) {
            if (immediate && worm_at_rest(match, team, active)) {
                hold_physics(match, 12);
                end_simultaneous_team(manager, delivery, team);
            }

            continue;
        }

        send_manager(delivery, WormFree{.team = static_cast<std::int32_t>(team)});
        team_turn.worm_turn_ended = 0;
        freed = true;
    }

    if (freed && match.transient.sync.snapshot_taken != 0) {
        match.transient.sync.snapshot_taken = 0;
    }
}

}  // namespace

std::uint32_t SimultaneousTurnPolicy::state_checksum(const MatchState& match) const {
    return simultaneous_checksum(match);
}

bool SimultaneousTurnPolicy::timer_runs(MatchState& match, const ManagerTurnBlock& turn) const {
    if (!simultaneous_turn(match)) {
        return sequential_policy().timer_runs(match, turn);
    }

    if (immediate_turn_end(match)) {
        bool runs = false;
        for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
            runs = runs || team_clock_runs(match, team);
        }

        return runs;
    }

    return turn.timer_frozen == 0 && match.simultaneous_turns.value().ending == 0;
}

void SimultaneousTurnPolicy::count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    if (!keeps_own_clocks(match)) {
        sequential_policy().count_turn_time(turn, delivery);
        return;
    }

    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (team_clock_runs(match, team)) {
            std::int32_t& time_left_ms = match.simultaneous_turns.value().teams[team - 1].time_left_ms;
            time_left_ms = std::max(math::wrapping_sub(time_left_ms, FRAME_MS), std::int32_t{0});
        }
    }

    const std::int32_t shown_before = turn.turn_time_left_ms;
    show_team_clocks(match, turn);
    if (shown_before != 0 && turn.turn_time_left_ms == 0) {
        queue_countdown_tick(delivery, 0);
    }
}

void SimultaneousTurnPolicy::hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team,
                                            bool held) const {
    if (!keeps_own_clocks(match) || !simultaneous_plays(match, team)) {
        sequential_policy().hold_turn_time(match, turn, team, held);
        return;
    }

    match.simultaneous_turns.value().teams[team - 1].timer_held = held ? 1 : 0;
    show_team_clocks(match, turn);
}

std::int32_t& SimultaneousTurnPolicy::turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn,
                                                        std::uint32_t team) const {
    if (keeps_own_clocks(match) && simultaneous_plays(match, team)) {
        return match.simultaneous_turns.value().teams[team - 1].time_left_ms;
    }

    return turn.turn_time_left_ms;
}

std::uint32_t& SimultaneousTurnPolicy::turn_time_doublings(MatchState& match, ManagerTurnBlock& turn,
                                                           std::uint32_t team) const {
    if (keeps_own_clocks(match) && simultaneous_plays(match, team)) {
        return match.simultaneous_turns.value().teams[team - 1].time_doublings;
    }

    return turn.turn_time_doublings;
}

std::uint32_t SimultaneousTurnPolicy::message_team(const MatchState& match, const ManagerTurnBlock& turn,
                                                   const Message& message) const {
    const std::uint32_t team = keeps_own_clocks(match) ? sender_team(match, message) : 0;
    return team != 0 ? team : turn.last_team;
}

void SimultaneousTurnPolicy::start_turn_extension(Manager& manager, MatchDelivery& delivery) const {
    start_simultaneous_turns(manager, delivery);
}

void SimultaneousTurnPolicy::end_turn(Manager& manager, MatchDelivery& delivery) const {
    if (simultaneous_turn(delivery.context())) {
        end_simultaneous_turns(manager, delivery);
        return;
    }

    sequential_policy().end_turn(manager, delivery);
}

void SimultaneousTurnPolicy::advance_turn(Manager& manager, MatchDelivery& delivery) const {
    if (simultaneous_turn(delivery.context())) {
        update_simultaneous_turn(manager, delivery);
        return;
    }

    sequential_policy().advance_turn(manager, delivery);
}

bool SimultaneousTurnPolicy::window_settled(const MatchState& match) const { return simultaneous_settled(match); }

bool SimultaneousTurnPolicy::may_choose_worm(const MatchState& match, std::uint32_t team) const {
    return ::wh::sim::may_choose_worm(match, team);
}

void SimultaneousTurnPolicy::set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const {
    ::wh::sim::set_worm_choice(match, team, allowed);
}

void SimultaneousTurnPolicy::clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const {
    ::wh::sim::set_worm_choice(match, team, false);
}

bool SimultaneousTurnPolicy::blocks_action(MatchState& match, std::uint32_t team, MessageId id) const {
    return simultaneous_blocks_action(match, team, id);
}

bool SimultaneousTurnPolicy::blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                  std::uint32_t team) const {
    if (!simultaneous_turn(match)) {
        return sequential_policy().blocks_weapon_select(match, turn, team);
    }

    if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    return team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0;
}

void SimultaneousTurnPolicy::weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    const auto used = decode<WeaponUsed>(message);
    if (!simultaneous_turn(match)) {
        sequential_policy().weapon_used(manager, message, delivery);
        return;
    }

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

    if (!reserve_simultaneous_ammo(match, team, weapon, used.repeats_pending != 0 && used.burst_shots > 1)) {
        return;
    }

    const WeaponDef& definition = weapon_def(match.setup, weapon);
    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    const bool first_in_burst = used.burst_shots <= 1 && (used.shots <= 1 || settings.shots_keep_turn);
    if (definition.ends_turn != 0 && first_in_burst) {
        if (immediate_turn_end(match)) {
            start_immediate_shot(match, used.team, used.worm);
        } else {
            add_simultaneous_team_shot(match, team, static_cast<std::uint32_t>(used.worm));
        }
    }

    // WORMHEAD logic is past repeating_weapons_keep_retreat's cut-off:
    // only a shot without repeats sets the retreat time again.
    if (used.repeats_pending == 0) {
        const std::uint32_t active = team_record(match, team).active_worm;
        const std::optional<WormState> state =
            active >= 1 && active <= 8 ? std::optional{worm_record(match, team, active).control_state} : std::nullopt;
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

    if (definition.ends_turn != 0 && !immediate_turn_end(match)) {
        team_turn.fired = 1;
    }

    if (definition.aim_style == AimStyle::IN_PLACE && in_place_type(definition) == InPlaceType::SELECT_WORM) {
        ::wh::sim::set_worm_choice(match, team, true);
    }
}

void SimultaneousTurnPolicy::weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    const Weapon weapon = decode<WeaponPutAway>(message).weapon;
    if (!simultaneous_turn(match)) {
        sequential_policy().weapon_done(manager, message, delivery);
        return;
    }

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

            // IMMEDIATE's timer box goes away with the last team's clock.
            if (team == turn.team && !immediate_turn_end(match)) {
                turn.timer_target = 0;
            }
        }
    }

    delivery.forward(message);
}

void SimultaneousTurnPolicy::end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    if (!simultaneous_turn(match)) {
        sequential_policy().end_turn_message(manager, message, delivery);
        return;
    }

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
}

bool SimultaneousTurnPolicy::surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn,
                                                std::int32_t team) const {
    if (!simultaneous_turn(match)) {
        return sequential_policy().surrender_has_turn(match, turn, team);
    }

    return team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS) &&
           simultaneous_plays(match, static_cast<std::uint32_t>(team));
}

void SimultaneousTurnPolicy::finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const {
    if (!simultaneous_turn(delivery.context())) {
        sequential_policy().finish_surrender(manager, delivery, team);
        return;
    }

    end_simultaneous_team(manager, delivery, static_cast<std::uint32_t>(team));
    hold_physics(delivery.context(), 12);
}

void SimultaneousTurnPolicy::next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    if (!simultaneous_turn(match)) {
        sequential_policy().next_worm(manager, message, delivery);
        return;
    }

    const auto team = static_cast<std::uint32_t>(decode<NextWorm>(message).team);
    if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team) ||
        !::wh::sim::may_choose_worm(match, team) || simultaneous_time_over(match, team)) {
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
        const ObjectId active =
            find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team), static_cast<std::int32_t>(turn.worm));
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
}

bool SimultaneousTurnPolicy::shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                            bool repeat_shot) const {
    return simultaneous_shot_available(match, team, weapon, repeat_shot);
}

bool SimultaneousTurnPolicy::take_reserved_ammo(MatchState& match, std::uint32_t team) const {
    return take_simultaneous_ammo(match, team);
}

bool SimultaneousTurnPolicy::rope_rethrow_starts_new_shot(const MatchState& /*match*/) const { return false; }

std::uint32_t& SimultaneousTurnPolicy::retreat_time_ms(MatchState& match, ManagerTurnBlock& turn,
                                                       std::uint32_t team) const {
    if (simultaneous_turn(match)) {
        return match.simultaneous_turns.value().teams[team - 1].retreat_time_ms;
    }

    return sequential_policy().retreat_time_ms(match, turn, team);
}

bool SimultaneousTurnPolicy::retreat_runs(const MatchState& match, const ManagerTurnBlock& turn,
                                          std::uint32_t team) const {
    if (!simultaneous_turn(match)) {
        return sequential_policy().retreat_runs(match, turn, team);
    }

    return simultaneous_plays(match, team) && match.simultaneous_turns.value().teams[team - 1].retreat_active != 0;
}

void SimultaneousTurnPolicy::crate_shower_started(MatchState& match, std::uint32_t team) const {
    if (simultaneous_turn(match)) {
        match.simultaneous_turns.value().crate_shower_team = static_cast<std::uint8_t>(team);
    }
}

void SimultaneousTurnPolicy::resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn,
                                                   std::int32_t& shooter_team, std::int32_t& shooter_worm,
                                                   bool& environmental) const {
    if (turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        environmental = false;
        return;
    }

    const SimultaneousTurnState& state = match.simultaneous_turns.value();
    environmental = state.source_environmental != 0;
    shooter_team = state.source_team;
    shooter_worm = state.source_worm;
    if (environmental && (shooter_team == 0 || shooter_worm == 0)) {
        // An environmental blast with no source of its own still records
        // its damage as the turn's last shown shooter does.
        shooter_team = static_cast<std::int32_t>(turn.last_team);
        shooter_worm = static_cast<std::int32_t>(turn.last_worm);
    }
}

void SimultaneousTurnPolicy::record_shot_damage(MatchState& match, const ManagerTurnBlock& turn,
                                                std::uint32_t shooter_team, std::uint32_t shooter_worm,
                                                std::uint32_t damage, bool kill, bool environmental) const {
    if (environmental || turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        return;
    }

    if (!add_simultaneous_shot_damage(match, shooter_team, shooter_worm, damage, kill)) {
        SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[shooter_team - 1];
        team_turn.damage_dealt += damage;
        if (kill) {
            ++team_turn.kills;
        }
    }
}

void SimultaneousTurnPolicy::finish_shot_stats(MatchState& match) const { finish_simultaneous_shot_stats(match); }

bool SimultaneousTurnPolicy::self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn,
                                                  std::uint32_t team) const {
    if (turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        return turn.shot_ended_turn != 0;
    }

    return match.simultaneous_turns.value().teams[team - 1].shot_ended_turn != 0;
}

bool SimultaneousTurnPolicy::say_queued_reaction(Manager& manager, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    const std::uint32_t last_team = manager.turn.last_team;
    const std::uint32_t last_worm = manager.turn.last_worm;
    if (last_team >= 1 && last_team <= SIMULTANEOUS_TEAM_SLOTS && last_worm >= 1 && last_worm <= 8 &&
        say_queued_reaction_worm(delivery, last_team, last_worm)) {
        return true;
    }

    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    for (std::uint32_t team = 1; team <= teams; ++team) {
        for (std::uint32_t worm = 1; worm <= 8; ++worm) {
            if (say_queued_reaction_worm(delivery, team, worm)) {
                return true;
            }
        }
    }

    return false;
}

void SimultaneousTurnPolicy::clear_damage_source(MatchState& match) const { clear_simultaneous_source(match); }

bool SimultaneousTurnPolicy::opens_strike_scope(const MatchState& match) const {
    return match.simultaneous_turns.has_value() && match.simultaneous_turns.value().source_depth == 0;
}

std::uint32_t SimultaneousTurnPolicy::mine_shot_worm(const MatchState& match, const MineBlock& mine) const {
    if (mine.launch.worm == 0 || !match.simultaneous_turns.has_value() ||
        mine.registered_frame < match.simultaneous_turns.value().window_start_frame) {
        return 0;
    }

    return static_cast<std::uint32_t>(mine.launch.worm);
}

void SimultaneousTurnPolicy::begin_attack_binding(MatchState& match, TurnPolicy::AttackBindingState& state,
                                                  std::uint32_t worm, bool environmental, std::int32_t source_team,
                                                  bool preserve) const {
    state = {};
    if (!match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& simultaneous = match.simultaneous_turns.value();
    state.active = true;
    state.previous_worm = simultaneous.attack_worm;
    state.previous_team = simultaneous.attack_team;
    state.previous_environmental = simultaneous.attack_environmental;
    const bool attribution =
        environmental && source_team >= 1 && source_team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);
    simultaneous.attack_worm =
        (!environmental || attribution) && worm >= 1 && worm <= 8 ? static_cast<std::uint8_t>(worm) : std::uint8_t{0};
    simultaneous.attack_team =
        attribution && simultaneous.attack_worm != 0 ? static_cast<std::uint8_t>(source_team) : std::uint8_t{0};
    simultaneous.attack_environmental =
        environmental ? (preserve ? std::uint8_t{2} : std::uint8_t{1}) : std::uint8_t{0};
}

void SimultaneousTurnPolicy::end_attack_binding(MatchState& match, const TurnPolicy::AttackBindingState& state) const {
    if (!state.active) {
        return;
    }

    SimultaneousTurnState& simultaneous = match.simultaneous_turns.value();
    simultaneous.attack_worm = state.previous_worm;
    simultaneous.attack_team = state.previous_team;
    simultaneous.attack_environmental = state.previous_environmental;
}

void SimultaneousTurnPolicy::begin_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& scope,
                                                std::int32_t team) const {
    scope = {};
    if (!match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    scope.active = true;
    scope.previous_team = state.source_team;
    scope.previous_worm = state.source_worm;
    scope.previous_shot = state.source_shot;
    scope.previous_depth = state.source_depth;
    scope.previous_environmental = state.source_environmental;
    const bool valid_team = team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);

    if (state.attack_environmental != 0) {
        state.source_depth = scope.previous_depth + 1;
        state.source_shot = 0;
        state.source_environmental = 1;
        if (state.attack_team != 0) {
            state.source_team = state.attack_team;
            state.source_worm = state.attack_worm;
        } else if (state.attack_environmental == 1 && valid_team) {
            scope.selected_team = static_cast<std::uint8_t>(team);
            const std::uint8_t shooter = state.teams[static_cast<std::size_t>(scope.selected_team - 1)].shooter_worm;
            if (shooter != 0) {
                state.source_team = scope.selected_team;
                state.source_worm = shooter;
            } else {
                state.source_team = scope.previous_team;
                state.source_worm = scope.previous_worm;
            }
        } else {
            state.source_team = scope.previous_team;
            state.source_worm = scope.previous_worm;
        }
        return;
    }

    if (valid_team) {
        scope.selected_team = static_cast<std::uint8_t>(team);
        scope.selected_shot = begin_simultaneous_attack(match, scope.selected_team, state.attack_worm);
    } else {
        state.source_team = 0;
        state.source_worm = 0;
        state.source_shot = 0;
        state.source_depth = scope.previous_depth + 1;
        state.source_environmental = 0;
    }
}

void SimultaneousTurnPolicy::end_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& scope) const {
    if (!scope.active) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    if (scope.selected_shot != 0) {
        const bool advanced = finish_simultaneous_attack(match, scope.selected_team, scope.selected_shot);
        if (advanced && scope.previous_depth == 0 && scope.previous_team == scope.selected_team) {
            state.source_environmental = 0;
            return;
        }
    }

    restore_simultaneous_source(match, scope.previous_team, scope.previous_worm, scope.previous_shot,
                                scope.previous_depth, scope.previous_environmental != 0);
}

}  // namespace wh::sim
