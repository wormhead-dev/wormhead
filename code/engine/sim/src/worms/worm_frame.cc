// SPDX-License-Identifier: GPL-3.0-or-later
// Message FRAME for a worm: its
// displays and timers, its idle animations, then the state it is in: a
// walking worm walks, a jumping one takes off when its wind-up has played, a
// fallen one waits to die, and every state decides whether the match's
// physics keeps running.
#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/ease.hh>
#include <match/handles.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/physics.hh>
#include <worms/animation.hh>
#include <worms/idle_animations.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_axe.hh>
#include <worms/worm_blow_torch.hh>
#include <worms/worm_bungee.hh>
#include <worms/worm_drill.hh>
#include <worms/worm_fire_punch.hh>
#include <worms/worm_jet_pack.hh>
#include <worms/worm_kamikaze.hh>
#include <worms/worm_parachute.hh>
#include <worms/worm_pickup.hh>
#include <worms/worm_presentation.hh>
#include <worms/worm_rope.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/team_message.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t ANIMATION_STEP = 1310;  // the frame's share of a second, 16.16
// The home run's jingle's priority.
constexpr std::int32_t HOME_RUN_PRIORITY = 3;

// The health shown over the worm eases toward its health; while the
// damage figure shows, the physics keeps running.
void tick_health_display(Worm& worm, MatchState& match) {
    WormBlock& block = worm.block;
    if (block.health_popup_active != 0) {
        keep_physics_running(match);
        block.health_popup_progress = wrapping_add(block.health_popup_progress, 0x395);

        if (block.health_popup_progress >= Fixed::ONE_RAW) {
            block.health_popup_progress = 0;
            block.health_popup_active = 0;
        }
    } else {
        const std::int32_t health = record_of(match, worm).health;
        if (health > static_cast<std::int16_t>(block.shown_health.whole())) {
            block.health_target = math::wrapping_mul(health, Fixed::ONE_RAW);
        }
    }

    if (block.shown_health.raw() == block.health_target) {
        return;
    }

    const std::int32_t target = block.health_target;
    const std::int32_t eased =
        wrapping_add(static_cast<std::int32_t>((static_cast<std::int64_t>(target) * 6553) >> 16),
                     static_cast<std::int32_t>((static_cast<std::int64_t>(block.shown_health.raw()) * 58982) >> 16));
    block.shown_health = Fixed::from_raw(eased);

    if (wrapping_abs(wrapping_sub(target, eased)) < Fixed::ONE_RAW) {
        block.shown_health = Fixed::from_raw(target);
    }

    std::int32_t shown = static_cast<std::int16_t>(block.shown_health.whole());
    if (static_cast<std::uint32_t>(shown) > 9999u) {
        shown = shown < 0 ? -9999 : 9999;
    }

    write_decimal(shown, block.health_text);
}

// The furthest the worm has been past the map's sides and top, for the
// match's statistics.
void track_flight(Worm& worm, MatchState& match) {
    const EntityBlock& entity = worm.entity.block;
    if (!physically_active(entity)) {
        return;
    }

    WormRecord& record = record_of(match, worm);
    const std::int32_t x = entity.x.raw();
    const std::int32_t y = entity.y.raw();
    if (x < 0) {
        const std::int32_t over = math::wrapping_neg(x >> 16);
        record.widest_flight = std::max(over, record.widest_flight);
    } else if (x > math::wrapping_mul(match.setup.map_width, Fixed::ONE_RAW)) {
        const std::int32_t over = wrapping_sub(x >> 16, match.setup.map_width);
        record.widest_flight = std::max(over, record.widest_flight);
    }

    if (y < 0) {
        const std::int32_t over = math::wrapping_neg(y >> 16);
        record.highest_flight = std::max(over, record.highest_flight);
    }
}

// The walking and running dust, a puff (told as DustPuffed) each time
// a count passes 1.0; the rates count down.
void tick_dust(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    const math::Fixed x = worm.entity.block.x;
    const math::Fixed y = worm.entity.block.y;
    block.walk_dust = wrapping_add(block.walk_dust, block.walk_dust_rate / 4);

    while (block.walk_dust >= Fixed::ONE_RAW) {
        block.walk_dust -= Fixed::ONE_RAW;
        delivery.emit(DustPuffed{.running = false, .x = x, .y = y, .rate = block.walk_dust_rate});
    }

    const std::int32_t walk_rate = wrapping_sub(block.walk_dust_rate, 6553);
    block.walk_dust_rate = walk_rate <= 0 ? 0 : walk_rate;
    block.run_dust = wrapping_add(block.run_dust, block.run_dust_rate / 2);

    while (block.run_dust >= Fixed::ONE_RAW) {
        block.run_dust -= Fixed::ONE_RAW;
        delivery.emit(DustPuffed{.running = true, .x = x, .y = y, .rate = block.run_dust_rate});
    }

    const std::int32_t run_rate = wrapping_sub(block.run_dust_rate, 3276);
    block.run_dust_rate = run_rate < 0 ? 0 : run_rate;
}

