// SPDX-License-Identifier: GPL-3.0-or-later
// A worm and explosions: the hits it takes (messages EXPLOSION and
// EXPLOSION_WARNING), the strikes of close-combat weapons (PUSH), and its death,
// which is an explosion of its own.
#include <effects/effects.hh>
#include <manager/lines.hh>
#include <manager/turn.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <match/round_gate.hh>
#include <objects/crate.hh>
#include <objects/gravestone.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/attack_scope.hh>
#include <turn/immediate_shots.hh>
#include <turn/shot_policy.hh>
#include <turn/turn_policy.hh>
#include <weapons/traits.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_sound.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>

namespace wh::sim {

namespace {

using math::Fixed;

// The weapon states KAMIKAZE and SUICIDE_BOMBER, which an explosion passes over as it does
// a worm lying fallen, going off the side or drowning.
bool ignores_explosions(WormState state) {
    return state == WormState::FALLEN || state == WormState::OFF_SIDE || state == WormState::DROWNING ||
           state == WormState::KAMIKAZE || state == WormState::SUICIDE_BOMBER;
}

// A speed past which a hit sends the worm tumbling rather than flying.
constexpr std::int32_t TUMBLING_SPEED = 0x70000;
// The speed at which a hit turns the worm to face its flight.
constexpr std::int32_t FACING_SPEED = 0x6666;
constexpr std::int32_t DEATH_EXPLOSION_STRENGTH = 30;
constexpr std::int32_t DEATH_EXPLOSION_PUSH = 100;

// It with: whether the worm, flying its planned arc, passes within
// `strength + 2` times two pixels of (x, y), by the sum of the two
// distances: along the arc's points, then where it is now. From logic
// version 153 a sum that overflows does not count.
bool arc_passes_near(MatchState& match, const EntityBase& entity, Fixed x, Fixed y, std::int32_t strength) {
    const EntityBlock& block = entity.block;
    if (block.projectile_physics == 0) {
        return false;
    }

    const auto reach = static_cast<std::int32_t>(static_cast<std::uint32_t>(math::wrapping_add(strength, 2)) << 17);
    if (reach == 0) {
        return false;
    }

    const bool overflow_misses = match.settings.rules().overflowing_distance_misses();
    const auto near = [&](std::int32_t point_x, std::int32_t point_y) {
        const std::int32_t sum = math::wrapping_add(math::wrapping_abs(math::wrapping_sub(point_x, x.raw())),
                                                    math::wrapping_abs(math::wrapping_sub(point_y, y.raw())));
        return sum < reach && (!overflow_misses || sum >= 0);
    };
    std::int32_t point_x = block.arc_a.raw();
    std::int32_t point_y = block.arc_b.raw();
    std::uint32_t heading = 0;

    for (std::int32_t step = 0; step < block.arc_steps; ++step) {
        if (near(point_x, point_y)) {
            return true;
        }

        if (static_cast<std::size_t>(step) >= entity.arc.size()) {
            match.unported.note("an entity's planned arc shorter than its step count");
            return false;
        }

        heading += static_cast<std::uint32_t>(entity.arc[static_cast<std::size_t>(step)].angle_change);
        const math::Angle angle{static_cast<std::uint16_t>(heading)};
        point_x = math::wrapping_add(point_x, math::wrapping_mul(math::sine(angle).raw(), 8));
        point_y = math::wrapping_sub(point_y, math::wrapping_mul(math::cosine(angle).raw(), 8));
    }

    return near(block.x.raw(), block.y.raw());
}

// The worm is the only worm of its
// alliance not yet gone (state DEAD). Teams of the roster are counted as the
// roster has them.
bool last_of_its_alliance(MatchState& match, const Worm& worm) {
    const Settings& settings = match.settings;
    const std::int8_t alliance = settings.roster[worm.block.team - 1].alliance;
    std::int32_t standing = 0;
    for (std::size_t team = 0; team < settings.team_count && team < settings.roster.size(); ++team) {
        if (settings.roster[team].alliance != alliance) {
            continue;
        }

        const TeamRecord& record = match.data.teams.teams[team];
        for (std::int32_t slot = 0; slot < record.worm_count && slot < static_cast<std::int32_t>(record.worms.size());
             ++slot) {
            if (record.worms[static_cast<std::size_t>(slot)].control_state != WormState::DEAD) {
                ++standing;
            }
        }
    }

    return standing == 1;
}

// The team's last worm leaves a crate of its
// alliance's weapons where it stands: those on the game's list and its
// utilities (62..70) the team could still use, from logic version 94 only
// those some other alliance has too. With any (before logic version 55 every
// such weapon counts, used up or not) the worm says so and the crate falls;
// false when there are none.
bool leave_weapons_crate(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const auto team = static_cast<std::uint32_t>(worm.block.team);
    const Rules rules = match.settings.rules();
    const std::int32_t own = alliance_of(match, team);
    // The crate holds what the whole alliance has left. It may be picked
    // up before the other alliances finish their turns.
    if (rounds_gated(match)) {
        return_alliance_stock(match, static_cast<std::size_t>(own));
    }

    CrateContents contents{};
    contents.left_by = static_cast<std::int32_t>(team);
    contents.drop_x = worm.entity.block.x;
    contents.drop_y = worm.entity.block.y;
    contents.kind = CrateKind::WEAPONS;
    std::int32_t count = 0;

    for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
        // The super weapons and the utilities, from the Jet Pack on.
        if (!super_weapon(weapon_kind(weapon), match.setup.select_worm_super != 0) &&
            weapon_kind(weapon) < Weapon::JET_PACK) {
            continue;
        }

        if (rules.surrender_crate_only_shared_weapons()) {
            bool shared = false;

            for (std::int32_t other = 0; other < match.settings.alliance_count && other < 6; ++other) {
                if (other != own &&
                    alliance_stock(match, static_cast<std::size_t>(other))[static_cast<std::size_t>(weapon)] >= 0) {
                    shared = true;
                }
            }

            if (!shared) {
                continue;
            }
        }

        const std::int32_t amount = available_ammo(match, team, weapon_kind(weapon));
        contents.weapons.at(static_cast<std::size_t>(weapon)) = amount;

        if (!rules.surrender_crate_counts_ammo() || amount != 0) {
            ++count;
        }
    }

