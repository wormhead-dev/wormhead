// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own work at the end of each frame, after everything below it
// has run: the clocks, the turn and retreat timers, the turn's end and the
// next turn.
#include <manager/manager_update.hh>

#include <manager/crate_drop.hh>
#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <manager/rising_water.hh>
#include <manager/standings.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <match/round_gate.hh>
#include <match/send.hh>
#include <match/simultaneous_turns.hh>
#include <teams/team_records.hh>
#include <turn/shot_policy.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_flow_policy.hh>
#include <turn/turn_policy.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/health_drop.hh>
#include <wh/sim/messages/hold_camera.hh>
#include <wh/sim/messages/poisoned.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/turn_time_extended.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;
// Sudden death's nuclear test: the water's rise and the flash last eight seconds.
constexpr std::int32_t NUCLEAR_SECONDS = 8;
constexpr std::int32_t WARNING_MS = 5000;      // the last seconds tick
constexpr std::uint32_t URGENCY_STEP = 1638;   // the timer box's pulse, 0.025 a frame
constexpr std::int32_t TIMER_EASE_STEP = 3276; // the timer box's slide, 0.05 a frame

// The turn timer, the turn clock and the round's time. When the round's time
// runs out, a random team count (a match draw) gives the turns until sudden
// death.
void run_turn_clocks(ManagerTurnBlock& turn, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const TeamTurnPolicy& policy = turn_policy(match).teams();
    if (!policy.timer_runs(match, turn)) {
        return;
    }

    policy.count_turn_time(turn, delivery);
    match.data.frame.turn_time_ms += FRAME_MS;
    const auto delay = static_cast<std::int32_t>(turn.round_time_left_ms);
    if (delay == 0 || turn.cursors.placing_worms != 0) {
        return;
    }

    const std::int32_t remaining = wrapping_sub(delay, FRAME_MS);
    turn.round_time_left_ms = static_cast<std::uint32_t>(remaining);

    if (remaining > 0) {
        return;
    }

    turn.round_time_left_ms = 0;

    if (!match.settings.no_team_draw_after_delay) {
        const auto draw = static_cast<std::uint8_t>(draw_match_random(match));

        if (match.data.teams.team_count == 0) {
            match.unported.note("a division WA.exe faults on (sudden death without teams)");
            return;
        }

        turn.sudden_death_turns = draw % match.data.teams.team_count + 1;
    }
}

// The HUD's figure for the shown team rises toward
// its target by a tenth of the gap, rounded up; it never falls.
void update_animated_value(ManagerTurnBlock& turn, MatchState& match) {
    if (turn.last_team == 0) {
        return;
    }

    const std::int32_t target = match.data.teams.teams[turn.last_team - 1].hud_figure;
    turn.animated_value_target = target;

    if (turn.animated_value < target) {
        turn.animated_value += wrapping_add(wrapping_sub(target, turn.animated_value), 9) / 10;
    }
}