// A drowning worm lets a bubble go every fourth frame, 3 pixels the way
// it faces and 5 up, moving 3 pixels a frame that way.
void tick_splash_spray(Worm& worm, MatchDelivery& delivery) {
    constexpr std::int32_t LEAD = 0x30000;
    constexpr Fixed RISE = Fixed::from_int(5);
    const WormState state = state_of(worm);
    if (state != WormState::OFF_SIDE && state != WormState::DROWNING) {
        return;
    }

    WormBlock& block = worm.block;
    const EntityBlock& entity = worm.entity.block;
    block.splash_spray = wrapping_add(block.splash_spray, 0x4000);

    while (block.splash_spray >= Fixed::ONE_RAW) {
        block.splash_spray -= Fixed::ONE_RAW;
        const Fixed ahead = Fixed::from_raw(math::wrapping_mul(LEAD, block.facing));
        release_bubble(
            delivery,
            {.x = entity.x + ahead, .y = entity.y - RISE, .speed_x = ahead, .sizing = BubbleSizing::LOW_QUARTER});
    }
}

}  // namespace

bool idle_with_turn(const Worm& worm, MatchState& match) {
    return worm.block.has_turn != 0 && worm.block.turn_ending == 0 && record_of(match, worm).turn_running == 0 &&
           !physically_active(worm.entity.block);
}

namespace {

// A worm idle with its turn for 25 frames takes its weapon up again (the
// drill and the parachute excepted).
void unstick(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    if (block.weapon == 0 || block.active == 0) {
        return;
    }

    const WormState state = state_of(worm);
    if (state != WormState::IDLE && state != WormState::IDLE_BLOCKED) {
        return;
    }

    // Its caller checked the turn is not running; WA.exe checks again.
    assert(record_of(match, worm).turn_running == 0);
    const WeaponDef& weapon = match.setup.weapons[block.weapon < WEAPON_COUNT ? block.weapon : 0];
    if (weapon.aim_style != AimStyle::IN_PLACE ||
        (in_place_type(weapon) != InPlaceType::BUNGEE && in_place_type(weapon) != InPlaceType::PARACHUTE)) {
        set_state(worm, WormState::AIMING, delivery);
    }
}

// The game's walk table: the step length by the walk phase's fifteenth.
constexpr std::array<std::int32_t, 15> WALK_STEP{
    0x8000,  0x10000, 0x18000, 0x20000, 0x38000, 0x54000, 0x6C000, 0x80000,
    0x84000, 0x88000, 0x8C000, 0x90000, 0x90000, 0x90000, 0x90000,
};

// One step of a walk, climbing and dropping a few pixels.
void walk(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    WormBlock& block = worm.block;
    const std::int32_t direction =
        wrapping_sub(static_cast<std::int32_t>(block.right_held), static_cast<std::int32_t>(block.left_held));
    const AnimationFrame frame = animation_frame(worm.animation);
    const Fixed start_x = worm.entity.block.x;
    const Fixed start_y = worm.entity.block.y;
    bool restart = true;

    if (state_of(worm) == WormState::WALKING) {
        if (match.settings.rules().walk_restarts_on_turn()) {
            restart = direction != block.walk_direction;
        } else if (block.facing_locked != 0) {
            // Before logic version 48 a walk with its facing locked starts
            // again against the way it went, and any other when the worm
            // faces away from its keys; a turn that does not start it
            // again only writes a game log line.
            restart = (block.walked ^ direction) < 0;
        } else {
            restart = block.facing != direction;
        }
    }

    block.walk_direction = direction;

    if (state_of(worm) != WormState::WALKING || restart) {
        if (match.settings.walk_pause < 0 &&
            (static_cast<std::uint32_t>(direction ^ block.walked) & 0x80000000u) == 0) {
            const std::int32_t pause = (50 * wrapping_abs(block.walked) + 1769471) / 1769472;

            if (wrapping_sub(static_cast<std::int32_t>(match.data.frame.frame),
                             static_cast<std::int32_t>(block.walk_start_frame)) < pause) {
                return;
            }
        }

        block.walk_start_frame = match.data.frame.frame;
        block.walked = 0;
        block.walk_start_x = start_x.raw();
        block.walk_cycle = -1;
        block.walk_phase = 0;
    }

    if (block.facing_locked == 0) {
        block.facing = direction;
        block.facing_right = 0;
    }

    if (block.cannot_walk != 0) {
        return;
    }

    Fixed x = start_x;
    Fixed y = start_y;
    const std::int32_t step = WALK_STEP[static_cast<std::size_t>((15 * (block.walk_phase & 0xFFFF)) >> 16)];
    const Fixed move =
        Fixed::from_raw(wrapping_sub(wrapping_add(block.walk_start_x, math::wrapping_mul(direction, step)), x.raw()));
    const Slide slid = slide_x(match, self, move, x, y, 8);
    bool fell_through = slid == Slide::FALLING;
    bool stopped = false;
    if (slid == Slide::FALLING) {
        x = start_x;

        if (slide_x(match, self, Fixed::from_raw(math::wrapping_mul(direction, Fixed::ONE_RAW)), x, y, 8) ==
            Slide::FALLING) {
            set_state(worm, WormState::FALLING, delivery);
            stopped = true;
        } else {
            fell_through = false;
        }
    } else if (slid == Slide::BLOCKED) {
        stopped = true;
    }

    if (stopped) {
        const WormState state = state_of(worm);
        if (state != WormState::IDLE && state != WormState::IDLE_BLOCKED) {
            const Rules rules = match.settings.rules();
            const bool sticks =
                rules.walk_stop_can_stick() && (!rules.walk_stop_sticks_only_through_floor() || fell_through);
            set_state(worm, sticks ? WormState::STUCK : WormState::IDLE, delivery);
        }
    } else if (state_of(worm) != WormState::WALKING) {
        set_state(worm, WormState::WALKING, delivery);
    }

    move_to(match, self, x, y);
    block.probe_ground = 1;
    block.walked = wrapping_add(block.walked, wrapping_sub(x.raw(), start_x.raw()));

    if (fell_through) {
        bungee_off_ledge(worm, delivery);
    }

    if (state_of(worm) == WormState::WALKING && frame.glyph == 137) {
        const std::uint32_t phase = block.walk_phase + 3932;

        // A footstep as the phase passes half a cycle, another as a new
        // cycle starts.
        if ((block.walk_phase & 0xFFFFU) <= 0x8000U && (phase & 0xFFFFU) > 0x8000U) {
            restart_voice(worm, delivery, ids::EffectSample::WALK_COMPRESS, UNIT_SOUND, WORM_VOICE_PRIORITY);
        }

        block.walk_phase = phase;
        set_animation_value(worm.animation, static_cast<std::int32_t>(phase));
        const auto cycle = static_cast<std::int32_t>(phase >> 16);
        if (cycle != block.walk_cycle) {
            restart_voice(worm, delivery, ids::EffectSample::WALK_EXPAND, UNIT_SOUND, WORM_VOICE_PRIORITY);
            block.walk_start_x = x.raw();
            block.walk_cycle = cycle;
        }
    }
}

// The keys of the frame.
void process_input(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.left_held != 0 && block.right_held != 0) {
        block.right_held = 0;
        block.left_held = 0;
    }

