// SPDX-License-Identifier: GPL-3.0-or-later
// A strike worm (the strike worm's handler, and its frame): a worm's body
// with a worm's sprites and its team's voice. It rolls and flies until it
// rests, then dies: its last words as its death animation runs, and an
// explosion at its end. It drowns in the water and goes below the map's
// bottom.
#include <objects/strike_worm.hh>

#include <effects/effects.hh>
#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>
#include <worms/animation.hh>
#include <worms/worm_pickup.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

using ids::SpeechCategory;
using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;
using State = StrikeWormState;

// Its world list and collision shape (an object's construction's
// arguments).
constexpr Layer STRIKE_WORM_LAYER = Layer::MOVING_WORMS;
constexpr std::uint32_t STRIKE_WORM_SHAPE = 3;
// What it collides with once placed: the landscape, the standing worms, the
// mines, the crates, the oil drums and the water; the swinging worms under
// the control rules from 2, the jumping ones from 8.
constexpr std::uint32_t STRIKE_WORM_LAYERS = 0x420C06;

// The worm sprites it plays (by their files).
constexpr std::int32_t ROLL_SPRITE = std::to_underlying(ids::Sprite::WROLL);
constexpr std::int32_t FLY_SPRITE = std::to_underlying(ids::Sprite::WFLY1);
constexpr std::int32_t BREATH_SPRITE = std::to_underlying(ids::Sprite::WBRTH1);
constexpr std::int32_t LAND_SPRITE = std::to_underlying(ids::Sprite::WLAND1);
constexpr std::int32_t HARD_LAND_SPRITE = std::to_underlying(ids::Sprite::WLAND2);
constexpr std::int32_t TWANG_SPRITE = std::to_underlying(ids::Sprite::WTWANG);
constexpr std::int32_t SLIDE_END_SPRITE = std::to_underlying(ids::Sprite::WSLDLK1);
constexpr std::int32_t FAST_SLIDE_END_SPRITE = std::to_underlying(ids::Sprite::WSLDLK2);
constexpr std::int32_t FIRE_IN_AIR_SPRITE = std::to_underlying(ids::Sprite::WFIRAIR);
constexpr std::int32_t JET_PACK_BACK_SPRITE = std::to_underlying(ids::Sprite::WJAPBAK);
constexpr std::int32_t DIE_SPRITE = std::to_underlying(ids::Sprite::WDIE);
constexpr std::int32_t SLIDE_SPRITE = std::to_underlying(ids::Sprite::WSLIDE);
constexpr std::int32_t DROWN_SPRITE = std::to_underlying(ids::Sprite::WDROWN);

// Its sound fields.
constexpr std::uint8_t FIRST_SOUND_FIELD = 1;
constexpr std::uint8_t VOICE_FIELD = 2;
static_assert(VOICE_FIELD < HOME_RUN_FIELD);
constexpr std::int32_t VOICE_PRIORITY = 3;
constexpr std::int32_t LAST_WORDS_PRIORITY = 3;

constexpr std::int32_t FRAME_STEP = 1310;  // its animation's advance a frame
constexpr std::int32_t PHYSICS_FRAMES = 12;
// Its explosion as it dies: 10 pixels below it.
constexpr std::int32_t BLAST_PUSH_PERCENT = 100;
constexpr std::int32_t BLAST_STRENGTH = 30;
constexpr std::int32_t BLAST_DROP = 10;

SoundSlot slot_of(ObjectId self, std::uint8_t field) { return {.owner = self, .field = field}; }

ids::Sound team_line(const StrikeWorm& worm, SpeechCategory line) {
    return ids::SpeechLine{.team = static_cast<std::uint8_t>(worm.block.team), .line = line};
}

// One of the three "ow"s or the six "oof"s and "ow"s, picked by the low byte
// of `drawn`.
SpeechCategory ow_line(std::uint32_t drawn) {
    return static_cast<SpeechCategory>(std::to_underlying(SpeechCategory::OW1) + (drawn & 0xFF) % 3);
}

SpeechCategory bump_line(std::uint32_t drawn) {
    return static_cast<SpeechCategory>(std::to_underlying(SpeechCategory::OOFF1) + (drawn & 0xFF) % 6);
}