    if (count == 0) {
        return false;
    }

    say_reaction(delivery, -20, MATCH_LINE, worm.block.name_text, WEAPONS_LEFT_LIST);
    spawn_crate(delivery, contents, CrateEntry::DROPPED);
    return true;
}

// Where the gravestone goes: a team's last worm with weapons left leaves
// them in a crate instead, while the round goes on.
void leave_remains(Worm& worm, MatchDelivery& delivery, Fixed x, Fixed y) {
    MatchState& match = delivery.context();
    if (last_of_its_alliance(match, worm)) {
        // The manager's round query: words 1 and 2 are whether a round end
        // is queued and whether the round is over.
        const auto& manager = match.objects.get<Manager>(match.objects.root());
        if (manager.turn.round_over == 0 && !round_over(manager, match) && match.settings.last_worm_leaves_weapons &&
            leave_weapons_crate(worm, delivery)) {
            return;
        }
    }

    spawn_gravestone(delivery, static_cast<std::int32_t>(worm.block.team), x, y, worm.block.facing);
}

// The length of the worm's name as strlen takes it.
std::size_t name_length(MatchState& match, const Worm& worm) {
    const auto& name = worm.block.name_text;
    const auto end = std::ranges::find(name, std::uint8_t{0});
    if (end == name.end()) {
        match.unported.note("a worm name without its terminating zero");
    }

    return static_cast<std::size_t>(end - name.begin());
}

}  // namespace

