// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's turn messages (the worm's frame's cases): its turn starts, ends and
// hands its weapon back; it is hurt, poisoned, cured; the round's winners
// celebrate.
#include <manager/lines.hh>
#include <match/camera.hh>
#include <match/handles.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <world/entities.hh>
#include <world/physics.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/crate_collected.hh>
#include <wh/sim/messages/health_drop.hh>
#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/poisoned.hh>
#include <wh/sim/messages/worm_message.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <variant>

namespace wh::sim {

namespace {

// Message CLOSE_WEAPON_CHOICE's body: aiming stops, and the worm is inactive.
void stop_aiming(Worm& worm, MatchDelivery& delivery) {
    if (state_of(worm) == WormState::AIMING) {
        set_state(worm, WormState::IDLE, delivery);
    }

    worm.block.active = 0;
}

// Message CAPTURE_POSITION_LOCK (the game's sibling): an armed position lock takes hold here.
void capture_position_lock(Worm& worm) {
    WormBlock& block = worm.block;
    if (block.position_lock_state != PositionLock::ARMED) {
        return;
    }

    block.position_lock_state = PositionLock::HOLDING;
    block.position_lock_x = worm.entity.block.x.raw();
    block.position_lock_y = worm.entity.block.y.raw();
}

// Message TURN_STARTS: the worm's turn starts.
void turn_starts(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const math::Fixed x = worm.entity.block.x;
    const math::Fixed y = worm.entity.block.y;

    if (state_of(worm) == WormState::IDLE_BLOCKED) {
        set_state(worm, WormState::IDLE, delivery);
    }

    set_focus(match, x, y);
    touch_handle(match, block.handle_slot);
    block.turn_counted = 0;
    block.shots = 0;
    block.shot_limit = 0;
    block.active = 1;
    block.has_turn = 1;
    set_active_worm(match, block.team, block.slot);
    say_reaction(delivery, 1, team_line_kind(block.speech_bank), block.name_text, TURN_START_LIST);

    if (block.weapon != 0) {
        post_weapon_status(worm, delivery);
    }

    block.idle_ticks = 0;
    // The aim display and the name tag show whole.
    show_all(worm.shown, math::Fixed::ONE_RAW);
    block.turn_start_ms = match.data.frame.turn_time_ms;
    const Rules rules = match.settings.rules();
    if (rules.turn_start_sets_target()) {
        if (!rules.turn_start_keeps_target()) {
            // The cursor's target starts at the map's middle.
            block.target_x = half_of_pixels(match.setup.map_width).raw();
            block.target_y = half_of_pixels(match.setup.map_height).raw();
            block.target_direction = -1;
            block.target_handle = 1;
        } else {
            block.target_direction = 0;
        }
    }
}

// Message WORM_DONE: the worm's turn is over; a worm still holding on to a rope
// or a jet pack lets go.
void turn_over(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    worm.block.turn_ending = 1;

    if (match.setup.control_rules != 0) {
        if (!match.settings.rules().dead_worm_lets_go()) {
            return;
        }

        if (record_of(match, worm).health > 0) {
            return;
        }
    }

    if (!keeps_weapon_control(state_of(worm))) {
        return;
    }

    if (match.settings.rules().released_resting_worm_stands() && !physically_active(worm.entity.block)) {
        set_state(worm, WormState::IDLE, delivery);
    } else {
        set_state(worm, WormState::FALLING, delivery);
    }
}

// Message TURN_ENDS: the worm's turn ends: its weapon goes away, it is no longer
// the team's worm in play, and the turn's seconds are counted.
void turn_ends(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;

    if (keeps_weapon_out(state_of(worm))) {
        set_state(worm, WormState::IDLE, delivery);
    }

    if (block.shots == 0 && block.repeat_count == 0) {
        drop_weapon(worm, delivery);
    } else {
        weapon_put_away(worm, delivery);
    }

    block.shots = -1;
    block.shot_limit = -1;
    stop_aiming(worm, delivery);
    capture_position_lock(worm);
    // The name tag grows back, the aim display fades.
    tag_toward(worm.shown, math::Fixed::ONE_RAW);
    aim_toward(worm.shown, 0);
    block.turn_ending = 0;
    block.has_turn = 0;
    set_active_worm(match, block.team, 0);

    if (keeps_weapon_control(state_of(worm))) {
        bool exhausted = false;
        bool decided = false;
        bool skip = false;

        if (match.settings.rules().dead_worm_lets_go() && record_of(match, worm).health <= 0) {
            exhausted = true;
            decided = true;
        }

        if (!decided && match.setup.control_rules >= 4) {
            skip = true;
        }

        if (!skip) {
            if (!physically_active(worm.entity.block)) {
                set_state(worm, WormState::IDLE, delivery);
            } else if (exhausted || match.setup.control_rules == 0) {
                set_state(worm, WormState::FLYING, delivery);
            }
        }
    }

    // The camera looks at whatever it is wanted for.
    reset_focus(delivery, ALL_FOCUS_REASONS);

    if (match.setup.control_rules == 0) {
        block.rope_used = 0;
    }

    block.rope_flying = 0;
    const std::uint32_t now = match.data.frame.turn_time_ms;
    block.turn_end_ms = now;
    const auto played = static_cast<std::int32_t>(now - block.turn_start_ms);
    WormRecord& record = record_of(match, worm);
    record.turn_seconds = math::wrapping_add(record.turn_seconds, math::wrapping_add(played, 999) / 1000);
}

// Message CELEBRATE: the round is over and the worm's team stands.
void celebrate(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const math::Fixed x = worm.entity.block.x;
    const math::Fixed y = worm.entity.block.y;
    worm.block.lost_control = 1;
    worm.block.celebrating = 1;
    const WormState state = state_of(worm);
    if (state == WormState::AWAITING_SPAWN) {
        return;
    }

    const std::uint8_t control = match.setup.control_rules;
    const bool keeps = (control >= 5 && state == WormState::NINJA_ROPE) || (control >= 9 && state == WormState::BUNGEE);
    if (!keeps) {
        set_state(worm, WormState::IDLE, delivery);
    }

    set_focus(match, x, y);
}

// Message POISON: poison takes its toll at the turn's end, never below 1
// health.
void take_poison(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (state_of(worm) == WormState::SWIMMING || block.poison == 0) {
        return;
    }

    const std::int32_t health = record_of(match, worm).health;
    const std::int32_t base = math::wrapping_add(
        math::wrapping_sub(static_cast<std::int32_t>(block.poison_applied), static_cast<std::int32_t>(block.poison)),
        health);

    if (match.settings.rules().poison_taken_once()) {
        block.poison_applied = block.poison;
    }

    const std::int32_t floor = base < 1 ? 1 : base;
    if (health > floor) {
        spend_health(worm, health - floor, false, 1, delivery);
    }
}

// Message HEALTH_DROP: sudden death's toll: the health in the payload, never
// below 1; a negative toll takes the worm down to 1.
void lose_health_to_floor(Worm& worm, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const std::int32_t health = record_of(match, worm).health;
    const std::int32_t toll = decode<HealthDrop>(message).toll;
    if (toll >= 0) {
        std::int32_t floor = math::wrapping_sub(health, toll);
        floor = std::max(floor, 1);

        if (health <= floor) {
            return;
        }

        spend_health(worm, health - floor, false, 1, delivery);
    } else {
        spend_health(worm, health - 1, false, 1, delivery);
    }
}

// Message SHOW_DAMAGE: the turn's damage figure shows.
void show_damage(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.damage_taken == 0) {
        return;
    }