    if (block.up_held != 0 && block.down_held != 0) {
        block.down_held = 0;
        block.up_held = 0;
    }

    const bool up = block.up_held != 0;
    const bool down = block.down_held != 0;
    const bool left = block.left_held != 0;
    const bool right = block.right_held != 0;

    if (state_of(worm) == WormState::NINJA_ROPE) {
        rope_keys(worm, delivery);
    } else if (state_of(worm) == WormState::PARACHUTE) {
        parachute_keys(worm, delivery);
    } else if (state_of(worm) == WormState::BUNGEE) {
        bungee_keys(worm, delivery);
    } else if (state_of(worm) == WormState::JET_PACK) {
        jet_pack_keys(worm, delivery);
    } else {
        if (static_cast<std::int32_t>(block.aim_up_cooldown) > 0) {
            --block.aim_up_cooldown;
        }

        if (static_cast<std::int32_t>(block.aim_down_cooldown) > 0) {
            --block.aim_down_cooldown;
        }

        if (!up && static_cast<std::int32_t>(block.aim_up_cooldown) < 0) {
            block.aim_up_cooldown = 0;
        }

        if (!down && static_cast<std::int32_t>(block.aim_down_cooldown) < 0) {
            block.aim_down_cooldown = 0;
        }

        if (left || right) {
            if (!match.settings.rules().walking_keys_wait_for_flying_rope() || block.rope_flying == 0) {
                switch (state_of(worm)) {
                case WormState::IDLE:
                case WormState::WALKING:
                case WormState::AIMING:
                case WormState::STUCK:
                case WormState::IDLE_BLOCKED:
                    block.walk_steps = wrapping_add(block.walk_steps, block.walk_speed);

                    while ((static_cast<std::uint32_t>(block.walk_steps) & 0xFFFF0000u) != 0) {
                        walk(worm, delivery);

                        if (state_of(worm) != WormState::WALKING) {
                            break;
                        }

                        block.walk_steps -= Fixed::ONE_RAW;
                    }

                    if ((team_record(match, block.team).flags & 2) != 0) {
                        std::int32_t speed = wrapping_add(block.walk_speed, 0x7AE);
                        if (speed < Fixed::ONE_RAW) {
                            speed = Fixed::ONE_RAW;
                        } else if (speed > 0x20000) {
                            speed = 0x20000;
                        }

                        block.walk_speed = speed;
                    }

                    break;
                default:
                    break;
                }
            }
        } else if (up || down) {
            const bool turn_running = record_of(match, worm).turn_running != 0;

            switch (state_of(worm)) {
            case WormState::WALKING:
                set_state(worm, WormState::IDLE, delivery);
                [[fallthrough]];
            case WormState::IDLE:
            case WormState::AIMING:
            case WormState::STUCK:
            case WormState::IDLE_BLOCKED:
                if (!turn_running) {
                    aim(worm, delivery);
                }

                break;
            default:
                // While the turn's shot runs, only weapons that aim in flight
                // turn.
                if (turn_running) {
                    const WeaponDef* const weapon = weapon_in_hand(worm, match);
                    if (weapon != nullptr &&
                        (weapon->aim_style == AimStyle::AIMED || (weapon->aim_style == AimStyle::IN_PLACE &&
                                                                  in_place_type(*weapon) == InPlaceType::BLOW_TORCH))) {
                        aim(worm, delivery);
                    }
                }

                break;
            }
        } else if (state_of(worm) == WormState::WALKING) {
            set_state(worm, WormState::IDLE, delivery);
        }
    }

