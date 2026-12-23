// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own work at the end of each frame, after everything below it
// has run: the clocks, the turn and retreat timers, the turn's end and the
// next turn.
#include <manager/manager_update.hh>

#include <manager/crate_drop.hh>
#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <manager/standings.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <match/simultaneous_turns.hh>
#include <objects/drop_point.hh>
#include <teams/team_records.hh>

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

// The manager's messages to itself and to the teams.

// The turn's timer runs while a team has its turn, its worm
// has not ended it and no retreat runs; with the scheme's
// timer_waits_for_worm set, it also waits while the worm's turn is running.
bool turn_timer_runs(const ManagerTurnBlock& turn, MatchState& match) {
    if (simultaneous_turn(match)) {
        return turn.timer_frozen == 0 && match.simultaneous_turns.value().ending == 0;
    }

    if (turn.worm_turn_ended != 0 || turn.retreat_active != 0 || turn.retreat_time_ms != 0) {
        return false;
    }

    if (turn.team == 0 || turn.timer_frozen != 0) {
        return false;
    }

    return !match.settings.timer_waits_for_worm || worm_record(match, turn.team, turn.worm).turn_running == 0;
}

// The turn timer, the turn clock and the round's time. When the round's time
// runs out, a random team count (a match draw) gives the turns until sudden
// death.
void run_turn_clocks(ManagerTurnBlock& turn, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!turn_timer_runs(turn, match)) {
        return;
    }

    if (turn.turn_time_left_ms != 0) {
        // The turn's frame counts are statistics. The time running out ticks
        // its last tick.
        turn.turn_time_left_ms = wrapping_sub(turn.turn_time_left_ms, FRAME_MS);

        if (turn.turn_time_left_ms <= 0) {
            turn.turn_time_left_ms = 0;
            queue_countdown_tick(delivery, 0);
        }
    }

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