    WormRecord& record = record_of(match, worm);
    const std::int32_t damage = block.damage_taken;
    block.health_target = math::Fixed::from_int(record.health).raw();
    write_decimal(damage, std::span(block.health_text).subspan(9));
    block.health_popup_progress = 0;
    block.health_popup_active = 1;
    block.damage_taken = 0;
    record.pending_damage = 0;
    touch_handle(match, block.handle_slot);
}

// Message POISONED: poison hits the worm, once per poison bit, unless the
// scheme's phasing spares its team.
void poisoned(Worm& worm, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const auto poison = decode<Poisoned>(message);
    const auto bit = static_cast<std::uint32_t>(match.settings.rules().poison_by_poisoner() ? poison.bit : 1);
    if ((bit & block.poisoned_by) != 0 || state_of(worm) == WormState::SWIMMING) {
        delivery.forward(message);
        return;
    }

    const std::int32_t source = poison.source_team;
    if (source != 0) {
        // The original compares the records' alliance slots, which hold the
        // previous teams' alliances.
        const auto& records = match.data.teams.teams;

        if (source < 1 || source > 6) {
            match.unported.note("message POISONED from a team past the roster");
            return;
        }

        const bool allied = records[static_cast<std::size_t>(source - 1)].previous_alliance_group ==
                            records[block.team - 1].previous_alliance_group;
        const Phasing phasing = allied ? match.settings.friendly_phasing : match.settings.enemy_phasing;
        if (phasing >= Phasing::DAMAGE) {
            delivery.forward(message);
            return;
        }
    }

    block.poison =
        static_cast<std::uint32_t>(math::wrapping_add(static_cast<std::int32_t>(block.poison), poison.amount));
    block.poisoned_by |= bit;
    send_manager(delivery, HealthLost{.team = static_cast<std::int32_t>(block.team),
                                      .worm = static_cast<std::int32_t>(block.slot),
                                      .amount = poison.amount,
                                      .counts = 0});
    say_reaction(delivery, -22, MATCH_LINE, block.name_text, POISONED_LIST);
}

// Message TURN_STARTED: a turn starts. The worm forgets the last turn's poisoner and
// facing, and an aim the scheme snaps after a shot snaps to the nearest
// quarter.
void begin_turn(WormBlock& block) {
    const bool snap = block.aim_snap != 0;
    block.burst_strikes = 0;
    block.batted = 0;
    block.poisoned_by = 0;
    block.facing_right = 0;

    if (snap) {
        block.aim_snap = 0;
        const std::int32_t angle = block.aim_angle;
        block.aim_angle = angle < 0x4000 ? 0x8000 : angle >= 0xC000 ? 0x8000 : angle >= 0x8000 ? 0x10000 : 0;
    }

    block.poison_applied = 0;
}

// Whether team `team` (1..6) is in the alliance of the worm's team.
bool allied(const MatchState& match, std::int32_t team, std::uint32_t worm_team) {
    return team >= 1 && team <= 6 &&
           match.settings.roster[static_cast<std::size_t>(team - 1)].alliance ==
               match.settings.roster[worm_team - 1].alliance;
}

// Message CRATE_COLLECTED (the game's kind 2): a health crate cures the poison of the
// scheme's choice of worms: its taker, its team or its alliance (the switch
// on the scope + 1, whose first entry cures nobody).
void cured(Worm& worm, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const auto crate = decode<CrateCollected>(message);
    if (crate.kind != CrateKind::HEALTH) {
        delivery.forward(message);
        return;
    }

    bool matched = false;

    switch (match.settings.cure_scope) {
    case CureScope::TAKER:
        matched =
            crate.worm == static_cast<std::int32_t>(block.slot) && crate.team == static_cast<std::int32_t>(block.team);
        break;
    case CureScope::TEAM:
        matched = crate.team == static_cast<std::int32_t>(block.team);
        break;
    case CureScope::ALLIANCE:
        matched = allied(match, crate.team, block.team);
        break;
    default:
        break;
    }

    if (!matched) {
        delivery.forward(message);
        return;
    }

    if (block.poison != 0) {
        const Rules rules = match.settings.rules();
        const WormState state = state_of(worm);
        if (rules.cure_plays_animation() &&
            (!rules.cure_animation_only_when_idle() || state == WormState::IDLE || state == WormState::IDLE_BLOCKED)) {
            reset_animation(worm.animation);
            queue_animation(worm.animation, 0x80012D, match);
        }
    }

    block.poison = 0;
    block.poisoned_by = 0;
    block.poison_applied = 0;
}

}  // namespace

