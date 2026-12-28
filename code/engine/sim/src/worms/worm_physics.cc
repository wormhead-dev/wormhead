// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_physics.hh>

#include <match/draws.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_pickup.hh>
#include <worms/worm_sound.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <algorithm>
#include <cassert>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

// One of the three ows, by a draw's low byte.
ids::SpeechCategory ow_line(std::uint32_t drawn) {
    return static_cast<ids::SpeechCategory>(std::to_underlying(ids::SpeechCategory::OW1) + (drawn & 0xFFU) % 3);
}

void stop_moving(EntityBlock& block) {
    block.speed_x = {};
    block.speed_y = {};
    block.spin = 0;
}

// A worm moved into something. Falling or jumping, it lands (or hits its
// head); knocked flying, it takes fall damage on a hard enough landing,
// then bounces like any entity.
bool landing_policy(Worm& worm, ObjectId other_id, HitSide direction, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    EntityBlock& entity = worm.entity.block;
    WormBlock& block = worm.block;
    const EntityBase* const other = entity_of(match, other_id);
    const Layer other_layer = other != nullptr ? other->block.layer : Layer::NONE;
    if (worm_state_of(entity) == WormState::SWIMMING) {
        // The ice's knock, except while an earthquake shakes the map.
        if (match.data.random.quake_shake == 0) {
            restart_own_sound(delivery, entity, ids::EffectSample::FROZEN_WORM_IMPACT,
                              wrapping_add(wrapping_abs(entity.speed_y.raw()), wrapping_abs(entity.speed_x.raw())) / 4);
        }

        base_confirm_hit(delivery, worm.entity, other_id, direction);
        return true;
    }

    // Hitting a crate or a barrel (layers 11 and 12), a worm that may still
    // pick crates up takes them, and that is the hit.
    if ((other_layer == Layer::CRATES || other_layer == Layer::UNKNOWN_12) && collect_crates(worm, delivery) != 0) {
        return true;
    }

    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const std::int32_t speed_x = wrapping_abs(entity.speed_x.raw());
    const std::int32_t velocity_y = entity.speed_y.raw();
    const std::int32_t speed_y = wrapping_abs(velocity_y);
    const std::int32_t total_speed = wrapping_add(speed_x, speed_y);
    const bool was_knocked = worm_state_of(entity) == WormState::KNOCKED;
    block.rope_used = 0;
    block.ropes_left = 0;
    block.rope_flying = 0;

    if (was_knocked) {
        set_state(worm, WormState::FLYING, delivery);
        block.knocked_into_flight = 1;
    }

    const WormState state = worm_state_of(entity);
    const Rules rules = match.settings.rules();
    switch (state) {
    case WormState::FIRE_PUNCH:
    case WormState::JUMPING:
    case WormState::PARACHUTE:
    case WormState::FALLING:
        if (direction == HitSide::UP) {
            // A jump that hits a standing worm from below goes on.
            if (state == WormState::JUMPING && other_layer == Layer::STANDING_WORMS) {
                break;
            }

            stop_moving(entity);
            // A bump of the head: one of the three ows.
            restart_voice(worm, delivery, team_line(worm, ow_line(draw_match_random(match))), UNIT_SOUND,
                          WORM_VOICE_PRIORITY);
            return true;
        }

        if (direction == HitSide::DOWN) {
            if (match.settings.bounce_probe && probe_position(match, delivery.self(), x, y + Fixed::from_int(1))) {
                break;
            }

            if (worm_state_of(entity) != WormState::FIRE_PUNCH) {
                set_state(worm, WormState::LANDING, delivery);
            }

            stop_moving(worm.entity.block);
            return true;
        }

        // Against a wall it lands only when it is not rising and stands on
        // something.
        if (velocity_y <= -Fixed::ONE_RAW) {
            break;
        }

        if (probe_position(match, delivery.self(), x, y + Fixed::from_int(1))) {
            break;
        }

        if (worm_state_of(entity) == WormState::JUMPING || worm_state_of(entity) == WormState::FALLING ||
            worm_state_of(entity) == WormState::PARACHUTE) {
            set_state(worm, WormState::LANDING, delivery);
        }

        stop_moving(worm.entity.block);
        return true;
    case WormState::JET_PACK:
        // The jet pack's thud, a tenth as loud as its speed.
        restart_voice(worm, delivery, ids::EffectSample::WORM_LANDING, total_speed / 10, WORM_VOICE_PRIORITY);
        break;
    case WormState::PNEUMATIC_DRILL:
        if (rules.drill_hits_again() && direction == HitSide::DOWN &&
            wrapping_sub(static_cast<std::int32_t>(match.data.frame.frame), block.last_hit_frame) >= 10 &&
            (!rules.drill_hits_again_off_landscape() || other_layer != Layer::LANDSCAPE)) {
            block.last_hit_frame = -1;
        }

        break;
    case WormState::SLIDING:
    case WormState::FLYING:
    case WormState::TUMBLING:
    case WormState::TUMBLING_NEW: {
        block.max_impact_x = std::max(speed_x, block.max_impact_x);
        block.max_impact_y = std::max(speed_y, block.max_impact_y);
        block.walk_dust_rate = wrapping_add(block.walk_dust_rate, wrapping_abs(total_speed) / 6);
        block.walk_dust_rate = std::min(block.walk_dust_rate, Fixed::ONE_RAW);
        std::int32_t impact = speed_y;

        if ((direction != HitSide::UP && direction != HitSide::DOWN) || other_layer == Layer::STANDING_WORMS) {
            impact = 0;
        }

        if (!rules.fall_damage_can_be_off() || block.fall_damage != 0) {
            std::int32_t excess;

            if (rules.fall_excess_by_gravity()) {
                excess = wrapping_add(impact, wrapping_sub(-524287, felt_gravity(match)));
            } else if (rules.fall_excess_from_8_pixels()) {
                excess = wrapping_sub(impact, 0x80000);
            } else {
                excess = wrapping_sub(impact, 0x70000);
            }

            const auto scale = static_cast<std::int32_t>(block.fall_damage);
            std::int32_t damage;

            if (rules.fall_damage_by_reciprocal()) {
                // The 16.16 product, then the reciprocal of 18 without its sign
                // fix-up: negative excesses round differently from /18.
                const auto shifted = static_cast<std::int32_t>((static_cast<std::int64_t>(scale) * excess) >> 16);
                const auto high = static_cast<std::int32_t>((static_cast<std::int64_t>(shifted) * 0x38E38E39LL) >> 32);
                damage = wrapping_add(high >> 2, 1);
            } else {
                std::int32_t product = math::wrapping_mul(scale, excess);

                if (rules.fall_damage_adds_one()) {
                    product = wrapping_add(product, 0x120000);
                }

                damage = (product >> 16) / 18;
            }

            if (damage >= 1) {
                if (match.data.random.score_spending_blocked == 0) {
                    const ImmediateShotScope source(match, delivery.self());
                    // The shot that threw the worm hurts it, or else its own
                    // jump does.
                    const ImmediateShotTurn* const thrown_in = immediate_damage_source(match);
                    const auto by = static_cast<std::int32_t>(thrown_in != nullptr ? thrown_in->team : block.team);
                    spend_health(worm, damage, false, damage_multiplier(match, by), delivery);
                }

                delivery.emit(
                    ImpactPuffed{.x = x, .y = y, .second_sprite = match.data.random.particle_event_variant != 0});
            }
        }

        if (other_layer == Layer::LANDSCAPE && block.max_impact_x < wrapping_abs(velocity_y / 20)) {
            const std::int32_t gravity = rules.hard_landing_by_gravity() ? felt_gravity(match) : 0;
            if (velocity_y >= wrapping_add(gravity, 0x80000)) {
                block.hard_landing = 1;
                stop_moving(worm.entity.block);
                set_state(worm, WormState::LANDING_HARD, delivery);
                return true;
            }
        }

        if (total_speed > 0x30000 && block.voice_cooldown == 0) {
            // One of the three oofs and three ows.
            const std::uint32_t drawn = draw_match_random(match);
            restart_voice(worm, delivery,
                          team_line(worm, static_cast<ids::SpeechCategory>(
                                              std::to_underlying(ids::SpeechCategory::OOFF1) + (drawn & 0xFFU) % 6)),
                          UNIT_SOUND, WORM_VOICE_PRIORITY);
            block.voice_cooldown = 12;
        }

        break;
    }
    default:
        break;
    }

    base_confirm_hit(delivery, worm.entity, other_id, direction);
    const WormState after = state_of(worm);
    const std::int32_t velocity_x = worm.entity.block.speed_x.raw();
    if (impact_state(after) && (direction != HitSide::UP || match.settings.impact_on_floor)) {
        WormState target = WormState::SLIDING;

        if (wrapping_abs(velocity_x) >= 0x50000 && match.settings.impact_slide_threshold >= 0) {
            target = WormState::FLYING;
        }

        if (after != target) {
            set_state(worm, target, delivery);
        }
    }

    const auto frame = static_cast<std::int32_t>(match.data.frame.frame);
    if (wrapping_sub(frame, block.facing_frame) > 10) {
        const WormState latest = state_of(worm);
        if (latest != WormState::JUMPING && latest != WormState::PARACHUTE) {
            if (velocity_x < -26214) {
                block.facing_frame = frame;
                block.facing = -1;
            }

            if (velocity_x > 26214) {
                block.facing_frame = frame;
                block.facing = 1;
            }
        }
    }

    // The other's layer as the hit left it: a standing worm it knocked is
    // moving now (it reads its layer again).
    const EntityBase* const hit = entity_of(match, other_id);
    return !rules.knocked_worm_is_no_landing() || hit == nullptr || hit->block.layer != Layer::MOVING_WORMS;
}