// Its last words: "Bye bye" or "Oh dear" by bit 16 of a draw, heard from it
// at priority 3.
ids::Sound last_words(const StrikeWorm& worm, MatchState& match) {
    const std::uint32_t drawn = draw_match_random(match);
    return team_line(worm, (drawn & 0x10000) != 0 ? SpeechCategory::BYE_BYE : SpeechCategory::OH_DEAR);
}

// The voice field's sound stopped
// and `sound` started there at priority 3, following it.
void restart_voice(const StrikeWorm& worm, MatchDelivery& delivery, ids::Sound sound) {
    delivery.emit(SoundStarted{.sound = sound,
                               .loop = false,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = VOICE_PRIORITY,
                               .volume = Fixed::from_raw(UNIT_SOUND),
                               .source = heard_from(delivery.self(), worm.entity.block),
                               .slot = slot_of(delivery.self(), VOICE_FIELD)});
}

// When it goes: its handle goes back, both its sound fields stop, and it
// leaves the match.
void destroy_strike_worm(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    release_handle(match, match.objects.get<StrikeWorm>(self).block.handle_slot);
    delivery.emit(SoundStopped{.slot = slot_of(self, FIRST_SOUND_FIELD)});
    delivery.emit(SoundStopped{.slot = slot_of(self, VOICE_FIELD)});
    destroy_entity(delivery, self);
}

// It starts breathing at rest.
void start_resting(StrikeWorm& worm, MatchState& match) {
    StrikeWormBlock& block = worm.block;
    block.hard_landing = 0;
    block.probe_ground = 1;
    block.peak_speed_x = 0;
    block.peak_speed_y = 0;
    reset_animation(worm.animation);
    queue_animation(worm.animation, BREATH_SPRITE, match);
}

// Its state change: the state's sprite, sound and fields. A strike worm asks
// only for the states below; the game's state change also sets up 126 (the
// fall, wfall), 136 and 139, which nothing of a strike worm's asks for.
void set_state(StrikeWorm& worm, State to, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    EntityBlock& entity = worm.entity.block;
    StrikeWormBlock& block = worm.block;
    const AnimationFrame shown = animation_frame(worm.animation);
    const auto from = static_cast<State>(entity.state);

    if (to != State::LANDED) {
        block.hard_landing = 0;
    }

    if (to == State::FLYING || to == State::SKIMMING) {
        reset_animation(worm.animation);
        queue_animation(worm.animation, FLY_SPRITE, match);
    } else if (to == State::ROLLING) {
        reset_animation(worm.animation);
        queue_animation(worm.animation, ROLL_SPRITE, match);
        entity.angle = 0;
    } else if (to == State::SLIDING) {
        reset_animation(worm.animation);
        queue_animation(worm.animation, SLIDE_SPRITE, match);
    } else if (to == State::LANDING) {
        reset_animation(worm.animation);
        std::int32_t sprite = wrapping_abs(entity.speed_y.raw()) < 0x60000 ? LAND_SPRITE : HARD_LAND_SPRITE;

        if (shown.glyph == FIRE_IN_AIR_SPRITE) {
            sprite = JET_PACK_BACK_SPRITE;
        }

        queue_animation(worm.animation, sprite, match);
        block.probe_ground = 1;
    } else if (to == State::LANDED) {
        reset_animation(worm.animation);

        if (block.hard_landing != 0) {
            // It bounces with a twang.
            queue_animation(worm.animation, TWANG_SPRITE, match);
            const std::uint32_t drawn = draw_match_random(match);
            restart_voice(
                worm, delivery,
                static_cast<ids::EffectSample>(std::to_underlying(ids::EffectSample::TWANG1) + (drawn & 0xFF) % 6));
        } else {
            // Not hard, it lands from a slide (WA.exe checks the state it
            // left for SLIDING, the only other way here).
            queue_animation(worm.animation, block.peak_speed_y > 0x80000 ? FAST_SLIDE_END_SPRITE : SLIDE_END_SPRITE,
                            match);
        }

        block.probe_ground = 1;
    } else if (to == State::RESTING) {
        if (from != State::UNKNOWN_139) {
            start_resting(worm, match);
        }
    } else if (to == State::DROWNING) {
        reset_animation(worm.animation);
        queue_animation(worm.animation, DROWN_SPRITE, match);
        entity.collides_with = layer_bit(Layer::WATER);
        reset_focus(delivery, std::to_underlying(FocusReason::DROWNING_WORM));
    } else {
        // State::DYING, the only one left.
        reset_animation(worm.animation);
        queue_animation(worm.animation, DIE_SPRITE, match);
        queue_sound_at(delivery, entity, last_words(worm, match), LAST_WORDS_PRIORITY);
        block.last_words = 0;
        entity.speed_x = {};
        entity.speed_y = {};
        entity.spin = 0;
    }

    entity.state = std::to_underlying(to);
}