// The utilities the team's alliance
// holds take effect: Damage x2 and the Crate Spy set a bit in the team's
// flags, Double Time gives more turn time, and the Crate Shower. Stacking
// utilities count down instead of being used up.
void use_utilities(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    if (turn.cursors.placing_worms != 0 && settings.rules().placing_holds_utilities()) {
        return;
    }

    AllianceInventory& inventory = match.data.teams.inventories[static_cast<std::size_t>(alliance_of(match, team))];
    const bool placing_rule = match.data.teams.worm_awaiting_spawn != 0 &&
                              Rules{match.setup.weapon_rules_version}.placing_uses_delayed_utilities();
    const auto usable = [&](std::size_t weapon) { return inventory.flags[weapon] == 0 || placing_rule; };
    const auto use_one = [&](std::size_t weapon) {
        if (inventory.counts[weapon] > 0) {
            --inventory.counts[weapon];
        }
    };

    for (const auto weapon : {static_cast<std::size_t>(Weapon::DAMAGEX2), static_cast<std::size_t>(Weapon::CRATESPY)}) {
        if (!usable(weapon) || inventory.counts[weapon] == 0) {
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
            inventory.counts[weapon] = 0;
        }
    }

    constexpr auto MORE_TIME = static_cast<std::size_t>(Weapon::DOUBLE_TIME);

    if (usable(MORE_TIME) && inventory.counts[MORE_TIME] != 0) {
        const std::int32_t amount = inventory.counts[MORE_TIME];

        if (!settings.utilities_stack) {
            inventory.counts[MORE_TIME] = 0;
        }

        const std::int32_t limit = settings.utility_turn_limit;
        const auto doublings = static_cast<std::int32_t>(turn.turn_time_doublings);
        if (limit == 0 || doublings < limit) {
            std::int32_t adjusted = amount;

            if (settings.rules().double_time_up_to_limit()) {
                if (limit != 0 && (amount < 0 || amount > limit - doublings)) {
                    adjusted = limit - doublings;
                }
            } else {
                adjusted = 1;
            }

            ++turn.turn_time_doublings;
            const std::uint32_t count = turn.turn_time_doublings;

            std::uint32_t& retreat_time_ms = simultaneous_turn(match)
                                                 ? match.simultaneous_turns.value().teams[team - 1].retreat_time_ms
                                                 : turn.retreat_time_ms;
            if (adjusted >= 0) {
                if (settings.rules().double_time_lengthens_retreat()) {
                    retreat_time_ms += static_cast<std::uint32_t>(adjusted) * retreat_time_ms / count;
                }

                if (!settings.rules().double_time_spares_long_turns() ||
                    static_cast<std::int32_t>(turn.smoothed_turn_time_ms) < 32768000) {
                    turn.turn_time_left_ms =
                        wrapping_add(turn.turn_time_left_ms, math::wrapping_mul(adjusted, turn.turn_time_left_ms) /
                                                                 static_cast<std::int32_t>(count));
                }
            } else {
                if (static_cast<std::int32_t>(retreat_time_ms) > 0) {
                    retreat_time_ms = 0x7FFFFFFF;
                }

                turn.turn_time_left_ms = 0x7FFFFFFF;
            }

            if (settings.rules().turn_time_extension_reported()) {
                send_registered(delivery, 0, RegistryKind::MANAGER,
                                TurnTimeExtended{.team = static_cast<std::int32_t>(team),
                                                 .amount = adjusted,
                                                 .doublings = static_cast<std::int32_t>(count)});
            }

            turn.turn_time_doublings += static_cast<std::uint32_t>(adjusted - 1);

            if (settings.utilities_stack && amount >= adjusted) {
                inventory.counts[MORE_TIME] = amount - adjusted;
            }
        }
    }

    constexpr auto CRATE_SHOWER = static_cast<std::size_t>(Weapon::CRATE_SHOWER);

    if (usable(CRATE_SHOWER) && inventory.counts[CRATE_SHOWER] != 0) {
        if (!settings.utilities_stack) {
            inventory.counts[CRATE_SHOWER] = 0;
        }

        if (turn.crate_shower_started == 0) {
            turn.crate_shower_timer_ms = 0;
            turn.crate_shower_left = settings.crate_limit;
            turn.crate_shower_started = 1;
            if (simultaneous_turn(match)) {
                match.simultaneous_turns.value().crate_shower_team = static_cast<std::uint8_t>(team);
            }

            if (settings.utilities_stack) {
                use_one(CRATE_SHOWER);
            }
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
        use_utilities(manager, delivery, turn.team);
        const std::uint32_t flags = team_record(match, turn.team).flags;
        if ((flags & 0x10) != 0) {
            frame.movement_speed = 2;
        }

        if ((flags & 1) != 0) {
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

        if (!busy) {
            hold_physics(match, 12);
            end_turn(manager, delivery);
            turn.turn_end_phase = 1;
            return true;
        }
    }

    return false;
}

// The turn's end has been played out; what comes before the next turn.
bool before_next_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    if (say_queued_reaction(manager, delivery)) {
        return true;
    }

    if (react_to_turn(manager, delivery)) {
        hold_physics(match, 100);
        return true;
    }

    clear_simultaneous_source(match);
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
        return true;
    }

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
    // turn's update looked at it has returned (0x5605xx).
    assert(no_lines_queued(match));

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

    turn.turn_end_phase = 0;
    // The game log's lines are statistics.
    const std::int32_t next = next_turn_team(manager, match);
    start_turn(manager, delivery, next);

    if (turn.sudden_death != 0) {
        turn.water_rise_pending = 1;
    }

    turn.poison_pending = 1;
    turn.drop_pending = 1;
    return true;
}