// The thud's priority as the worm's arc hits something: 3, from logic
// version 488 0 unless the worm has the turn, which counts only from 489.
std::int32_t arc_thud_priority(const Worm& worm, Rules rules) {
    if (!rules.arc_thud_silent() || (rules.arc_thud_on_turn() && worm.block.has_turn != 0)) {
        return 3;
    }

    return 0;
}

}  // namespace

std::int32_t worm_respond_to_hit(Worm& worm, ObjectId moving_id, HitSide direction, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const EntityBlock& entity = worm.entity.block;
    if (worm_state_of(entity) == WormState::SWIMMING) {
        return 0;
    }

    EntityBase* const moving = entity_of(match, moving_id);
    if (moving == nullptr) {
        return 0;
    }

    const std::int32_t delta_x = wrapping_sub(moving->block.x.raw(), entity.x.raw());
    const std::int32_t delta_y = wrapping_sub(moving->block.y.raw(), entity.y.raw());

    if (moving->block.layer == Layer::JUMPING_WORMS) {
        // A worm jumping onto this one from above knocks it flying.
        if (delta_y > 0x80000) {
            // Over more than 8 pixels down the quotient always fits.
            const auto slope = math::fixed_divide(delta_x, delta_y);
            assert(slope.has_value());

            if (wrapping_abs(slope.value()) < Fixed::ONE_RAW) {
                set_state(worm, WormState::FLYING, delivery);
                worm.entity.block.speed_y = entity_of(match, moving_id)->block.speed_y;
                worm.entity.block.speed_x = {};
                return 1;
            }
        }
    } else if (moving->block.layer == Layer::MOVING_WORMS && impact_state(worm_state_of(moving->block))) {
        // A worm sliding into this one pushes it along.
        std::int32_t push_x = moving->block.speed_x.raw();
        const auto* const mover = std::get_if<Worm>(&match.objects.at(moving_id).kind);
        if (match.settings.rules().push_by_percent() && mover != nullptr && mover->block.knocked_into_flight != 0 &&
            team_record(match, mover->block.team).active_worm == mover->block.slot) {
            push_x = math::wrapping_mul(static_cast<std::int32_t>(match.settings.worm_push_percent), push_x) / 100;
        }

        impulse(delivery, delivery.self(), push_x, 0, 0);
        const WormState mover_state = worm_state_of(entity_of(match, moving_id)->block);
        if (state_of(worm) != mover_state) {
            const Rules rules = match.settings.rules();
            if (rules.pushed_turn_worm_keeps_moving() && worm.block.has_turn != 0) {
                set_state(worm, rules.pushed_turn_worm_slides() ? WormState::SLIDING : WormState::FALLING, delivery);
            } else {
                set_state(worm, mover_state, delivery);
            }
        }

        // The knocked worm says one of the three ows.
        restart_voice(worm, delivery, team_line(worm, ow_line(draw_match_random(match))), UNIT_SOUND,
                      WORM_VOICE_PRIORITY);
        return 1;
    }

    switch (state_of(worm)) {
    case WormState::JUMPING:
    case WormState::FALLING:
    case WormState::SLIDING:
    case WormState::FLYING:
    case WormState::TUMBLING:
    case WormState::TUMBLING_NEW:
        return base_respond_to_hit(delivery, worm.entity, moving_id, direction);
    default:
        return 0;
    }
}