void hit_by_explosion(Worm& worm, const Message& message, MatchDelivery& delivery, Fixed entry_x, Fixed entry_y) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    const auto blast = decode<Explosion>(message);
    if (blast.team != 0) {
        // Phasing from 3 up lets the worm through the side's explosions.
        const bool allied =
            alliance_of(match, static_cast<std::uint32_t>(blast.team)) == alliance_of(match, worm.block.team);
        if ((allied ? settings.friendly_phasing : settings.enemy_phasing) >= Phasing::DAMAGE) {
            return;
        }
    }

    EntityBlock& entity = worm.entity.block;
    if (ignores_explosions(worm_state_of(entity))) {
        return;
    }

    if (message.id == MessageId::EXPLOSION_WARNING) {
        if (arc_passes_near(match, worm.entity, blast.x, blast.y, blast.strength)) {
            set_state(worm, WormState::KNOCKED, delivery);
        }

        return;
    }

    if (worm_state_of(entity) == WormState::SWIMMING) {
        // A swimming worm takes the push but not the hit; from logic version
        // 499 it keeps its sideways speed.
        const Fixed speed_x = entity.speed_x;
        receive_as_entity(worm.entity, message, delivery);
        entity.impulse_total = 0;
        entity.speed_x = settings.rules().swimmer_keeps_sideways_speed() ? speed_x : Fixed{};
        return;
    }

    if (settings.hit_refreshes_fall_damage) {
        worm.block.fall_damage = settings.fall_damage;
    }

    if (!settings.rules().explosion_spares_teleport() && worm_state_of(entity) == WormState::TELEPORTING) {
        set_state(worm, WormState::FLYING, delivery);
    }

    const Fixed before_x = entity.speed_x;
    const Fixed before_y = entity.speed_y;
    receive_as_entity(worm.entity, message, delivery);
    const bool pushed = before_x != entity.speed_x || before_y != entity.speed_y;
    std::int32_t hit = entity.impulse_total;
    entity.impulse_total = 0;

    if (arc_passes_near(match, worm.entity, blast.x, blast.y, blast.strength)) {
        set_state(worm, WormState::KNOCKED, delivery);
    }

    if (hit == 0) {
        return;
    }

    worm.block.recent_hits = math::wrapping_add(worm.block.recent_hits, hit);

    if (entity.halve_impulse != 0) {
        hit = hit / 2 + 1;
    }

    shed_particles(delivery, hit, entry_x, entry_y, blast.x, blast.y);
    spend_health(worm, hit, false, damage_multiplier(match, blast.team), delivery);

    if (entity.halve_impulse != 0) {
        return;
    }

    const std::int32_t speed_x = entity.speed_x.raw();
    const std::int32_t speed =
        math::wrapping_add(math::wrapping_abs(entity.speed_y.raw()), math::wrapping_abs(speed_x));
    set_state(worm, speed >= TUMBLING_SPEED ? WormState::TUMBLING : WormState::FLYING, delivery);
    if (pushed) {
        transfer_immediate_knockback(match, delivery.self());
    }

    if (speed_x < -FACING_SPEED) {
        worm.block.facing = -1;
    }

    if (speed_x > FACING_SPEED) {
        worm.block.facing = 1;
    }
}