void destroy_worm(Worm& worm, MatchDelivery& delivery) {
    stop_worm_sounds(delivery);
    MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    release_handle(match, block.handle_slot);
    record_of(match, worm).turn_running = 0;

    if (block.drowning_counted != 0) {
        --match.transient.drowning_worms;
    }

    if (match.settings.rules().team_worm_bags()) {
        // The first of its slots in the team's bags goes.
        const ObjectId owner = delivery.objects().at(delivery.self()).owner;
        Team* const team = std::get_if<Team>(&delivery.objects().at(owner).kind);
        if (team != nullptr) {
            TeamBlock& bags = team->block;
            const auto slot = static_cast<std::int32_t>(block.slot);
            bool pending = true;
            std::int32_t kept = 0;
            for (std::int32_t index = 0; index < bags.worm_bag_count; ++index) {
                const std::int32_t entry = bags.worm_bag[static_cast<std::size_t>(index)];
                if (pending && entry == slot) {
                    pending = false;
                } else {
                    bags.worm_bag[static_cast<std::size_t>(kept++)] = entry;
                }
            }

            bags.worm_bag_count = kept;
            kept = 0;

            for (std::int32_t index = 0; index < bags.used_worm_bag_count; ++index) {
                const std::int32_t entry = bags.used_worm_bag[static_cast<std::size_t>(index)];
                if (pending && entry == slot) {
                    pending = false;
                } else {
                    bags.used_worm_bag[static_cast<std::size_t>(kept++)] = entry;
                }
            }

            bags.used_worm_bag_count = kept;

            if (bags.worm_bag_count == 0) {
                for (std::int32_t index = 0; index < bags.used_worm_bag_count; ++index) {
                    bags.worm_bag[static_cast<std::size_t>(index)] =
                        bags.used_worm_bag[static_cast<std::size_t>(index)];
                }

                bags.worm_bag_count = bags.used_worm_bag_count;
                bags.used_worm_bag_count = 0;
            }
        }
    }

    if (match.tracked) {
        // The tracked pairs that name the worm forget it. WA.exe keeps worm
        // pointers there, which the stream writes as these keys; from emulation
        // bucket 35 and logic version 59 all 50 pairs are looked at, before that
        // the first 20.
        const auto key = static_cast<std::uint16_t>(16 * block.team + block.slot);
        const std::size_t looked_at =
            match.settings.emulation_bucket >= 35 && match.settings.rules().all_tracked_pairs() ? TRACKED_PAIR_COUNT
                                                                                                : 20;
        for (std::size_t index = 0; index < looked_at; ++index) {
            TrackedPair& pair = (*match.tracked)[index];
            if (pair.first_worm == key) {
                pair.first_worm = 0;
            }

            if (pair.second_worm == key) {
                pair.second_worm = 0;
            }
        }
    }

    destroy_entity(delivery, delivery.self());
}