namespace {

// A worm's key in the tracked pairs, as the stream writes WA.exe's worm
// pointers: 16 * team + slot.
std::uint16_t worm_key(const MatchState& match, ObjectId id) {
    const WormBlock& block = match.objects.get<Worm>(id).block;
    return static_cast<std::uint16_t>((16 * block.team) + block.slot);
}

}  // namespace

bool worm_confirm_hit(Worm& worm, ObjectId other, HitSide direction, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    if (settings.bounce == 0) {
        return landing_policy(worm, other, direction, delivery);
    }

    // Under the scheme's bounce everything a worm hits bounces it back by
    // the bounce.
    EntityBlock& entity = worm.entity.block;
    const Fixed bounce = Fixed::from_raw(settings.bounce);
    entity.bounce_x = bounce;
    entity.bounce_y = bounce;
    const WormState state = worm_state_of(entity);
    if (state == WormState::JUMPING || state == WormState::PARACHUTE || state == WormState::PNEUMATIC_DRILL ||
        state == WormState::FIRE_PUNCH) {
        // Jumping, on the parachute and the weapons that carry it, the worm
        // lands as without the bounce, a little bouncier sideways.
        entity.bounce_x = Fixed::from_raw(0x9999);
        entity.bounce_y = {};
        bool landed = landing_policy(worm, other, direction, delivery);
        entity.bounce_x = bounce;
        entity.bounce_y = bounce;

        if (!settings.early_emulation && settings.emulation_bucket < 35) {
            landed = true;
        }

        return landed;
    }

    const std::int8_t mode = settings.emulation_bucket;
    if (static_cast<std::uint32_t>(mode - 2) >= 0x21 && is_worm(match, other)) {
        // Two worms that ran into each other the frame before are moved a
        // pixel apart, along the speed, instead. The pairs are the tracked
        // objects, which the scheme's bounce outside emulation buckets
        // 2..34 turns on, keyed by worm.
        auto& pairs = match.tracked.value();
        const std::size_t looked_at = mode >= 35 && settings.rules().all_tracked_pairs() ? TRACKED_PAIR_COUNT : 20;
        const std::uint32_t frame = match.data.frame.frame;
        const std::uint16_t self = worm_key(match, delivery.self());
        const std::uint16_t hit = worm_key(match, other);
        std::optional<std::size_t> free_pair;
        for (std::size_t index = 0; index < looked_at; ++index) {
            const TrackedPair& pair = pairs[index];
            if (pair.first_worm == self && pair.second_worm == hit && pair.value == frame - 1) {
                const auto step = [](Fixed speed) {
                    return Fixed::from_raw(speed.raw() <= 0 ? -Fixed::ONE_RAW : Fixed::ONE_RAW);
                };

                if (direction == HitSide::LEFT || (direction == HitSide::RIGHT && mode >= 35)) {
                    entity.x += step(entity.speed_x);
                } else {
                    entity.y += step(entity.speed_y);
                }

                return true;
            }

            if (!free_pair && pair.value < frame - 1) {
                free_pair = index;
            }
        }

        // With every pair looked at taken WA.exe writes the pair one before
        // the table: the look-ahead's scratch and the
        // dither's width, which only drawing reads. The match goes on as
        // with a free pair.
        if (free_pair) {
            pairs[*free_pair] = TrackedPair{.first_worm = self, .second_worm = hit, .value = frame};

            if (settings.early_emulation && direction != HitSide::LEFT) {
                pairs[*free_pair].first_worm = 0;
            }
        }
    }

    // The bounce's thud, unless /boing is off.
    restart_own_sound(delivery, entity, ids::EffectSample::BANANA_IMPACT,
                      wrapping_add(wrapping_abs(entity.speed_y.raw()), wrapping_abs(entity.speed_x.raw())) / 4, true);
    return base_confirm_hit(delivery, worm.entity, other, direction);
}