// The timer box: the shown time catches up a tenth of the way (rounded up)
// or drops at once; in the last five seconds the box pulses faster, the
// team says its hurry line once and then each second ticks.
void update_timer_box(ManagerTurnBlock& turn, MatchDelivery& delivery) {
    const std::int32_t time_left = turn.turn_time_left_ms;
    const auto smoothed = static_cast<std::int32_t>(turn.smoothed_turn_time_ms);
    if (time_left != smoothed) {
        const std::int32_t gap = wrapping_sub(time_left, smoothed);
        turn.smoothed_turn_time_ms =
            static_cast<std::uint32_t>(gap >= 0 ? wrapping_add(smoothed, wrapping_add(gap, 9) / 10) : time_left);
    }

    if (time_left < WARNING_MS && turn.team != 0) {
        const std::int32_t second = time_left / 1000;

        if (turn.timer_warning_played == 0) {
            queue_team_line(delivery, turn.team, ids::SpeechCategory::HURRY);
        } else if (static_cast<std::uint32_t>(second) != turn.last_timer_second) {
            queue_countdown_tick(delivery, wrapping_add(time_left, 999) / 1000);
        }

        turn.timer_warning_played = 1;
        // 50 - the tenths left, rounded up, in 16.16, over 500: a quicker pulse.
        const auto tenths = static_cast<std::uint32_t>(wrapping_sub(50, wrapping_add(time_left, 999) / 100));
        turn.timer_urgency += static_cast<std::uint32_t>(
            wrapping_add(static_cast<std::int32_t>(tenths << 16) / 500, static_cast<std::int32_t>(URGENCY_STEP)));
        turn.last_timer_second = static_cast<std::uint32_t>(second);
    } else {
        turn.timer_urgency += URGENCY_STEP;
    }

    const auto target = static_cast<std::int32_t>(turn.timer_target);
    const auto shown = static_cast<std::int32_t>(turn.timer_shown);
    if (math::wrapping_abs(wrapping_sub(target, shown)) < TIMER_EASE_STEP) {
        turn.timer_shown = static_cast<std::uint32_t>(target);
    } else {
        turn.timer_shown =
            static_cast<std::uint32_t>(wrapping_add(shown, shown >= target ? -TIMER_EASE_STEP : TIMER_EASE_STEP));
    }
}

}  // namespace

// The team's utilities take effect: Damage x2 and the Crate Spy set a bit in the team's
// flags, Double Time gives more turn time, and the Crate Shower. Stacking
// utilities count down instead of being used up.
void use_team_utilities(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    if (turn.cursors.placing_worms != 0 && settings.rules().placing_holds_utilities()) {
        return;
    }

    const AllianceInventory& inventory = inventory_of(match, team);
    WeaponCounts& counts = weapon_counts(match, team);
    const bool placing_rule = match.data.teams.worm_awaiting_spawn != 0 &&
                              Rules{match.setup.weapon_rules_version}.placing_uses_delayed_utilities();
    const auto usable = [&](std::size_t weapon) { return inventory.flags[weapon] == 0 || placing_rule; };
    const auto use_one = [&](std::size_t weapon) {
        if (counts[weapon] > 0) {
            --counts[weapon];
        }
    };

    for (const auto weapon : {static_cast<std::size_t>(Weapon::DAMAGEX2), static_cast<std::size_t>(Weapon::CRATESPY)}) {
        if (!usable(weapon) || counts[weapon] == 0) {
            continue;
        }

        std::uint32_t& flags = team_record(match, team).flags;
        const std::uint32_t bit = 1u << (match.setup.weapons[weapon].parameter & 31);
        if (settings.utilities_stack && (flags & bit) != 0) {
            continue;
        }

        flags |= bit;

        if (settings.utilities_stack) {
            use_one(weapon);
        } else {
            counts[weapon] = 0;
        }
    }

    constexpr auto MORE_TIME = static_cast<std::size_t>(Weapon::DOUBLE_TIME);

    if (usable(MORE_TIME) && counts[MORE_TIME] != 0) {
        const std::int32_t amount = counts[MORE_TIME];

        if (!settings.utilities_stack) {
            counts[MORE_TIME] = 0;
        }

        const TeamTurnPolicy& policy = turn_policy(match).teams();
        std::int32_t& time_left_ms = policy.turn_time_left_ms(match, turn, team);
        std::uint32_t& time_doublings = policy.turn_time_doublings(match, turn, team);
        const std::int32_t limit = settings.utility_turn_limit;
        const auto doublings = static_cast<std::int32_t>(time_doublings);
        if (limit == 0 || doublings < limit) {
            std::int32_t adjusted = amount;

            if (settings.rules().double_time_up_to_limit()) {
                if (limit != 0 && (amount < 0 || amount > limit - doublings)) {
                    adjusted = limit - doublings;
                }
            } else {
                adjusted = 1;
            }

            ++time_doublings;
            const std::uint32_t count = time_doublings;

            std::uint32_t& retreat_time_ms = policy.retreat_time_ms(match, turn, team);
            if (adjusted >= 0) {
                if (settings.rules().double_time_lengthens_retreat()) {
                    retreat_time_ms += static_cast<std::uint32_t>(adjusted) * retreat_time_ms / count;
                }

                if (!settings.rules().double_time_spares_long_turns() ||
                    static_cast<std::int32_t>(turn.smoothed_turn_time_ms) < 32768000) {
                    time_left_ms = wrapping_add(
                        time_left_ms, math::wrapping_mul(adjusted, time_left_ms) / static_cast<std::int32_t>(count));
                }
            } else {
                if (static_cast<std::int32_t>(retreat_time_ms) > 0) {
                    retreat_time_ms = 0x7FFFFFFF;
                }

                time_left_ms = 0x7FFFFFFF;
            }

            if (settings.rules().turn_time_extension_reported()) {
                send_registered(delivery, 0, RegistryKind::MANAGER,
                                TurnTimeExtended{.team = static_cast<std::int32_t>(team),
                                                 .amount = adjusted,
                                                 .doublings = static_cast<std::int32_t>(count)});
            }

            time_doublings += static_cast<std::uint32_t>(adjusted - 1);

            if (settings.utilities_stack && amount >= adjusted) {
                counts[MORE_TIME] = amount - adjusted;
            }
        }
    }

    constexpr auto CRATE_SHOWER = static_cast<std::size_t>(Weapon::CRATE_SHOWER);

    if (usable(CRATE_SHOWER) && counts[CRATE_SHOWER] != 0) {
        if (!settings.utilities_stack) {
            counts[CRATE_SHOWER] = 0;
        }

        // In a round each team has a shower of its own.
        if (rounds_gated(match)) {
            RoundShower& shower = match.round_gate.showers.at(team - 1);
            if (shower.started) {
                return;
            }

            shower = {.started = true, .left = settings.crate_limit};
        } else {
            if (turn.crate_shower_started != 0) {
                return;
            }

            turn.crate_shower_timer_ms = 0;
            turn.crate_shower_left = settings.crate_limit;
            turn.crate_shower_started = 1;
            turn_policy(match).flow().crate_shower_started(match, team);
        }

        if (settings.utilities_stack) {
            use_one(CRATE_SHOWER);
        }
    }
}