    block.up_held = 0;
    block.down_held = 0;
    block.left_held = 0;
    block.right_held = 0;
    block.facing_locked = 0;
}

// 4.5 times the cosine and the sine.
std::pair<std::int32_t, std::int32_t> jump_vector(std::int32_t angle) {
    const math::Angle turn{static_cast<std::uint16_t>(angle)};
    const Fixed scale = Fixed::from_raw(0x48000);
    return {(scale * math::cosine(turn)).raw(), (scale * math::sine(turn)).raw()};
}

// The jump leaves the ground with the wind-up's last frame.
void launch_jump(Worm& worm, std::int32_t value, MatchDelivery& delivery) {
    if (static_cast<std::int32_t>(static_cast<std::uint32_t>(value) & 0xFFFF0000) < Fixed::ONE_RAW) {
        return;
    }

    const WormBlock& block = worm.block;
    std::int32_t dx;
    std::int32_t dy;
    if (block.jump_direction > 0) {
        const auto [cosine, sine] = jump_vector(0x2AAA);
        dx = math::wrapping_mul(cosine, block.facing);
        dy = math::wrapping_neg(sine);
    } else if (block.jump_direction == 0 && block.backflip != 0) {
        const auto [cosine, sine] = jump_vector(0x3D70);
        dx = math::wrapping_neg(math::wrapping_mul(math::wrapping_mul(3, block.facing), cosine) / 2);
        dy = math::wrapping_mul(4, math::wrapping_neg(sine)) / 3;
    } else {
        const auto [cosine, sine] = jump_vector(block.jump_direction < 0 ? 0x38E3 : 0x4000);
        dx = math::wrapping_neg(math::wrapping_mul(cosine, block.facing));
        dy = math::wrapping_neg(sine);
    }

    impulse(delivery, delivery.self(), dx, dy, 0);
    set_state(worm, WormState::JUMPING, delivery);
}

// A swimming worm treads water, now and then in another way.
void tread_water(Worm& worm, MatchState& match) {
    if (animation_frame(worm.animation).glyph != 481) {
        return;
    }

    WormBlock& block = worm.block;
    if (block.idle_animation_cooldown != 0) {
        --block.idle_animation_cooldown;
        return;
    }

    block.idle_animation_cooldown = static_cast<std::uint16_t>(draw_team_random(match, worm.block.team)) % 100 + 200;
    reset_animation(worm.animation);
    const std::uint32_t variant = (draw_team_random(match, worm.block.team) >> 16) % 3;
    queue_animation(worm.animation, variant == 0 ? 478 : variant == 1 ? 480 : 479, match);
    queue_animation(worm.animation, 481, match);
    touch_handle(match, worm.block.handle_slot);
}