void worm_arc_hit(Worm& worm, ObjectId other, MatchDelivery& delivery) {
    MatchState& match = delivery.context();

    // Its arc into a crate or a barrel takes crates first, and that is
    // all.
    if (const EntityBase* const hit = entity_of(match, other);
        hit != nullptr && (hit->block.layer == Layer::CRATES || hit->block.layer == Layer::UNKNOWN_12) &&
        collect_crates(worm, delivery) != 0) {
        return;
    }

    // The worm's thud in its voice slot, a sixteenth as loud as its speed
    // before the rebound: the body hitting a wall on the rope.
    const EntityBlock& entity = worm.entity.block;
    restart_voice(worm, delivery, ids::EffectSample::WORM_LANDING,
                  wrapping_add(wrapping_abs(entity.speed_x.raw()), wrapping_abs(entity.speed_y.raw())) / 16,
                  arc_thud_priority(worm, match.settings.rules()));
    base_arc_hit(match, worm.entity, other);

    // A worm a key pushed this frame takes its new speed again as an
    // impulse; before logic version 45 only while slower than 16 px.
    if (worm.block.thrusting == 0) {
        return;
    }

    const std::int32_t speed_x = worm.entity.block.speed_x.raw();
    const std::int32_t speed_y = worm.entity.block.speed_y.raw();

    if (!match.settings.rules().thrust_at_any_speed() &&
        wrapping_add(wrapping_abs(speed_x), wrapping_abs(speed_y)) >= 0x100000) {
        return;
    }

    impulse(delivery, delivery.self(), speed_x, speed_y, 0);

    if (match.settings.max_rope_speed != 0) {
        worm.block.thrusting = 0;
    }
}