[[nodiscard]] State state_of(const StrikeWorm& worm) { return static_cast<State>(worm.entity.block.state); }

// The falling, sliding, rolling and flying states (126..129, 137).
[[nodiscard]] bool in_motion(State state) {
    return (state >= State::FALLING && state <= State::FLYING) || state == State::SKIMMING;
}

// The dust it kicks up, a puff (told as DustPuffed) each time a count
// passes 1.0; the rates count down. The second's rate is never raised.
void tick_dust(StrikeWorm& worm, MatchDelivery& delivery) {
    StrikeWormBlock& block = worm.block;
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    block.dust = wrapping_add(block.dust, block.dust_rate / 4);

    while (block.dust >= Fixed::ONE_RAW) {
        block.dust -= Fixed::ONE_RAW;
        delivery.emit(DustPuffed{.running = false, .x = x, .y = y, .rate = block.dust_rate});
    }

    block.dust_rate = block.dust_rate <= 6553 ? 0 : block.dust_rate - 6553;
    block.smoke = wrapping_add(block.smoke, block.smoke_rate / 2);

    while (block.smoke >= Fixed::ONE_RAW) {
        block.smoke -= Fixed::ONE_RAW;
        delivery.emit(DustPuffed{.running = true, .x = x, .y = y, .rate = block.smoke_rate});
    }

    const std::int32_t smoke_rate = wrapping_sub(block.smoke_rate, 3276);
    block.smoke_rate = smoke_rate < 0 ? 0 : smoke_rate;
}

// Drowning, a bubble every fourth frame, 3 pixels ahead of it and 5 up,
// moving 3 pixels a frame the way it faces.
void tick_bubbles(StrikeWorm& worm, MatchDelivery& delivery) {
    if (state_of(worm) != State::DROWNING) {
        return;
    }

    StrikeWormBlock& block = worm.block;
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    block.bubbles = wrapping_add(block.bubbles, 0x4000);

    while (block.bubbles >= Fixed::ONE_RAW) {
        block.bubbles -= Fixed::ONE_RAW;
        const Fixed ahead = Fixed::from_raw(wrapping_mul(0x30000, block.facing));
        release_bubble(delivery, {.x = x + ahead,
                                  .y = Fixed::from_raw(wrapping_sub(y.raw(), Fixed::from_int(5).raw())),
                                  .speed_x = ahead,
                                  .sizing = BubbleSizing::LOW_QUARTER});
    }
}

// The camera looks at it as a weapon, sunk or past the map's side.
void record(const StrikeWorm& worm, MatchState& match) {
    const EntityBlock& entity = worm.entity.block;
    FocusReason reason = FocusReason::WEAPON;
    if (entity.drowned != 0) {
        reason = FocusReason::SUNK_WEAPON;
    } else if (worm.block.off_map != 0) {
        reason = FocusReason::WEAPON_OFF_MAP;
    }

    record_focus(match, entity.x, entity.y, reason);
}