// On a drawn match, this machine's keys for the instant replay. While
// it plays, Space ends its slow motion (the engine's pacing goes back to
// one frame a frame, and its sounds are let go); else R wishes for it once
// the turn has its snapshot.
void poll_replay_keys(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!match.setup.has_display) {
        return;
    }

    TurnSync& sync = match.transient.sync;
    if (sync.replaying != 0) {
        if (sync.replay_slowdown_over == 0 && match.local_input.skip_key) {
            sync.replay_slowdown_over = 1;
            delivery.emit(LocalRequestTaken{.request = LocalRequest::SKIP_KEY});
        }

        return;
    }

    if (sync.snapshot_taken != 0 && match.transient.replay_wanted == 0 && match.local_input.manager_replay_key) {
        match.transient.replay_wanted = 1;
        delivery.emit(LocalRequestTaken{.request = LocalRequest::MANAGER_REPLAY_KEY});
    }
}

namespace {

// The next team's turn starts.
void start_next_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    turn.turn_end_phase = 0;
    // The game log's lines are statistics.
    const std::int32_t next = next_turn_team(manager, match);
    start_turn(manager, delivery, next);

    if (turn.sudden_death != 0) {
        turn.water_rise_pending = 1;
    }

    turn.poison_pending = 1;
    turn.drop_pending = 1;
}

// An online round has opened: its turn starts, and the teams that take no
// part in it end theirs.
void open_next_round(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!pass_round_gate(manager, match)) {
        return;
    }

    start_next_turn(manager, delivery);
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if ((match.round_gate.teams & (1U << (team - 1U))) == 0) {
            end_simultaneous_team(manager, delivery, team);
        }
    }
}