void struck(Worm& worm, const Message& message, MatchDelivery& delivery, Fixed entry_x, Fixed entry_y) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    const auto push = decode<Push>(message);
    std::optional<AttackScope> attack;
    if (turn_policy(match).shots().opens_strike_scope(match)) {
        attack.emplace(match, push.team);
    }

    if (push.team != 0) {
        const bool allied =
            alliance_of(match, static_cast<std::uint32_t>(push.team)) == alliance_of(match, worm.block.team);
        if ((allied ? settings.friendly_phasing : settings.enemy_phasing) >= Phasing::DAMAGE) {
            return;
        }
    }

    EntityBlock& entity = worm.entity.block;
    WormBlock& block = worm.block;
    if (worm_state_of(entity) == WormState::SWIMMING) {
        // The ice's knock in its own slot at full volume, then as from an
        // explosion: the push without the hit; from logic version 499 it
        // keeps its sideways speed.
        restart_own_sound(delivery, entity, ids::EffectSample::FROZEN_WORM_IMPACT, Fixed::ONE_RAW);
        const Fixed speed_x = entity.speed_x;
        receive_as_entity(worm.entity, message, delivery);
        entity.speed_x = settings.rules().swimmer_keeps_sideways_speed() ? speed_x : Fixed{};
        return;
    }

    // One strike a frame.
    if (block.struck_this_frame != 0) {
        return;
    }

    block.struck_this_frame = 1;

    if (push.kind == PushKind::BASEBALL_BAT) {
        block.batted = 1;
    }

    switch (worm_state_of(entity)) {
    case WormState::FALLEN:
    case WormState::OFF_SIDE:
    case WormState::DROWNING:
    case WormState::KAMIKAZE:
    case WormState::SUICIDE_BOMBER:
        return;
    default:
        break;
    }

    const Fixed before_x = entity.speed_x;
    const Fixed before_y = entity.speed_y;
    receive_as_entity(worm.entity, message, delivery);
    const bool pushed = before_x != entity.speed_x || before_y != entity.speed_y;
    std::int32_t hit = push.damage;
    if (hit != 0) {
        block.recent_hits = math::wrapping_add(block.recent_hits, hit);
    }

    if (settings.hit_refreshes_fall_damage &&
        !(settings.rules().axe_keeps_fall_damage() && push.kind == PushKind::AXE)) {
        block.fall_damage = settings.fall_damage;
    }

    switch (push.kind) {
    case PushKind::PROD:
    case PushKind::KAMIKAZE:
    case PushKind::DRAGON_BALL:
    case PushKind::BASEBALL_BAT:
    case PushKind::FIRE_PUNCH:
        block.fall_damage = settings.fall_damage;
        break;
    case PushKind::FIRE:
        block.run_dust_rate = Fixed::ONE_RAW;
        break;
    case PushKind::DRILL:
    case PushKind::BLOW_TORCH:
        // Each strike of a burst hurts less.
        block.burst_strikes = math::wrapping_add(block.burst_strikes, 1);

        if (block.burst_strikes <= 0) {
            match.unported.note("a burst's strike count past 2^31");
            return;
        }

        hit /= block.burst_strikes;
        break;
    default:
        break;
    }

    // The worm cries out at most every 25 frames: one of the three ows, by
    // the draw's low byte.
    if (static_cast<std::int32_t>(match.data.frame.frame - block.last_ow_frame) >= 25) {
        const std::uint32_t drawn = draw_match_random(match);
        restart_voice(worm, delivery,
                      team_line(worm, static_cast<ids::SpeechCategory>(std::to_underlying(ids::SpeechCategory::OW1) +
                                                                       (drawn & 0xFFU) % 3)),
                      UNIT_SOUND, WORM_VOICE_PRIORITY);
        block.last_ow_frame = match.data.frame.frame;
    }

    if (entity.halve_impulse == 0) {
        set_state(worm,
                  push.kind == PushKind::FIRE    ? WormState::SLIDING
                  : push.kind == PushKind::ARROW ? WormState::TUMBLING
                                                 : WormState::FLYING,
                  delivery);
        if (pushed) {
            transfer_immediate_knockback(match, delivery.self());
        }
    }

    if (hit == 0 && push.kind != PushKind::AXE) {
        return;
    }

    if (entity.halve_impulse != 0) {
        hit = hit / 2 + 1;
    }

    shed_particles(delivery, hit, entry_x, entry_y, push.x, push.y);

    if (push.kind == PushKind::AXE) {
        // A share of the worm's health, or its last point.
        const std::int32_t health = record_of(match, worm).health;
        const std::int32_t share = push.damage != 0 && health == 1 ? 1 : math::wrapping_mul(health, push.damage) / 100;
        spend_health(worm, share, false, 1, delivery);
        return;
    }

    spend_health(worm, hit, false, damage_multiplier(match, push.team), delivery);
}

void blow_up(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    const auto team = static_cast<std::int32_t>(worm.block.team);
    const WormRecord& record = record_of(match, worm);
    const bool killer = record.killer_team >= 1 && record.killer_team <= SIMULTANEOUS_TEAM_SLOTS &&
                        record.killer_slot >= 1 && record.killer_slot <= 8;
    const AttackBinding binding(match, killer ? record.killer_slot : std::uint32_t{0}, true,
                                killer ? static_cast<std::int32_t>(record.killer_team) : std::int32_t{0}, !killer);
    explode(delivery, x, y + Fixed::from_raw(0xA0000), DEATH_EXPLOSION_PUSH, DEATH_EXPLOSION_STRENGTH, 0, team);
    // Puffs of smoke along the worm's name, 24 pixels apart, 33 above it.
    const auto spread = static_cast<std::int32_t>(name_length(match, worm) / 12 + 1);
    constexpr std::int32_t PUFF_GAP = 24;
    constexpr std::int32_t PUFF_RISE = 33;
    constexpr std::int32_t PUFF_SIZE = 5;

    for (std::int32_t puff = -spread; puff <= spread; ++puff) {
        throw_rings(delivery, BlastKind::PUFF, x + Fixed::from_int(puff * PUFF_GAP), y - Fixed::from_int(PUFF_RISE),
                    PUFF_SIZE);
    }

    leave_remains(worm, delivery, x, y);
    hold_physics(match, 12);
}

void die(Worm& worm, MatchDelivery& delivery, std::int32_t trigger) {
    MatchState& match = delivery.context();
    blow_up(worm, delivery);
    set_state(worm, WormState::DEAD, delivery);

    if (match.settings.roster[worm.block.team - 1].passive == 0) {
        say_reaction(delivery, trigger, team_line_kind(worm.block.speech_bank), worm.block.name_text, DEATH_LIST);
    }

    destroy_worm(worm, delivery);
}

}  // namespace wh::sim