// While it dies: its last words once its death animation is far enough along,
// then at its end an explosion 10 pixels below it, and it goes. Returns
// whether it went.
bool die(StrikeWorm& worm, const AnimationFrame& shown, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    hold_physics(match, PHYSICS_FRAMES);

    if (shown.glyph != DIE_SPRITE) {
        return false;
    }

    if (shown.value >= 0x8D79 && worm.block.last_words == 0) {
        queue_sound_at(delivery, worm.entity.block, last_words(worm, match), LAST_WORDS_PRIORITY);
        ++worm.block.last_words;
    }

    if (static_cast<std::int32_t>(static_cast<std::uint32_t>(shown.value) & 0xFFFF0000U) < Fixed::ONE_RAW) {
        return false;
    }

    const EntityBlock& entity = worm.entity.block;
    const ImmediateShotScope source(delivery.context(), delivery.self());
    const AttackBinding binding(delivery.context(), static_cast<std::uint32_t>(worm.block.slot));
    explode(delivery, entity.x, entity.y + Fixed::from_int(BLAST_DROP), BLAST_PUSH_PERCENT, BLAST_STRENGTH, 0,
            worm.block.team);
    hold_physics(match, PHYSICS_FRAMES);
    destroy_strike_worm(delivery);
    return true;
}

// Message FRAME's own part.
void frame(StrikeWorm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    EntityBlock& entity = worm.entity.block;
    StrikeWormBlock& block = worm.block;
    const Fixed fall = entity.speed_y;
    const Fixed start_y = entity.y;
    if (entity.halve_impulse != 0 || entity.drowned != 0) {
        block.dust = 0;
        block.smoke = 0;
    } else {
        tick_dust(worm, delivery);
    }

    tick_bubbles(worm, delivery);
    // Its two sound fields let go once their sounds finish.
    delivery.emit(SoundSlotReleased{.slot = slot_of(delivery.self(), FIRST_SOUND_FIELD)});
    delivery.emit(SoundSlotReleased{.slot = slot_of(delivery.self(), VOICE_FIELD)});
    // It takes the crates it touches for its worm, by the rules all of
    // them.
    const auto team = static_cast<std::uint32_t>(block.team);
    const auto slot = static_cast<std::uint32_t>(block.slot);
    if (collect_crate(delivery, entity, team, slot, nullptr) != CrateKind::NONE) {
        while (match.settings.rules().strike_worm_collects_every_crate() &&
               collect_crate(delivery, entity, team, slot, nullptr) != CrateKind::NONE) {
        }
    }

    advance_animation(worm.animation, FRAME_STEP, match);

    if (block.voice_cooldown != 0) {
        --block.voice_cooldown;
    }

    if (start_y.whole() >= match.data.frame.lowest_spawn_y) {
        destroy_strike_worm(delivery);
        return;
    }

    // At rest it dies.
    if (entity.speed_x.raw() == 0 && entity.speed_y.raw() == 0 && entity.drowned == 0 && entity.active_this_tick == 0 &&
        entity.accelerated == 0 && (state_of(worm) == State::RESTING || state_of(worm) == State::UNKNOWN_139)) {
        set_state(worm, State::DYING, delivery);
        touch_handle(match, block.handle_slot);
    }

    const AnimationFrame shown = animation_frame(worm.animation);

    if (entity.drowned != 0 && state_of(worm) != State::DROWNING) {
        set_state(worm, State::DROWNING, delivery);
    }

    if (state_of(worm) == State::DYING) {
        die(worm, shown, delivery);
        return;
    }

    if ((state_of(worm) == State::FALLING || state_of(worm) == State::SLIDING) && fall.raw() >= 0x80000) {
        set_state(worm, State::ROLLING, delivery);
    }

    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const std::uint32_t angle = entity.angle;
    const std::int32_t speed_x = entity.speed_x.raw();
    const std::int32_t speed_y = entity.speed_y.raw();

    switch (state_of(worm)) {
    case State::LANDED:
        // A hard landing's pop as it gets up.
        if (block.hard_landing != 0 && shown.value >= 0xAC68) {
            restart_voice(worm, delivery, ids::EffectSample::WORM_POP);
            block.hard_landing = 0;
        }

        [[fallthrough]];
    case State::LANDING:
        if (shown.value >= Fixed::ONE_RAW) {
            set_state(worm, State::RESTING, delivery);
        }

        break;
    case State::SLIDING:
        if (!physically_active(entity)) {
            set_state(worm, State::LANDED, delivery);
        }

        break;
    case State::ROLLING:
        if (shown.glyph == ROLL_SPRITE) {
            set_animation_value(worm.animation, wrapping_mul(static_cast<std::int32_t>(angle & 0xFFFFU), block.facing));
        }

        break;
    case State::FLYING:
    case State::SKIMMING:
        if (speed_x < -26214) {
            block.facing = -1;
        }

        if (speed_x > 26214) {
            block.facing = 1;
        }

        if (shown.glyph == FLY_SPRITE && (speed_x != 0 || speed_y != 0)) {
            std::int32_t turn =
                2 * math::atan2(Fixed::from_raw(speed_x), Fixed::from_raw(math::wrapping_neg(speed_y))).units;
            if (turn > Fixed::ONE_RAW) {
                turn = 0x20000 - turn;
            }

            set_animation_value(worm.animation, static_cast<std::int32_t>((0xFFFFLL * turn) >> 16));
        }

        break;
    default:
        break;
    }

    if (block.probe_ground != 0 && !physically_active(entity)) {
        if (const auto slope = ground_slope(match, delivery.self(), x, y, 8)) {
            block.ground_slope = *slope;
            block.probe_ground = 0;
        } else {
            block.ground_slope = 0;
        }
    }

    const std::int32_t facing_slope = wrapping_mul(block.facing, block.ground_slope);

    if (block.slope_direction == SlopeStance::UPHILL) {
        if (facing_slope >= 0) {
            block.slope_direction = SlopeStance::LEVEL;
        }
    } else if (block.slope_direction == SlopeStance::LEVEL) {
        if (facing_slope > 21626) {
            block.slope_direction = SlopeStance::DOWNHILL;
        }

        if (facing_slope < -21626) {
            block.slope_direction = SlopeStance::UPHILL;
        }
    } else {
        // DOWNHILL, the only side left.
        if (facing_slope <= 0) {
            block.slope_direction = SlopeStance::LEVEL;
        }
    }

    if (x.raw() < wrapping_sub(match.setup.map_left.raw(), 0x100000) ||
        x.raw() > wrapping_add(match.setup.map_right.raw(), 0x100000)) {
        // Past the map's side, once: "Nooo".
        if (block.off_map == 0) {
            restart_voice(worm, delivery, team_line(worm, SpeechCategory::NOOO));
        }

        if (entity.projectile_physics != 0) {
            set_state(worm, State::RESTING, delivery);
        }

        block.off_map = 1;
    } else {
        block.off_map = 0;
    }

    if (physically_active(entity)) {
        touch_handle(match, block.handle_slot);
    }

    hold_physics(match, PHYSICS_FRAMES);
    record(worm, match);
}