void worm_push(Worm& worm, Fixed dx, Fixed dy, MatchDelivery& delivery) {
    switch (state_of(worm)) {
    case WormState::JET_PACK:
    case WormState::NINJA_ROPE:
    case WormState::BUNGEE:
    case WormState::PARACHUTE:
    case WormState::SLIDING:
    case WormState::SWIMMING:
        break;
    default:
        set_state(worm, WormState::SLIDING, delivery);
        break;
    }

    worm.entity.block.speed_x += dx;
    worm.entity.block.speed_y += dy;
}

void worm_skimmed(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    if (settings.skim_policy == SkimPolicy::TUMBLES) {
        const WormState state = state_of(worm);
        if (state != WormState::SWIMMING || !settings.rules().skim_spares_swimmers()) {
            const WormState target =
                settings.rules().new_tumble_state() ? WormState::TUMBLING_NEW : WormState::TUMBLING;
            if (state != target) {
                set_state(worm, target, delivery);
            }
        }
    } else if (settings.skim_policy == SkimPolicy::KEEPS_GOING && state_of(worm) == WormState::KNOCKED &&
               worm.block.rope_flying == 0) {
        worm.block.ropes_left = 0;
    }

    if (settings.replay_kills < 0x14) {
        match.transient.replay_wanted = 1;
    }
}

void worm_arc_gap(Worm& worm, MatchDelivery& delivery) {
    if (worm.entity.block.projectile_physics != 0) {
        set_state(worm, WormState::KNOCKED, delivery);
    }
}

}  // namespace wh::sim