// The turn's end has been played out; what comes before the next turn.
bool before_next_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    const bool immediate = immediate_turn_end(match);
    if (immediate) {
        finish_turn_stats(manager, match);
    } else {
        if (say_queued_reaction(manager, delivery)) {
            return true;
        }

        if (react_to_turn(manager, delivery)) {
            hold_physics(match, 100);
            return true;
        }
    }

    turn_policy(match).shots().clear_damage_source(match);
    turn.last_team = 0;
    turn.last_worm = 0;
    match.data.frame.movement_speed = 1;

    if (static_cast<std::int32_t>(turn.turn_end_phase) <= 1) {
        send_children(delivery, TurnOver{}, PAYLOAD_SIZE);  // WA.exe's 1032 bytes
    }

    if (settings.rules().turn_end_steps_phase()) {
        ++turn.turn_end_phase;
    }

    if (turn.poison_pending != 0 &&
        (!settings.rules().poison_waits_for_sudden_death() || turn.sudden_death_turns == 0)) {
        send_manager(delivery, Poison{});
        turn.poison_pending = 0;
        if (!immediate) {
            return true;
        }
        // The next worm must not treat poison from between turns as a hit
        // during its own turn.
        if (damage_to_show(manager, match)) {
            show_damage(manager, delivery);
        }
    }

    // The scheme's rise and sudden death's are one when both are due.
    const bool scheduled_rise = raise_scheduled_water(manager, delivery);
    if (turn.water_rise_pending != 0 &&
        (!settings.rules().water_rise_needs_amount() || settings.water_rise_per_turn != 0)) {
        send_registered(delivery, 0, RegistryKind::MANAGER,
                        WaterRise{.pixels = settings.water_rise_per_turn, .seconds = 1});
        turn.water_rise_pending = 0;

        if (settings.sudden_death_health_drop > 0 && !settings.sudden_death_ends_round) {
            send_children(delivery, HealthDrop{.toll = settings.sudden_death_health_drop});
            match.data.teams.turn_kills = 0;
            match.data.teams.teams[0].previous_alliance_group = 0;
        }

        return true;
    }

    if (scheduled_rise) {
        return true;
    }

    const auto sudden_death_turns = static_cast<std::int32_t>(turn.sudden_death_turns);
    if (sudden_death_turns != 0 && !worm_awaits_placement(match)) {
        turn.sudden_death_turns = static_cast<std::uint32_t>(sudden_death_turns - 1);

        if (sudden_death_turns - 1 <= 0) {
            // Sudden death: its sound and its line, then message SUDDEN_DEATH.
            queue_screen_sound(delivery, ids::EffectSample::SUDDEN_DEATH);
            say_random_line(delivery, MATCH_LINE, SUDDEN_DEATH_LIST);
            send_children(delivery, SuddenDeath{});

            if (settings.sudden_death_ends_round) {
                // The camera holds no longer and looks at the water's middle,
                // the water rises for eight seconds, the screen flashes, the
                // nuclear test's sound plays (step sound 7 on the screen,
                // priority 8), and every worm is poisoned by the scheme's health
                // drop.
                send_registered(delivery, 0, RegistryKind::MANAGER, HoldCamera{});
                set_focus(match, half_of_pixels(match.setup.map_width), Fixed::from_int(match.data.frame.water_level));
                send_registered(delivery, 0, RegistryKind::MANAGER,
                                WaterRise{.pixels = settings.water_rise_per_turn, .seconds = NUCLEAR_SECONDS});
                send_registered(delivery, 0, RegistryKind::MANAGER, Flash{.seconds = NUCLEAR_SECONDS});
                queue_screen_sound(delivery, ids::EffectSample::INDIAN_ANTHEM);

                if (settings.sudden_death_health_drop > 0) {
                    send_registered(delivery, 0, RegistryKind::MANAGER,
                                    Poisoned{.amount = settings.sudden_death_health_drop,
                                             .bit = settings.rules().nuclear_poison_bit_4() ? 4 : 2,
                                             .source_team = 0});
                }
            } else if (settings.sudden_death_health_drop < 0) {
                send_children(delivery, HealthDrop{.toll = settings.sudden_death_health_drop});
                match.data.teams.turn_kills = 0;
                match.data.teams.teams[0].previous_alliance_group = 0;
            }

            // By the rules sudden death clears the scheme's worm select
            // itself.
            if (settings.rules().sudden_death_clears_worm_select() && settings.worm_select_until_sudden_death &&
                settings.worm_select != WormSelect::IN_ORDER) {
                match.settings.worm_select = WormSelect::IN_ORDER;
            }

            turn.sudden_death_turns = 0;
            turn.sudden_death = 1;

            if (!settings.sudden_death_ends_round) {
                turn.water_rise_pending = 1;
            }

            turn.poison_pending = 1;
            turn.round_time_left_ms = 0;
            // The music changes to sudden death's own.
            delivery.emit(MusicTrackLooped{.track = settings.sudden_death_ends_round ? 12 : 13});
            match.transient.sudden_death_begun = 1;
            hold_physics(match, 50);
            return true;
        }
    }

    if (turn.drop_pending != 0 && !worm_awaits_placement(match)) {
        // With no next team (0) nothing drops and the turn ends as it would
        // after a failed drop.
        const std::int32_t next = peek_next_turn_team(manager, match);
        bool dropped = false;
        bool attempted = false;

        if (settings.drops_after_shot == 0) {
            dropped = drop_crate(delivery, next, true);
            attempted = true;
        } else if (!settings.periodic_weapon_drops) {
            // Only the first of several is announced, and only when the
            // scheme's SettingsBlock::emulation_bucket is 4.
            bool announce = settings.emulation_bucket == 4;

            for (std::int32_t left = settings.drops_after_shot; left > 0; --left) {
                dropped = drop_crate(delivery, next, announce) || dropped;
                announce = false;
            }

            attempted = true;
        }

        if (attempted && dropped) {
            turn.drop_pending = 0;
            turn.drop_falling = 1;
            // From logic version 29, older than any drop point found here.
            match.data.frame.gravity_percent = 100;
            return true;
        }
    }

    // WA.exe waits here for the line queue; every line said since the
    // turn's update looked at it has returned (0x5605xx). IMMEDIATE starts
    // the next turn without waiting for an earlier turn's status line to fade.
    assert(immediate_turn_end(match) || no_lines_queued(match));

    if (!worm_awaits_placement(match)) {
        if (turn.event_queue_index < settings.event_queue_count) {
            match.unported.note("the scheme's event queue");
        }

        if (turn.setup_queue_call_pending != 0) {
            turn.setup_queue_call_pending = 0;

            if (turn.setup_queue_index < settings.setup_queue_count) {
                match.unported.note("the scheme's setup queue");
            }
        }
    }

    if (turn.match_start_pending != 0 && !worm_awaits_placement(match)) {
        if (settings.win_condition == WinCondition::PLAYERS_SURVIVE) {
            say_random_line(delivery, MATCH_LINE, MATCH_START_LIST);
        }

        queue_screen_sound(delivery, ids::EffectSample::START_ROUND);
        turn.match_start_pending = 0;
        hold_physics(match, 50);
    }

    // An online round's recordings all begin here, with the turn's own start.
    if (rounds_gated(match)) {
        wait_for_round(manager, match);
        return true;
    }

    start_next_turn(manager, delivery);
    return true;
}

}  // namespace