// Message EXPLOSION: drowning or dying it takes no explosion. Otherwise it is
// pushed as any entity, and a hit sheds particles from where it was and,
// unless it floats, sets it rolling or flying by its new speed.
void hit_by_explosion(StrikeWorm& worm, const Message& message, MatchDelivery& delivery) {
    if (state_of(worm) == State::DROWNING || state_of(worm) == State::DYING) {
        return;
    }

    EntityBlock& entity = worm.entity.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    receive_as_entity(worm.entity, message, delivery);
    std::int32_t hit = entity.impulse_total;
    entity.impulse_total = 0;

    if (hit == 0) {
        return;
    }

    const bool afloat = entity.halve_impulse != 0;
    if (afloat) {
        hit = hit / 2 + 1;
    }

    const auto blast = decode<Explosion>(message);
    shed_plain_particles(delivery, hit, x, y, blast.x, blast.y);

    if (afloat) {
        return;
    }

    const std::int32_t speed_x = entity.speed_x.raw();
    const std::int32_t speed = wrapping_add(wrapping_abs(speed_x), wrapping_abs(entity.speed_y.raw()));
    set_state(worm, speed < 0x70000 ? State::ROLLING : State::FLYING, delivery);

    if (speed_x < -26214) {
        worm.block.facing = -1;
    }

    if (speed_x > 26214) {
        worm.block.facing = 1;
    }
}

}  // namespace