// The frame's work for the state the worm is in (the game's switch). The
// animation frame is the one read before the keys were taken.
void tick_state(Worm& worm, MatchDelivery& delivery, std::int32_t speed_x, std::int32_t speed_y,
                const AnimationFrame& frame) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;

    switch (state_of(worm)) {
    case WormState::IDLE:
    case WormState::STUCK:
    case WormState::IDLE_BLOCKED:
        keep_idle_animation(worm, match);
        return;
    case WormState::CHARGING:
        tick_charge(worm, delivery);
        return;
    case WormState::FIRING:
    case WormState::FIRING_AGAIN:
        tick_firing(worm, delivery);
        return;
    case WormState::RECOIL:
        tick_recoil(worm, delivery);
        return;
    case WormState::BURST_PAUSE:
        tick_between_shots(worm, delivery);
        return;
    case WormState::FIRE_PUNCH:
        tick_fire_punch(worm, delivery);
        return;
    case WormState::PNEUMATIC_DRILL:
        tick_drill(worm, delivery);
        return;
    case WormState::BLOW_TORCH:
        tick_blow_torch(worm, delivery);
        return;
    case WormState::AXE:
        tick_axe(worm, delivery);
        return;
    case WormState::JET_PACK:
        tick_jet_pack(worm, delivery);
        return;
    case WormState::NINJA_ROPE:
        tick_rope(worm, delivery);
        return;
    case WormState::BUNGEE:
        tick_bungee(worm, delivery);
        return;
    case WormState::TELEPORTING:
        tick_teleporting(worm, delivery);
        return;
    case WormState::SHOOTING_ROPE:
        if (block.rope_flying == 0) {
            set_state(worm, block.weapon != 0 ? WormState::AIMING : WormState::IDLE, delivery);
        }

        return;
    case WormState::KNOCKED:
    case WormState::FLYING:
        if (frame.glyph == 148) {
            const std::int32_t angle = static_cast<std::uint16_t>(worm.entity.block.angle);
            set_animation_value(worm.animation, math::wrapping_mul(block.facing, angle));
        }

        return;
    case WormState::SETTLING:
        if (match.data.frame.physics_countdown == 0) {
            set_state(worm, WormState::IDLE, delivery);
            record_worm_focus(match, worm);
        }

        return;
    case WormState::SUICIDE_BOMBER:
        // Its frame is the bomber's, before this (tick_suicide_bomber).
        return;
    case WormState::LANDING_HARD:
        if (block.hard_landing != 0 && frame.value >= 44136) {
            restart_voice(worm, delivery, ids::EffectSample::WORM_POP, UNIT_SOUND, WORM_VOICE_PRIORITY);
            block.hard_landing = 0;
        }

        if (frame.value >= Fixed::ONE_RAW) {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    case WormState::JUMP_WIND_UP:
        launch_jump(worm, frame.value, delivery);
        return;
    case WormState::JUMPING:
        if (frame.glyph == 508 && speed_y > 0) {
            queue_animation(worm.animation, 278, match);
            queue_animation(worm.animation, 509, match);
        }

        return;
    case WormState::LANDING:
        if (frame.value >= Fixed::ONE_RAW) {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    case WormState::PARACHUTE:
        if (block.has_turn == 0 || block.turn_ending != 0) {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    case WormState::SLIDING:
        if (!physically_active(worm.entity.block)) {
            set_state(worm, WormState::LANDING_HARD, delivery);
        }

        return;
    case WormState::TUMBLING:
    case WormState::TUMBLING_NEW:
        if (speed_x < -26214) {
            block.facing = -1;
        }

        if (speed_x > 26214) {
            block.facing = 1;
        }

        if (frame.glyph == 149 && (speed_x != 0 || speed_y != 0)) {
            std::int32_t angle =
                2 * math::atan2(Fixed::from_raw(speed_x), Fixed::from_raw(math::wrapping_neg(speed_y))).units;
            if (angle > Fixed::ONE_RAW) {
                angle = 0x20000 - angle;
            }

            set_animation_value(worm.animation, static_cast<std::int32_t>((0xFFFFLL * angle) >> 16));
        }

        return;
    case WormState::SWIMMING:
        if (physically_active(worm.entity.block)) {
            if (worm.entity.block.layer != Layer::SWIMMING_WORMS) {
                change_layer(match, delivery.self(), Layer::SWIMMING_WORMS);
            }
        } else if (worm.entity.block.layer != Layer::FLOATING_WORMS) {
            change_layer(match, delivery.self(), Layer::FLOATING_WORMS);
        }

        tread_water(worm, match);
        return;
    default:
        return;
    }
}

}  // namespace

void show_weapon_icon(Worm& worm, const MatchState& match) {
    WormShown& shown = worm.shown;
    const std::uint32_t weapon = worm.block.weapon;
    std::int32_t pop = 0;
    if (weapon != 0) {
        switch (state_of(worm)) {
        case WormState::AIMING: {
            const WeaponDef& definition = match.setup.weapons[weapon < WEAPON_COUNT ? weapon : 0];
            if (definition.aim_style != AimStyle::IN_PLACE) {
                break;
            }

            switch (in_place_type(definition)) {
            case InPlaceType::SUICIDE_BOMBER:
            case InPlaceType::UTILITY:
            case InPlaceType::EARTH_QUAKE:
            case InPlaceType::SCALES:
            case InPlaceType::JET_PACK:
            case InPlaceType::ARMAGEDDON:
                pop = 1;
                break;
            default:
                break;
            }

            break;
        }
        case WormState::NINJA_ROPE:
        case WormState::BUNGEE:
            pop = 1;
            break;
        case WormState::JET_PACK:
        case WormState::PARACHUTE:
            pop = 2;
            break;
        default:
            break;
        }
    }

    if (pop == 0) {
        write_value(shown, ShownValue::ICON_POP, shown.icon_pop, 0);
        write_target(shown, ShownValue::ICON_POP, shown.icon_pop, 0);
        shown.icon_weapon = Weapon::NONE;
        return;
    }

    // WA.exe compares the icons' pictures (by weapon).
    if (shown.icon_weapon != weapon_kind(weapon)) {
        shown.icon_weapon = weapon_kind(weapon);
        write_value(shown, ShownValue::ICON_POP, shown.icon_pop, 0);
    }

    write_target(shown, ShownValue::ICON_POP, shown.icon_pop, pop << 16);
}

namespace {

// The worm's damage figure as it wrote it, from (x, y); its records sort by the
// worm's handle while it holds a slot of the registry, else by the registry's
// capacity above 0x100, else by its next handle.
DamageFigureRises rising_figure(const Worm& worm, MatchState& match, Fixed x, Fixed y) {
    constexpr std::size_t FIGURE_AT = 9;
    constexpr std::int32_t SMALL_REGISTRY = 0x100;
    const WormBlock& block = worm.block;
    const HandleRegistry& handles = match.data.handles;
    std::int32_t handle = 0;
    if (block.handle_slot >= 0) {
        if (static_cast<std::size_t>(block.handle_slot) < HANDLE_SLOTS) {
            handle = static_cast<std::int32_t>(handles.handle_to_slot[static_cast<std::size_t>(block.handle_slot)]);
        } else {
            match.unported.note("an entity-handle index out of range");
        }
    } else {
        handle = static_cast<std::int32_t>(
            static_cast<std::int32_t>(handles.capacity) > SMALL_REGISTRY ? handles.capacity : handles.next_handle);
    }

    DamageFigureRises figure{.x = x, .y = y, .colour = block.speech_bank, .handle = handle};
    const auto written = std::span(block.health_text).subspan(FIGURE_AT);
    const auto end = std::ranges::find(written, std::uint8_t{0});
    std::ranges::transform(written.begin(), end, figure.text.begin(),
                           [](std::uint8_t letter) { return static_cast<char>(letter); });
    return figure;
}

}  // namespace

bool worm_frame(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    WormBlock& block = worm.block;
    const Fixed entry_x = worm.entity.block.x;
    const Fixed entry_y = worm.entity.block.y;
    const std::int32_t entry_speed_y = worm.entity.block.speed_y.raw();

    tick_health_display(worm, match);
    ease_toward(655, block.smoothed_facing, math::wrapping_mul(block.facing, Fixed::ONE_RAW));
    track_flight(worm, match);

    if (block.weapon != 0 && record_of(match, worm).health <= 0) {
        drop_weapon(worm, delivery);
    }

    {
        WormRecord& record = record_of(match, worm);
        if (record.health != 0 && team_record(match, block.team).eliminated == 0) {
            record.alive_until_second = static_cast<std::int32_t>(match.data.frame.turn_time_ms) / 1000;
        }
    }

    if (worm.entity.block.halve_impulse != 0 || worm.entity.block.drowned != 0) {
        block.walk_dust = 0;
        block.run_dust = 0;
    } else {
        tick_dust(worm, delivery);
    }

    block.struck_this_frame = 0;
    hold_thrust_sounds(worm, delivery);
    tick_splash_spray(worm, delivery);
    release_worm_sounds(worm, delivery);
    ease_aim(worm, match);
    fly_rope(worm, delivery);
    tick_repeats(worm, delivery);

    // The position lock's progress.
    if (block.position_lock_state == PositionLock::ARMED) {
        if (block.position_lock_progress < 45875) {
            block.position_lock_progress += 1310;
        }
    } else if (block.position_lock_state == PositionLock::HOLDING) {
        if (block.position_lock_progress >= Fixed::ONE_RAW) {
            block.position_lock_state = PositionLock::OFF;
        } else {
            block.position_lock_progress += 1310;
        }
    }

    // The match's home-run jingle is let go once it has played.
    const SoundSlot home_run = manager_slot(delivery.objects().root(), ManagerSound::HOME_RUN);
    delivery.emit(SoundSlotReleased{.slot = home_run});

    if (block.batted != 0) {
        const std::int32_t worm_x = worm.entity.block.x.raw();
        if (worm_x < -0x800000 || worm_x > math::wrapping_mul(match.setup.map_width + 128, 0x10000)) {
            // A home run (misnamed the charge loop): the jingle
            // on the screen at priority 3 in the match's slot, then the line,
            // picked with the match's generator.
            block.batted = 0;
            delivery.emit(SoundStarted{.sound = ids::EffectSample::BASEBALL_BAT_JINGLE,
                                       .loop = false,
                                       .full_volume = false,
                                       .retry_while_silent = false,
                                       .boing = false,
                                       .priority = HOME_RUN_PRIORITY,
                                       .volume = math::Fixed::from_raw(math::Fixed::ONE_RAW),
                                       .source = {},
                                       .slot = home_run});
            say_random_line(delivery, MATCH_LINE, HOME_RUN_LIST);
            send_manager(delivery, HomeRun{});
        }
    }

    // While a pickup is pending the worm takes the crates it
    // touches.
    collect_crates(worm, delivery);
    // Whether the crate pickup scan goes on.
    bool keep_scanning = false;

    if (block.has_turn != 0) {
        keep_scanning = block.damage_taken == 0;
    } else {
        const WormState state = state_of(worm);
        if (state != WormState::IDLE && state != WormState::IDLE_BLOCKED &&
            (state != WormState::SWIMMING || !match.settings.rules().resting_swimmer_stops_pickups() ||
             physically_active(worm.entity.block)) &&
            (block.damage_taken == 0 || match.setup.pickups_after_damage != 0)) {
            if (match.setup.control_rules < 0xA) {
                keep_scanning = true;
            } else if (state == WormState::JET_PACK) {
                keep_scanning = physically_active(worm.entity.block);
            } else if (state != WormState::NINJA_ROPE && state != WormState::BUNGEE) {
                keep_scanning = true;
            }
        }
    }

    if (!keep_scanning) {
        block.pickup_scan_pending = 0;
    }

    show_weapon_icon(worm, match);

    if (idle_with_turn(worm, match) && ++block.idle_ticks >= 25) {
        unstick(worm, delivery);
    }

    // WORMHEAD's realtime rule: the idle call-out comes with the frame.
    idle_call_out(worm, delivery);

    // The look message PRESENTATION asked for.
    if (worm.look_requested != 0) {
        worm.look_requested = 0;
        record_worm_focus(match, worm);
    }

    if (const auto cough = pick_idle_animation(worm, match)) {
        // One of six coughs, by the draw's low byte.
        restart_voice(
            worm, delivery,
            static_cast<ids::EffectSample>(std::to_underlying(ids::EffectSample::COUGH1) + (*cough & 0xFFU) % 6),
            UNIT_SOUND, WORM_VOICE_PRIORITY);
    }

    advance_animation(worm.animation, ANIMATION_STEP, match);

    if (block.voice_cooldown != 0) {
        --block.voice_cooldown;
    }

    if (entry_y.whole() >= match.data.frame.lowest_spawn_y) {
        // The worm fell below the map's bottom: it loses what health it
        // has, its damage figure rises, it says its last words and
        // leaves the match. Its figure rises from below it at the map's
        // bottom; before logic version 224 from where the worm is.
        Fixed figure_y = entry_y;

        if (match.settings.rules().drowned_figure_from_map_bottom()) {
            const std::int32_t health = record_of(match, worm).health;
            if (health != 0) {
                spend_health(worm, health, true, 1, delivery);
            }

            write_decimal(block.damage_taken, std::span(block.health_text).subspan(9));
            figure_y = Fixed::from_raw(Fixed::from_int(match.data.frame.lowest_spawn_y).raw());
        }

        if (block.damage_taken != 0) {
            delivery.emit(rising_figure(worm, match, entry_x, figure_y));
        }

        if (match.settings.roster[block.team - 1].passive == 0) {
            say_reaction(delivery, -5, team_line_kind(block.speech_bank), block.name_text, DROWNED_LIST);
        }

        send_registered(delivery, 0, RegistryKind::MANAGER, WormDied{});
        set_state(worm, WormState::DEAD, delivery);
        destroy_worm(worm, delivery);
        return false;
    }

    if (block.has_turn == 0 && record_of(match, worm).health <= 0) {
        const Rules rules = match.settings.rules();
        if (!rules.dead_worm_lets_go()) {
            if (rules.dead_flying_worm_knocked() && worm.entity.block.projectile_physics != 0) {
                set_state(worm, WormState::KNOCKED, delivery);
            }
        } else if (match.setup.control_rules != 0 && keeps_weapon_control(state_of(worm))) {
            set_state(worm, physically_active(worm.entity.block) ? WormState::FALLING : WormState::IDLE, delivery);
        }
    }

    if (block.landing_kind != LandingKind::NONE && !physically_active(worm.entity.block)) {
        const WormState state = state_of(worm);
        if (state == WormState::IDLE || state == WormState::SWIMMING || state == WormState::IDLE_BLOCKED) {
            set_state(worm, block.landing_kind == LandingKind::DEAD ? WormState::LANDED_DEAD : WormState::FALLEN,
                      delivery);
            touch_handle(match, block.handle_slot);
            set_focus(match, entry_x, entry_y);
        }
    }

    const AnimationFrame frame = animation_frame(worm.animation);
    const WormState state = state_of(worm);
    if (state == WormState::FALLEN) {
        keep_physics_running(match);

        if (frame.glyph != 506) {
            return true;
        }

        if (frame.value >= 17246 && block.last_words_said == 0) {
            // The worm's last words: bye-bye or oh dear.
            const std::uint32_t drawn = draw_team_random(match, worm.block.team);
            queue_sound_at(
                delivery, worm.entity.block,
                team_line(worm, (drawn & 0x10000U) != 0 ? ids::SpeechCategory::BYE_BYE : ids::SpeechCategory::OH_DEAR),
                3);
            ++block.last_words_said;
        }

        if (static_cast<std::int32_t>(static_cast<std::uint32_t>(frame.value) & 0xFFFF0000) < Fixed::ONE_RAW) {
            return true;
        }

        die(worm, delivery, -3);
        return false;
    }

    if (state == WormState::OFF_SIDE) {
        keep_physics_running(match);

        if (frame.glyph != 640) {
            return true;
        }

        // A worm still carried by an explosion's push first tries to sink
        // a little further from where the frame found it.
        if (worm.entity.block.halve_impulse != 0 && move_to(match, self, entry_x, entry_y + Fixed::from_raw(52428))) {
            return true;
        }

        die(worm, delivery, -5);
        return false;
    }

    if (state == WormState::LANDED_DEAD) {
        keep_physics_running(match);
    }

    if (worm.entity.block.drowned != 0 && state_of(worm) != WormState::DROWNING) {
        set_state(worm, WormState::DROWNING, delivery);
    }

    if (state_of(worm) != WormState::WALKING) {
        block.walk_speed = Fixed::ONE_RAW;
        block.walk_steps = 0;
    }

    switch (state_of(worm)) {
    case WormState::FIRE_PUNCH:
    case WormState::JUMPING:
    case WormState::FALLING:
    case WormState::SLIDING:
        block.fall_damage = match.settings.fall_damage;

        if (entry_speed_y >= 0x80000) {
            // A worm falling this fast is knocked flying, unless it opens
            // the parachute in its hand.
            open_held_parachute(worm, delivery);

            if (state_of(worm) != WormState::PARACHUTE) {
                set_state(worm, WormState::FLYING, delivery);
            }
        }

        break;
    default:
        break;
    }

    process_input(worm, delivery);

    const std::int32_t speed_x = worm.entity.block.speed_x.raw();
    const std::int32_t speed_y = worm.entity.block.speed_y.raw();
    Fixed after_x = worm.entity.block.x;
    Fixed after_y = worm.entity.block.y;
    const WormState ticked = state_of(worm);

    // State KAMIKAZE's frame may end the worm's frame, and with it the rest of
    // message FRAME's (it returns 0 whether the worm drowns or is gone).
    if (ticked == WormState::KAMIKAZE && tick_kamikaze(worm, delivery) != KamikazeFlight::GOES_ON) {
        return false;
    }

    // State SUICIDE_BOMBER's frame may end the worm's.
    if (ticked == WormState::SUICIDE_BOMBER && tick_suicide_bomber(worm, delivery)) {
        return false;
    }

    tick_state(worm, delivery, speed_x, speed_y, frame);

    // A teleport's frame leaves the slope to be measured where it arrived.
    if (ticked == WormState::TELEPORTING && match.settings.rules().teleport_probes_ground()) {
        after_x = worm.entity.block.x;
        after_y = worm.entity.block.y;
    }

    // Whether the state survives the worm coming to rest.
    switch (state_of(worm)) {
    case WormState::FIRE_PUNCH:
    case WormState::KAMIKAZE:
    case WormState::PNEUMATIC_DRILL:
    case WormState::TELEPORTING:
    case WormState::SETTLING:
    case WormState::SUICIDE_BOMBER:
    case WormState::JET_PACK:
    case WormState::NINJA_ROPE:
    case WormState::BUNGEE:
    case WormState::SWIMMING:
        break;
    case WormState::KNOCKED:
    case WormState::JUMPING:
    case WormState::PARACHUTE:
    case WormState::FALLING:
    case WormState::SLIDING:
    case WormState::FLYING:
    case WormState::TUMBLING:
    case WormState::DROWNING:
    case WormState::TUMBLING_NEW:
        if (!physically_active(worm.entity.block)) {
            set_state(worm, WormState::IDLE, delivery);
            const Rules rules = match.settings.rules();
            if (rules.landing_gives_rope_back() && (!rules.flying_rope_survives_landing() || block.rope_flying == 0)) {
                block.rope_used = 0;
            }
        }

        break;
    default:
        if (physically_active(worm.entity.block)) {
            set_state(worm, WormState::FALLING, delivery);
        }

        break;
    }

    if (block.probe_ground != 0 && !physically_active(worm.entity.block)) {
        if (const auto slope = ground_slope(match, self, after_x, after_y, 8)) {
            block.ground_slope = *slope;
            block.probe_ground = 0;
        } else {
            block.ground_slope = 0;
        }
    }

    const std::int32_t facing_slope = math::wrapping_mul(block.ground_slope, block.facing);

    switch (block.slope_direction) {
    case SlopeStance::UPHILL:
        if (facing_slope >= 0) {
            block.slope_direction = SlopeStance::LEVEL;
        }

        break;
    case SlopeStance::LEVEL:
        if (facing_slope > 21626) {
            block.slope_direction = SlopeStance::DOWNHILL;
        }

        if (facing_slope < -21626) {
            block.slope_direction = SlopeStance::UPHILL;
        }

        break;
    case SlopeStance::DOWNHILL:
        if (facing_slope <= 0) {
            block.slope_direction = SlopeStance::LEVEL;
        }

        break;
    default:
        break;
    }

    if (after_x.raw() < wrapping_sub(match.setup.map_left.raw(), 0x80000) ||
        after_x.raw() > wrapping_add(match.setup.map_right.raw(), 0x80000)) {
        // Past the map's side, once: "Nooo".
        if (block.off_map == 0) {
            restart_voice(worm, delivery, team_line(worm, ids::SpeechCategory::NOOO), UNIT_SOUND, WORM_VOICE_PRIORITY);
        }

        const WormState current = state_of(worm);
        if (keeps_weapon_control(current)) {
            set_state(worm, WormState::IDLE, delivery);
        }

        block.off_map = 1;
    } else {
        block.off_map = 0;
    }

    // The camera looks at a worm busy in its state, unless it holds its
    // weapon out.
    const WormState current = state_of(worm);
    const auto busy = [&] {
        if (!keeps_weapon_out(current)) {
            record_worm_focus(match, worm);
        }

        keep_physics_running(match);
    };
    const std::uint8_t control = match.setup.control_rules;

    if (current == WormState::NINJA_ROPE || current == WormState::BUNGEE || current == WormState::SWIMMING) {
        const bool counts = current == WormState::SWIMMING || control == 0 || (control >= 7 && block.has_turn != 0);
        if (counts && physically_active(worm.entity.block)) {
            keep_physics_running(match);
            record_worm_focus(match, worm);
        }
    } else if (current == WormState::JET_PACK) {
        // Moving, under no control rules or in its turn below control rules
        // 6, as any other state; at rest under control rules below 6 and out
        // of its turn, the physics alone; from control rules 6, nothing.
        if (control == 0 || physically_active(worm.entity.block) || (control < 6 && block.has_turn != 0)) {
            busy();
        } else if (control < 6) {
            // WA.exe asks the weapon-out table here too, which never holds
            // the jet pack's state.
            record_worm_focus(match, worm);
            if (match.data.frame.physics_countdown >= -12) {
                match.data.frame.physics_countdown = 12;
            }
        }
    } else if (current != WormState::AWAITING_SPAWN && current != WormState::IDLE && current != WormState::WALKING &&
               current != WormState::AIMING && current != WormState::SETTLING && current != WormState::STUCK &&
               current != WormState::IDLE_BLOCKED) {
        busy();
    }

    const WormState final_state = state_of(worm);
    if (keeps_weapon_out(final_state) && final_state != WormState::SETTLING) {
        keep_physics_running(match);
    }

    if (physically_active(worm.entity.block)) {
        touch_handle(match, block.handle_slot);
    }

    if (block.has_turn != 0 && state_of(worm) == WormState::SWIMMING) {
        send_manager(delivery, EndTurn{.team = static_cast<std::int32_t>(block.team)}, 4);  // WA.exe's 4
    }

    return true;
}

}  // namespace wh::sim