// Shows a worm's lost health at once and consumes its pending damage, so a
// paused worm is not held for damage that never shows.
void show_worm_damage(MatchDelivery& delivery, std::uint32_t team, std::uint32_t active);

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

        if (!busy) {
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

// The turn's time has run out for every team in the window.
void time_up_simultaneous(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    if (!settings.retreat_on_timeout) {
        queue_team_line(delivery, nearest_other_team_or(match, turn.team, turn.active_worm_x, turn.active_worm_y),
                        ids::SpeechCategory::BORING);
    }

    state.ending = 1;
    turn.timer_target = 0;
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    std::array<std::uint32_t, SIMULTANEOUS_TEAM_SLOTS> ended{};
    std::size_t ended_count = 0;

    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (!simultaneous_plays(match, team)) {
            continue;
        }

        SimultaneousTeamTurn& team_turn = state.teams[team - 1];
        if (team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        const std::uint32_t active = team_record(match, team).active_worm;
        if (active < 1 || active > 8) {
            ended[ended_count++] = team;
            continue;
        }

        // WORMHEAD logic is past timeout_ends_dead_worms_turn's cut-off.
        const WormRecord& worm = worm_record(match, team, active);
        const WormState worm_state = worm.control_state;
        if (worm_state == WormState::DEAD || worm.health <= 0) {
            ended[ended_count++] = team;
            continue;
        }

        if (!settings.retreat_on_timeout || team_turn.worm_turn_ended != 0) {
            ended[ended_count++] = team;
            continue;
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

    if (state.ending == 0 && state.expired == 0 && turn.turn_time_left_ms == 0 && turn.timer_frozen == 0) {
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

        use_utilities(manager, delivery, team);
        flags |= team_record(match, team).flags;
    }

    if ((flags & 0x10) != 0) {
        frame.movement_speed = 2;
    }

    if ((flags & 1) != 0) {
        frame.gravity_percent = 50;
    } else {
        frame.gravity_percent = 100;
    }

    if (turn.crate_shower_left != 0) {
        const std::uint32_t owner = state.crate_shower_team != 0 ? state.crate_shower_team : turn.team;
        if (simultaneous_plays(match, owner) && state.teams[owner - 1].worm_turn_ended == 0) {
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
        if (worm.pending_damage != 0) {
            show_worm_damage(delivery, team, active);
        }

        if (worm.health <= 0) {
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

void update_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;
    match.data.frame.match_time_ms += FRAME_MS;
    run_turn_clocks(turn, delivery);
    update_animated_value(turn, match);
    update_timer_box(turn, delivery);

    if (simultaneous_turn(match)) {
        update_simultaneous_turn(manager, delivery);
        return;
    }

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

    if (match.data.frame.physics_countdown != 0) {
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

    request_replay(manager, match);

    if (surrender_lost_alliances(manager, delivery) != 0) {
        return;
    }

    if (surrender_unprotected_alliances(manager, delivery) != 0) {
        return;
    }

    if (damage_to_show(manager, match)) {
        const bool panel_shown = manager.frame.panel_shown == Fixed::ONE_RAW;
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown) {
            show_damage(manager, delivery);
            match.data.teams.teams[0].previous_alliance_group = 0;
            match.data.teams.turn_kills = 0;
        }

        return;
    }

    if (standings_need_reorder(match)) {
        const bool panel_shown = manager.frame.panel_shown == Fixed::ONE_RAW;
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown) {
            standings_begin_reorder(match);
        }

        return;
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

    if (!no_lines_queued(match)) {
        return;
    }

    if (standings_need_drop(match)) {
        const bool panel_shown = manager.frame.panel_shown == Fixed::ONE_RAW;
        manager.frame.panel_target = Fixed::ONE_RAW;

        if (panel_shown) {
            standings_begin_drop(match);
        }

        return;
    }

    if (turn.round_over == 0 && round_over(manager, match)) {
        // WA.exe ends a running turn first; during a turn the round was not
        // over when the update asked above, and nothing since has changed it.
        assert(turn.team == 0);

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

    if (simultaneous_active(match) && !simultaneous_settled(match)) {
        return;
    }

    before_next_turn(manager, delivery);
}

}  // namespace wh::sim