ObjectId construct_strike_worm(MatchState& match, ObjectId owner, std::int32_t team, std::int32_t slot, Fixed x,
                               Fixed y, Fixed speed_x) {
    StrikeWorm worm{};
    worm.entity.block = new_entity_block(match, STRIKE_WORM_LAYER, STRIKE_WORM_SHAPE);
    const ObjectId id = add_object(match, owner, std::move(worm));
    keep_immediate_shot_object(match, id);
    join_world(match, id, STRIKE_WORM_LAYER);
    StrikeWorm& placed = match.objects.get<StrikeWorm>(id);
    StrikeWormBlock& block = placed.block;
    block.team = team;
    block.slot = slot;
    block.probe_ground = 1;
    block.facing_frame = static_cast<std::int32_t>(match.data.frame.frame);
    // It faces the map's middle.
    block.facing = x.whole() < match.setup.map_width / 2 ? 1 : -1;
    block.handle_slot = take_handle(match);
    touch_handle(match, block.handle_slot);
    const std::uint8_t rules = match.setup.control_rules;
    block.layers = STRIKE_WORM_LAYERS | (rules >= 8 ? 0x10U : 0U) | (rules >= 2 ? 0x20U : 0U);
    // Placed by the landscape alone, then colliding with its layers.
    placed.entity.block.collides_with = layer_bit(Layer::LANDSCAPE);
    move_to(match, id, x, y);
    StrikeWorm& moved = match.objects.get<StrikeWorm>(id);
    EntityBlock& entity = moved.entity.block;
    entity.speed_x = speed_x;
    entity.collides_with = moved.block.layers;
    entity.speed_y = {};
    // Its buoyancy, by where it starts: ((x + y) / 256 & 0xFFFF) / 20 + 0.75.
    const std::int32_t start = wrapping_add(x.raw(), y.raw()) / 256;
    entity.buoyancy = Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint16_t>(start)) / 20 + 0xC000);
    entity.bounce_x = Fixed::from_raw(0x9999);
    entity.bounce_y = Fixed::from_raw(0x6666);
    entity.splash_factor = Fixed::from_int(2);
    entity.steps_past_walls = 1;
    entity.targetable = 1;
    reset_animation(moved.animation);
    queue_animation(moved.animation, ROLL_SPRITE, match);
    entity.angle = 0;
    entity.state = std::to_underlying(State::ROLLING);
    return id;
}

std::int32_t strike_worm_respond_to_hit(StrikeWorm& worm, ObjectId moving_id, HitSide direction,
                                        MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const EntityBase* const moving = entity_of(match, moving_id);
    if (moving == nullptr) {
        return 0;
    }

    const EntityBlock& self = worm.entity.block;

    if (moving->block.layer == Layer::MOVING_WORMS) {
        // Pushed across at the mover's speed, it says an "ow".
        impulse(delivery, delivery.self(), moving->block.speed_x.raw(), 0, 0);
        restart_voice(worm, delivery, team_line(worm, ow_line(draw_match_random(match))));
        return 1;
    }

    if (moving->block.layer == Layer::JUMPING_WORMS) {
        const std::int32_t delta_x = wrapping_sub(moving->block.x.raw(), self.x.raw());
        const std::int32_t delta_y = wrapping_sub(moving->block.y.raw(), self.y.raw());

        // Over more than 8 pixels down the quotient always fits.
        if (delta_y > 0x80000 && wrapping_abs(math::fixed_divide(delta_x, delta_y).value()) < 0x10000) {
            const Fixed fall = moving->block.speed_y;
            set_state(worm, State::ROLLING, delivery);
            worm.entity.block.speed_y = fall;
            worm.entity.block.speed_x = {};
            return 1;
        }
    }

    if (in_motion(state_of(worm))) {
        return base_respond_to_hit(delivery, worm.entity, moving_id, direction);
    }

    return 0;
}