void finish_turn_frame(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    request_replay(manager, match);

    if (surrender_lost_alliances(manager, delivery) != 0) {
        return;
    }

    if (surrender_unprotected_alliances(manager, delivery) != 0) {
        return;
    }

    const bool immediate_handoff = immediate_turn_end(match) && turn.team == 0 && !round_over(manager, match);
    const bool panel_shown = manager.frame.panel_shown == Fixed::ONE_RAW;

    if (damage_to_show(manager, match)) {
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown || immediate_handoff) {
            show_damage(manager, delivery);
            match.data.teams.teams[0].previous_alliance_group = 0;
            match.data.teams.turn_kills = 0;
        }

        if (!immediate_handoff) {
            return;
        }
    }

    if (standings_need_reorder(match)) {
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown || immediate_handoff) {
            standings_begin_reorder(match);
        }

        if (!immediate_handoff) {
            return;
        }
    }

    if (dead_worm_standing(manager, match)) {
        match.data.random.event_this_turn = 0;

        if (turn.team == 0) {
            match.data.frame.movement_speed = 1;
            match.data.frame.gravity_percent = 100;
        }

        match.transient.sync.snapshot_taken = 0;
        match.data.teams.teams[0].previous_alliance_group = 0;
        match.data.teams.turn_kills = 0;
        manager.frame.panel_target = Fixed::ONE_RAW;
        blow_up_dead_worm(manager, delivery);
        return;
    }

    if (!immediate_turn_end(match) && !no_lines_queued(match)) {
        return;
    }

    if (standings_need_drop(match)) {
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown || immediate_handoff) {
            standings_begin_drop(match);
        }

        if (!immediate_handoff) {
            return;
        }
    }

    if (turn.round_over == 0 && round_over(manager, match)) {
        // WA.exe ends a running turn first; during a turn the round was not
        // over when the update asked above, and nothing since has changed it.
        assert(turn.team == 0);

        // A live explosion can still change the result, even though Immediate
        // does not wait for physics when handing control to another team. What
        // never comes to rest doesn't keep an online round open for ever.
        if (immediate_turn_end(match) && !round_overdue(match) &&
            (match.data.frame.physics_countdown != 0 || match.transient.lose_control_timer > 0)) {
            return;
        }

        if (say_queued_reaction(manager, delivery)) {
            return;
        }

        if (surrender_absent_teams(manager, delivery) != 0) {
            hold_physics(match, 50);
            return;
        }

        if (turn.standing_cursor != 0) {
            send_registered(delivery, 0, RegistryKind::MANAGER, RoundOver{});

            if (settings.win_condition != WinCondition::LAST_ALLIANCE || !announce_standing_team(manager, delivery)) {
                turn.round_over = 1;  // the damage line of the game log follows
            }

            return;
        }

        turn.standing_cursor = 1;
        turn.turn_end_phase = 0;
        turn.worm_turn_ended = 0;

        if (settings.win_condition == WinCondition::LAST_ALLIANCE && standing_alliances(match) < 1) {
            // A draw: the turn's speaker finds it boring, and its line.
            if (turn.speech_team != 0) {
                queue_team_line(delivery, turn.speech_team, ids::SpeechCategory::BORING);
            }

            say_random_line(delivery, MATCH_LINE, DRAW_LIST);
            hold_physics(match, 150);
        }

        return;
    }

    if (turn.round_over != 0) {
        return;
    }

    if (turn.turn_end_phase == 0) {
        if (turn.worm_turn_ended != 0) {
            const auto worm_team = static_cast<std::int32_t>(turn.team);
            turn.worm_turn_ended = 0;
            send_manager(delivery, WormFree{.team = worm_team});

            if (match.transient.sync.snapshot_taken != 0) {
                match.transient.sync.snapshot_taken = 0;
            }
        }

        return;
    }

    if (!turn_policy(match).flow().window_settled(match)) {
        return;
    }

    if (match.round_gate.phase == RoundGatePhase::WAITING) {
        return;
    }

    if (match.round_gate.phase == RoundGatePhase::OPENING) {
        open_next_round(manager, delivery);
        return;
    }

    before_next_turn(manager, delivery);
}

void update_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    match.data.frame.match_time_ms += FRAME_MS;
    run_turn_clocks(turn, delivery);
    update_animated_value(turn, match);
    update_timer_box(turn, delivery);
    run_round_time(manager, delivery);
    turn_policy(match).flow().advance_turn(manager, delivery);
}

}  // namespace wh::sim