bool receive_turn_message(Worm& worm, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;

    switch (message.id) {
    case MessageId::CRATE_COLLECTED:
        cured(worm, message, delivery);
        return true;
    case MessageId::CELEBRATE:
        celebrate(worm, delivery);
        return true;
    case MessageId::ARM_POSITION_LOCK:
        if (block.position_lock_state != PositionLock::ARMED) {
            block.position_lock_progress = 0;
            block.position_lock_state = PositionLock::ARMED;
        }

        return true;
    case MessageId::CAPTURE_POSITION_LOCK:
        capture_position_lock(worm);
        return true;
    case MessageId::SWIM:
        set_state(worm, WormState::SWIMMING, delivery);
        return true;
    case MessageId::LEAVE_WATER:
        if (state_of(worm) == WormState::SWIMMING) {
            set_state(worm, WormState::IDLE, delivery);
        } else {
            delivery.forward(message);
        }

        return true;
    case MessageId::SURRENDER:
        if (record_of(match, worm).turn_running != 0 || state_of(worm) == WormState::AIMING) {
            set_state(worm, WormState::IDLE, delivery);
        } else {
            delivery.forward(message);
        }

        return true;
    case MessageId::TURN_STARTS:
        turn_starts(worm, delivery);
        return true;
    case MessageId::WORM_DONE:
        turn_over(worm, delivery);
        return true;
    case MessageId::WORM_FREE:
        // The camera turns to it unless it holds the Bridge Kit.
        if (weapon_kind(block.weapon) != Weapon::BRIDGEKIT) {
            set_focus(match, worm.entity.block.x, worm.entity.block.y);
        }

        touch_handle(match, block.handle_slot);
        block.turn_ending = 0;
        return true;
    case MessageId::TURN_ENDS:
        turn_ends(worm, delivery);
        return true;
    case MessageId::TURN_STARTED:
        begin_turn(block);
        return true;
    case MessageId::WORM_TURN_OVER:
        if (match.settings.rules().turn_over_clears_poisoners()) {
            block.poisoned_by = 0;
        }

        delivery.forward(message);
        return true;
    case MessageId::HEALTH_DROP:
        lose_health_to_floor(worm, message, delivery);
        return true;
    case MessageId::RETREAT_STARTS:
        block.charge_suspended = 1;
        return true;
    case MessageId::RETREAT_ENDS:
        block.charge_suspended = 0;
        return true;
    case MessageId::POISON:
        take_poison(worm, delivery);
        return true;
    case MessageId::COLLAPSE:
        block.landing_kind = LandingKind::FALLEN;
        return true;
    case MessageId::COLLAPSE_DEAD:
        block.landing_kind = LandingKind::DEAD;
        return true;
    case MessageId::LOSE_ALL_HEALTH:
        spend_health(worm, record_of(match, worm).health, true, 1, delivery);
        return true;
    case MessageId::SHOW_DAMAGE:
        show_damage(worm, delivery);
        return true;
    case MessageId::ACTIVATE:
        block.active = 1;
        return true;
    case MessageId::CLOSE_WEAPON_CHOICE:
        stop_aiming(worm, delivery);
        return true;
    case MessageId::KEY_PRESSED:
        if (const auto key = decode<KeyPressed>(message);
            key.team == static_cast<std::int32_t>(block.team) && key.worm == static_cast<std::int32_t>(block.slot)) {
            block.pickup_scan_pending = 1;
        } else {
            delivery.forward(message);
        }

        return true;
    case MessageId::POISONED:
        poisoned(worm, message, delivery);
        return true;
    case MessageId::FOCUS_WORMS:
        touch_handle(match, block.handle_slot);
        return true;
    case MessageId::SCALES_OF_JUSTICE:
        block.health_target = math::Fixed::from_int(record_of(match, worm).health).raw();
        return true;
    case MessageId::ROUND_END_BEGINS:
        if (block.placement_owed != 0) {
            std::int32_t& count = match.data.teams.inventories[static_cast<std::size_t>(alliance_of(match, block.team))]
                                      .counts[static_cast<std::size_t>(Weapon::TELEPORT)];
            if (count > 0) {
                --count;
            }

            block.placement_owed = 0;
        }

        return true;
    case MessageId::TIMEOUT:
        drop_weapon(worm, delivery);
        return true;
    default:
        return false;
    }
}

}  // namespace wh::sim