bool strike_worm_confirm_hit(StrikeWorm& worm, ObjectId other, HitSide direction, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    EntityBlock& entity = worm.entity.block;
    StrikeWormBlock& block = worm.block;
    const std::int32_t speed_x = wrapping_abs(entity.speed_x.raw());
    const std::int32_t speed_y = wrapping_abs(entity.speed_y.raw());
    const std::int32_t velocity_y = entity.speed_y.raw();
    const std::int32_t total_speed = wrapping_add(speed_x, speed_y);
    const State state = state_of(worm);
    if (state == State::FALLING) {
        if (direction == HitSide::UP) {
            // Hit from above it stops and says an "ow".
            entity.spin = 0;
            entity.speed_x = {};
            entity.speed_y = {};
            restart_voice(worm, delivery, team_line(worm, ow_line(draw_match_random(match))));
            return true;
        }

        if ((direction == HitSide::DOWN || velocity_y > -Fixed::ONE_RAW) &&
            !probe_position(match, delivery.self(), entity.x, entity.y + Fixed::from_int(1))) {
            // On what is below it, it lands.
            set_state(worm, State::LANDING, delivery);
            entity.speed_x = {};
            entity.speed_y = {};
            entity.spin = 0;
            return true;
        }
    } else if (in_motion(state)) {
        block.peak_speed_x = std::max(block.peak_speed_x, speed_x);
        block.peak_speed_y = std::max(block.peak_speed_y, speed_y);
        block.dust_rate = std::min(wrapping_add(block.dust_rate, wrapping_abs(total_speed) / 6), Fixed::ONE_RAW);
        const std::int32_t impact = direction == HitSide::UP || direction == HitSide::DOWN ? speed_y : speed_x;

        // As hard as a worm's fall that hurts, it puffs at its feet; it takes
        // no damage.
        if ((wrapping_mul(wrapping_sub(impact, 0x80000), match.settings.fall_damage) >> 16) / 18 >= 1) {
            delivery.emit(ImpactPuffed{
                .x = entity.x, .y = entity.y, .second_sprite = match.data.random.particle_event_variant != 0});
        }

        const EntityBase* const hit = entity_of(match, other);
        if (hit != nullptr && hit->block.layer == Layer::LANDSCAPE &&
            block.peak_speed_x < wrapping_abs(velocity_y / 20) && velocity_y >= 0x80000) {
            // A fast fall onto the landscape lands hard.
            block.hard_landing = 1;
            entity.spin = 0;
            entity.speed_x = {};
            entity.speed_y = {};
            set_state(worm, State::LANDED, delivery);
            return true;
        }

        if (total_speed > 0x30000 && block.voice_cooldown == 0) {
            restart_voice(worm, delivery, team_line(worm, bump_line(draw_match_random(match))));
            block.voice_cooldown = 12;
        }
    }

    base_confirm_hit(delivery, worm.entity, other, direction);
    const State now = state_of(worm);
    const std::int32_t sliding = entity.speed_x.raw();
    if (now >= State::SLIDING && (now <= State::FLYING || now == State::SKIMMING) && direction != HitSide::UP) {
        const State want = wrapping_abs(sliding) >= 0x50000 ? State::ROLLING : State::SLIDING;
        if (now != want) {
            set_state(worm, want, delivery);
        }
    }

    // It faces where it slides, turning at most every ten frames.
    const auto frame_now = static_cast<std::int32_t>(match.data.frame.frame);
    if (wrapping_sub(frame_now, block.facing_frame) > 10) {
        if (sliding < -26214) {
            block.facing_frame = frame_now;
            block.facing = -1;
        }

        if (sliding > 26214) {
            block.facing_frame = frame_now;
            block.facing = 1;
        }
    }

    return true;
}

void strike_worm_skimmed(StrikeWorm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();

    if (state_of(worm) != State::SKIMMING) {
        set_state(worm, State::SKIMMING, delivery);
    }

    if (match.settings.replay_kills < 0x14) {
        match.transient.replay_wanted = 1;
    }
}

void receive(StrikeWorm& worm, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        receive_as_entity(worm.entity, message, delivery);
        frame(worm, delivery);
        return;
    case MessageId::RENDER:
        // Its sprite, by its state and facing, is drawing; the draw-time
        // advance is the look-ahead's.
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(worm, message, delivery);
        return;
    case MessageId::FOCUS_WORMS:
        touch_handle(delivery.context(), worm.block.handle_slot);
        return;
    default:
        receive_as_entity(worm.entity, message, delivery);
        return;
    }
}

}  // namespace wh::sim
