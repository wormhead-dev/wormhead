// SPDX-License-Identifier: GPL-3.0-or-later
// The worm and its weapon (see worm_weapons.hh). The weapon's definition
// decides most of it: its aim style, what it is within the style (AimedType,
// PlacedType, InPlaceType) and how it fires (FiringMode, PlacingMode).
#include <worms/worm_weapons.hh>

#include <manager/lines.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/send.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/shot_policy.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_policy.hh>
#include <weapons/launch.hh>
#include <weapons/projectile_sound.hh>
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>
#include <world/entity_sound.hh>
#include <world/girder.hh>
#include <world/line.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_rope.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/status_line.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_setting.hh>
#include <wh/sim/messages/weapon_used.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;

// The charge grows and falls by this much a frame.
constexpr std::int32_t CHARGE_STEP = 873;
// A repeated placed weapon fires every 500 ms; one set down by itself (the
// mines) leaves at 0.05 of a full launch.
constexpr std::int32_t REPEAT_INTERVAL_MS = 500;
constexpr std::int32_t REPEAT_SET_DOWN_POWER = 3276;

// The definition of the kind a block holds.
const WeaponDef& definition_of(const MatchState& match, std::uint32_t kind) {
    return match.setup.weapons[static_cast<std::size_t>(kind)];
}

}  // namespace

bool girder_target_fits(Worm& worm, MatchDelivery& delivery) {
    const WormBlock& block = worm.block;
    return girder_fits(delivery.context(), delivery.self(), block.target_handle,
                       static_cast<std::int16_t>(block.target_x >> 16),
                       static_cast<std::int16_t>(block.target_y >> 16));
}

std::int32_t aim_glyph(const WeaponDef& weapon) {
    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        switch (aimed_type(weapon)) {
        case AimedType::UZI:
            return 564;
        case AimedType::THROWN:
            switch (first_shot_of(weapon).sprite) {
            case 50:
                return 576;
            case 51:
                return 582;
            case 53:
                return 579;
            case 55:
                return 585;
            case 56:
                return 588;
            default:
                return 0;
            }
        case AimedType::BAZOOKA:
            return 525;
        case AimedType::MINIGUN:
            return 570;
        case AimedType::SHOTGUN:
            return 543;
        case AimedType::HANDGUN:
            return 558;
        case AimedType::HOMING_PIGEON:
            return 531;
        case AimedType::SHEEP_LAUNCHER:
            return 534;
        case AimedType::FLAME_THROWER:
            return 528;
        case AimedType::LONGBOW:
            return 516;
        case AimedType::MORTAR:
            return 685;
        case AimedType::HOMING_MISSILE:
            return 688;
        default:
            return 0;
        }
    case AimStyle::PLACED:
        if (placing_mode(weapon) == PlacingMode::SET_DOWN) {
            return 388;
        }

        if (placing_mode(weapon) != PlacingMode::DROPPED) {
            return 0;
        }

        switch (static_cast<std::uint16_t>(first_shot_of(weapon).sprite)) {
        case 74:
            return 337;
        case 78:
            return 334;
        case 153:
            return 343;
        case 162:
            return 346;
        case 163:
            return 355;
        case 164:
            return 340;
        case 166:
            return 352;
        case 173:
            return 349;
        default:
            return 0;
        }
    case AimStyle::TARGETED:
        return 412;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
        case InPlaceType::DRAGON_BALL:
        case InPlaceType::KAMIKAZE:
            return 409;
        case InPlaceType::BASEBALL_BAT:
            return 519;
        case InPlaceType::SUICIDE_BOMBER:
        case InPlaceType::UTILITY:
        case InPlaceType::EARTH_QUAKE:
        case InPlaceType::SCALES:
        case InPlaceType::JET_PACK:
        case InPlaceType::ARMAGEDDON:
            return 328;
        case InPlaceType::NINJA_ROPE:
            return 537;
        case InPlaceType::PNEUMATIC_DRILL:
            return 358;
        case InPlaceType::PROD:
            return 362;
        case InPlaceType::TELEPORT:
            return 418;
        case InPlaceType::BLOW_TORCH:
            return 143;
        case InPlaceType::SURRENDER:
            return 242;
        case InPlaceType::SKIP_GO:
            return 263;
        case InPlaceType::SELECT_WORM:
            return 266;
        case InPlaceType::NUCLEAR_BOMB:
            return 310;
        case InPlaceType::GIRDER:
            return 307;
        case InPlaceType::AXE:
            return 397;
        case InPlaceType::FREEZE:
            return 469;
        default:
            return 0;
        }
    default:
        return 0;
    }
}

namespace {

// The aim, kept in steps of 512: a signed
// 16-bit count of steps.
std::int32_t quantized_aim(std::int32_t aim) {
    const auto steps = static_cast<std::int32_t>(static_cast<std::uint32_t>(aim) << 7) >> 16;
    return Fixed::from_int(steps).raw() / 128;
}

// The aim of a weapon that only points in `steps` directions over the half
// turn, for the Blow Torch: the nearest of them, kept between `low` and
// `high`.
std::int32_t snapped_aim(std::int32_t aim, std::int32_t steps, std::int32_t low, std::int32_t high) {
    std::int32_t index = math::wrapping_add(math::wrapping_mul(steps, aim), 0x8000) >> 16;
    if (static_cast<std::uint32_t>(index - low) > static_cast<std::uint32_t>(high - low)) {
        index = index >= low ? high : low;
    }

    return Fixed::from_int(index).raw() / steps;
}

// The rope's swing setting (the ninja rope's options, third byte), which
// some aims follow.
std::int8_t rope_swing(const MatchState& match) {
    return static_cast<std::int8_t>(static_cast<std::uint32_t>(weapon_def(match.setup, Weapon::NINJA_ROPE).options) >>
                                    16);
}

// The aim limits of the Ninja Rope.
std::int32_t limit_for_rope_swing(std::int32_t aim, std::int8_t swing) {
    if (swing == 0) {
        aim = std::max(aim, 13107);
    } else if (swing == 1) {
        aim = std::max(aim, 0x8000);
    } else {
        aim = std::max(aim, 49152);
    }

    return std::min(aim, Fixed::ONE_RAW);
}

}  // namespace

// The weapon's status line (its name, fuse,
// bounce and count) clears the message board and shows; only the line's
// place in the queue is the simulation's.
void post_weapon_status(Worm& worm, MatchDelivery& delivery) {
    const WormBlock& block = worm.block;
    LineText text{.kind = LineTextKind::WEAPON_STATUS,
                  .id = static_cast<std::int32_t>(block.weapon),
                  .number = block.weapon_ammo,
                  // The fuse's byte plus one, a byte too: a fuse of 255 shows 0.
                  .fuse_seconds = static_cast<std::uint8_t>(static_cast<std::uint8_t>(block.fuse_setting) + 1U),
                  .bounce = block.bounce_setting != Bounce::LOW ? Bounce::HIGH : Bounce::LOW,
                  .parameter = block.count_setting};

    if (const WeaponDef* const weapon = weapon_in_hand(worm, delivery.context())) {
        const WeaponTraits traits = weapon_traits(*weapon);
        text.shown = (traits.shows_fuse != 0 ? SHOWS_FUSE : 0) | (traits.shows_bounce != 0 ? SHOWS_BOUNCE : 0) |
                     (traits.aims_at_target != 0 ? SHOWS_PARAMETER : 0);
    }

    const Payload words = encode(StatusLineWords{.line = {.team = static_cast<std::int32_t>(block.team),
                                                          .team_only = 1,
                                                          .clear = 1,
                                                          .text_key = 0,
                                                          .kind = MATCH_LINE},
                                                 .text = text});
    delivery.send(delivery.objects().root(), message(delivery, MessageId::STATUS_LINE, words, PAYLOAD_SIZE));
}

namespace {

// It (message SELECT_WEAPON): the worm takes weapon `kind`, unless its turn's
// shooting has begun. `announce` shows the weapon and readies its aim.
void select_weapon(Worm& worm, Weapon kind, bool announce, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const Rules rules = match.settings.rules();
    if (block.rope_flying != 0 && (!rules.flying_rope_allows_weapon_change() ||
                                   (rules.first_flying_rope_blocks_weapon_change() && block.rope_used == 0))) {
        return;
    }

    if (record_of(match, worm).turn_running != 0 || block.shots > 0 || block.turn_ending != 0) {
        return;
    }

    if (std::to_underlying(kind) < 0 || std::to_underlying(kind) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
        match.unported.note("message SELECT_WEAPON with a weapon past the table");
        return;
    }

    block.weapon = static_cast<std::uint32_t>(kind);
    block.weapon_ammo = available_ammo(match, block.team, kind);
    block.aim_shown = 0;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    if (weapon_traits(weapon).aims_at_target != 0 && block.weapon_ammo > 0 && block.count_setting > block.weapon_ammo) {
        block.count_setting = block.weapon_ammo;
    }

    block.shot_limit = weapon.shot_limit;

    switch (weapon.aim_style) {
    case AimStyle::NONE:
        return;
    case AimStyle::AIMED:
        if (!match.settings.aim_limits_off && aimed_type(weapon) == AimedType::LONGBOW) {
            block.aim_angle = std::clamp(block.aim_angle, 0x4000, 0xC000);
        }

        break;
    case AimStyle::IN_PLACE:
        if (in_place_type(weapon) == InPlaceType::BASEBALL_BAT && !match.settings.aim_limits_off) {
            block.aim_angle = std::clamp(block.aim_angle, 0x8000, 0xD999);
        }

        break;
    default:
        break;
    }

    if (block.has_turn == 0 || block.active == 0 || !announce) {
        return;
    }

    post_weapon_status(worm, delivery);
    const WormState state = state_of(worm);
    if (state != WormState::IDLE && state != WormState::IDLE_BLOCKED && state != WormState::AIMING) {
        return;
    }

    if (state == WormState::AIMING) {
        set_state(worm, WormState::IDLE, delivery);
    }

    // AimStyle::NONE returned above.
    switch (weapon.aim_style) {
    case AimStyle::AIMED:
    case AimStyle::PLACED:
    case AimStyle::TARGETED:
        set_state(worm, WormState::AIMING, delivery);
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
        case InPlaceType::BASEBALL_BAT:
        case InPlaceType::DRAGON_BALL:
        case InPlaceType::KAMIKAZE:
        case InPlaceType::SUICIDE_BOMBER:
        case InPlaceType::NINJA_ROPE:
        case InPlaceType::PNEUMATIC_DRILL:
        case InPlaceType::PROD:
        case InPlaceType::TELEPORT:
        case InPlaceType::BLOW_TORCH:
        case InPlaceType::SURRENDER:
        case InPlaceType::SKIP_GO:
        case InPlaceType::SELECT_WORM:
        case InPlaceType::NUCLEAR_BOMB:
        case InPlaceType::GIRDER:
        case InPlaceType::AXE:
        case InPlaceType::UTILITY:
        case InPlaceType::FREEZE:
        case InPlaceType::EARTH_QUAKE:
        case InPlaceType::SCALES:
        case InPlaceType::JET_PACK:
        case InPlaceType::ARMAGEDDON:
            set_state(worm, WormState::AIMING, delivery);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }

    record_worm_focus(match, worm);
    // The aim display fades.
    touch_handle(match, block.handle_slot);
    aim_toward(worm.shown, 0);
}

// The fuse setting's range (messages SET_FUSE): 1..5 seconds, or with the
// scheme's long fuses 1..9 (0..9 from rules 27 on).
struct FuseRange {
    std::int32_t low;
    std::int32_t high;
};

FuseRange fuse_range(const Settings& settings) {
    if (!settings.long_fuses) {
        return {1, 5};
    }

    return {settings.emulation_bucket < 27 ? 1 : 0, 9};
}

// It (message SET_FUSE): the fuse. -1 steps it on, wrapping, unless the
// scheme's long fuses (rules 27 on, except 31) keep the -1.
void set_fuse(Worm& worm, std::int32_t fuse, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        return;
    }

    WormBlock& block = worm.block;
    const Settings& settings = match.settings;
    std::int32_t length = 5;
    bool steps = true;
    if (settings.long_fuses && settings.emulation_bucket != 31) {
        if (settings.emulation_bucket >= 27) {
            steps = false;
        } else {
            length = 10;
        }
    }

    if (steps && fuse == -1) {
        fuse = math::wrapping_add(block.fuse_setting, 1) % length;
    }

    block.fuse_setting = fuse;

    if (weapon_traits(*weapon).shows_fuse != 0 && block.has_turn != 0) {
        post_weapon_status(worm, delivery);
    }
}

// It (message SET_BOUNCE): the bounce; BOUNCE_TOGGLE toggles it.
void set_bounce(Worm& worm, std::int32_t value, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        return;
    }

    WormBlock& block = worm.block;

    block.bounce_setting = value == BOUNCE_TOGGLE ? static_cast<Bounce>(std::to_underlying(block.bounce_setting) ^ 1)
                                                  : static_cast<Bounce>(value);

    if (weapon_traits(*weapon).shows_bounce != 0 && block.has_turn != 0) {
        post_weapon_status(worm, delivery);
    }
}

// The count setting's range (message SET_COUNT): 1..5, or 1..9 with the scheme's
// long fuses (1..10 from rules 27 on).
std::int32_t count_limit(const Settings& settings) {
    if (!settings.long_fuses) {
        return 5;
    }

    return settings.emulation_bucket >= 27 ? 10 : 9;
}

// It (message SET_COUNT): the count, at most the team's ammunition of the
// weapon; -1 steps it on, wrapping.
void set_count(Worm& worm, std::int32_t count, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        return;
    }

    WormBlock& block = worm.block;

    if (count == -1) {
        count = math::wrapping_add(block.count_setting, 1) % count_limit(match.settings);
    }

    block.count_setting = count;

    if (block.weapon_ammo > 0 && count > block.weapon_ammo) {
        block.count_setting = block.weapon_ammo;
    }

    if (weapon_traits(*weapon).aims_at_target != 0 && block.has_turn != 0) {
        post_weapon_status(worm, delivery);
    }
}

// Message SET_TARGET: the cursor's target, its two 16-bit halves
// in one word, with a direction (-1 or 1) and a handle.
void set_target(Worm& worm, const SetTarget& target, MatchState& match) {
    WormBlock& block = worm.block;
    if (block.has_turn == 0) {
        return;
    }

    const Rules rules = match.settings.rules();
    const std::int32_t direction = target.direction;
    const std::int32_t handle = target.handle;
    if (rules.target_message_checked()) {
        const std::int32_t lowest =
            !rules.burst_targets_handle_zero() || block.shot_limit <= 0 || block.shots <= 0 ? 1 : 0;
        if (math::wrapping_abs(direction) != 1 || handle < lowest || handle > 18) {
            return;
        }
    }

    block.target_x = Fixed::from_int(target.target_x).raw();
    block.target_y = Fixed::from_int(target.target_y).raw();
    block.target_direction = direction;
    block.target_handle = handle;

    // Before the last shot the worm is looked at.
    if (block.shots == math::wrapping_sub(block.shot_limit, 1)) {
        record_worm_focus(match, worm);
    }
}

constexpr std::int32_t WEAPON_SOUND_PRIORITY = 3;
constexpr std::int32_t INCOMING_PRIORITY = 5;
// Above this height (-10000 pixels, 16.16) a worm is heard from its target.
constexpr std::int32_t FAR_ABOVE = -655360000;

// The cursor's target, as a sound's place.
SoundSource target_point(const WormBlock& block) {
    return {.from = Heard::POINT,
            .x = Fixed::from_raw(block.target_x),
            .y = Fixed::from_raw(block.target_y),
            .object = NO_OBJECT};
}

// The sound an aimed weapon makes powering up or down: the thrown weapons'
// or the launchers'; the others make none.
std::optional<ids::Sound> powering_sound(const WeaponDef& weapon, ids::EffectSample thrown,
                                         ids::EffectSample launched) {
    switch (aimed_type(weapon)) {
    case AimedType::THROWN:
        return thrown;
    case AimedType::BAZOOKA:
    case AimedType::HOMING_PIGEON:
    case AimedType::MORTAR:
    case AimedType::HOMING_MISSILE:
        return launched;
    default:
        return std::nullopt;
    }
}

// The fire effect's sounds, queued at the worm unless they
// loop in its ACTION slot.
void aimed_shot_sound(Worm& worm, const WeaponDef& weapon, MatchDelivery& delivery) {
    const auto queue = [&](ids::Sound sound) {
        queue_sound_at(delivery, worm.entity.block, sound, WEAPON_SOUND_PRIORITY);
    };

    switch (aimed_type(weapon)) {
    case AimedType::UZI:
        restart_action(worm, delivery, ids::EffectSample::UZI_FIRE, true, true);
        return;
    case AimedType::THROWN:
        queue(ids::EffectSample::THROW_RELEASE);
        stop_action(delivery);
        return;
    case AimedType::BAZOOKA:
    case AimedType::HOMING_PIGEON:
    case AimedType::MORTAR:
    case AimedType::HOMING_MISSILE:
        queue(ids::EffectSample::ROCKET_RELEASE);
        stop_action(delivery);
        return;
    case AimedType::MINIGUN:
        restart_action(worm, delivery, ids::EffectSample::MINIGUN_FIRE, true, true);
        return;
    case AimedType::SHOTGUN:
        queue(ids::EffectSample::SHOTGUN_FIRE);
        return;
    case AimedType::HANDGUN:
        queue(ids::EffectSample::HANDGUN_FIRE);
        return;
    case AimedType::LONGBOW:
        queue(ids::EffectSample::LONGBOW_RELEASE);
        stop_action(delivery);
        return;
    default:
        return;
    }
}

void in_place_shot_sound(Worm& worm, const WeaponDef& weapon, MatchDelivery& delivery) {
    const auto queue = [&](ids::Sound sound) {
        queue_sound_at(delivery, worm.entity.block, sound, WEAPON_SOUND_PRIORITY);
    };

    switch (in_place_type(weapon)) {
    case InPlaceType::BASEBALL_BAT:
        queue(ids::EffectSample::BASEBALL_BAT_RELEASE);
        return;
    case InPlaceType::DRAGON_BALL:
        queue(table_sound(weapon.options).sound);
        return;
    case InPlaceType::KAMIKAZE:
        queue(table_sound(weapon_settings<KamikazeSettings>(weapon).sound).sound);
        return;
    case InPlaceType::TELEPORT:
        if (worm.block.placement_owed == 0) {
            queue(ids::EffectSample::TELEPORT);
        }

        return;
    case InPlaceType::BLOW_TORCH:
        restart_action(worm, delivery, ids::EffectSample::BLOW_TORCH, true, true);
        return;
    default:
        return;
    }
}

// The worm's voice as a targeted shot starts: a match draw picks INCOMING
// (priority 5) or ORDERS.
void say_targeted_line(const Worm& worm, MatchDelivery& delivery) {
    const bool incoming = (draw_match_random(delivery.context()) & 0x10000) != 0;
    queue_sound_at(delivery, worm.entity.block,
                   team_line(worm, incoming ? ids::SpeechCategory::INCOMING : ids::SpeechCategory::ORDERS),
                   incoming ? INCOMING_PRIORITY : WEAPON_SOUND_PRIORITY);
}

void shot_sound(Worm& worm, const WeaponDef& weapon, MatchDelivery& delivery) {
    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        aimed_shot_sound(worm, weapon, delivery);
        return;
    case AimStyle::PLACED:
        // The team laughs at the first of a burst.
        if (worm.block.repeat_count == 0 || worm.block.repeat_number == 1) {
            queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::LAUGH),
                           WEAPON_SOUND_PRIORITY);
        }

        return;
    case AimStyle::IN_PLACE:
        in_place_shot_sound(worm, weapon, delivery);
        return;
    default:
        return;
    }
}

// The fire key from standing or aiming: the turn's shot starts, if the
// weapon may fire.
void fire_from_aim(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const Rules rules = match.settings.rules();
    // The walking keys held turn the worm as it fires.
    std::int32_t direction = 0;

    if (rules.fire_turns_worm() && block.facing_locked == 0) {
        direction =
            math::wrapping_sub(static_cast<std::int32_t>(block.right_held), static_cast<std::int32_t>(block.left_held));
    }

    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr || block.active == 0 || record_of(match, worm).turn_running != 0) {
        if (!rules.refused_shot_keeps_facing() && direction != 0) {
            block.facing = direction;
        }

        return;
    }

    if (!turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
        return;
    }

    enum class Next {
        FIRE,
        NEEDS_TARGET,
        REFUSED
    };
    Next next = Next::FIRE;

    switch (weapon->aim_style) {
    case AimStyle::AIMED:
        if (firing_mode(*weapon) == FiringMode::CHARGED && first_shot_of(*weapon).flight == Flight::HOMING) {
            next = Next::NEEDS_TARGET;
        }

        break;
    case AimStyle::PLACED:
        if (placing_mode(*weapon) == PlacingMode::DROPPED && first_shot_of(*weapon).flight == Flight::HOMING) {
            next = Next::NEEDS_TARGET;
        }

        break;
    case AimStyle::TARGETED:
        next = Next::NEEDS_TARGET;
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(*weapon)) {
        case InPlaceType::NINJA_ROPE:
            // The rope shoots out at once, without a shot of the turn.
            if (direction != 0) {
                block.facing = direction;
            }

            block.weapon_power = {};
            block.burst_shots = 1;
            block.burst_length = 1;
            mark_turn_ready(match);
            set_state(worm, WormState::SHOOTING_ROPE, delivery);
            return;
        case InPlaceType::BUNGEE:
        case InPlaceType::PARACHUTE:
            next = Next::REFUSED;
            break;
        case InPlaceType::TELEPORT:
            // The target moves to where the worm fits; nowhere refuses the
            // shot with a sound.
            if (rules.teleport_target_needs_clearance()) {
                const auto clearance = find_clearance(match, delivery.self(), Fixed::from_raw(block.target_x),
                                                      Fixed::from_raw(block.target_y));
                if (!clearance) {
                    warning_beep(delivery, target_point(block));
                    next = Next::REFUSED;
                    break;
                }

                block.target_x = clearance->x.raw();
                block.target_y = clearance->y.raw();
            }

            next = Next::NEEDS_TARGET;
            break;
        case InPlaceType::GIRDER:
            // From rules 33 a girder without a handle needs no place; below
            // rules -1 any place does.
            if (rules.handleless_girder_needs_no_place() && block.target_handle == 0) {
                break;
            }

            if (!rules.girder_target_must_fit() || girder_target_fits(worm, delivery)) {
                next = Next::NEEDS_TARGET;
                break;
            }

            // No place for it: a beep at the target.
            warning_beep(delivery, target_point(block));
            next = Next::REFUSED;
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }

    if (next == Next::NEEDS_TARGET) {
        // Without a target (from rules 259) the shot is refused with a beep.
        if (rules.targetless_shot_beeps() && block.target_direction == 0) {
            warning_beep(delivery, target_point(block));
            next = Next::REFUSED;
        } else {
            next = Next::FIRE;
        }
    }

    if (next == Next::REFUSED) {
        if (!rules.refused_shot_keeps_facing() && direction != 0) {
            block.facing = direction;
        }

        return;
    }

    const WormState state = state_of(worm);
    if (state != WormState::AIMING && (state != WormState::AWAITING_SPAWN || !rules.placing_worm_fires_again())) {
        set_state(worm, WormState::AIMING, delivery);
    }

    ++block.shots;

    // The worm is looked at, unless it picks a point or lays a
    // bridge.
    if (weapon->aim_style != AimStyle::TARGETED && weapon_kind(block.weapon) != Weapon::BRIDGEKIT) {
        record_worm_focus(match, worm);
    }

    block.weapon_power = {};
    block.burst_shots = 1;
    block.burst_length = 1;
    mark_turn_ready(match);

    switch (weapon->aim_style) {
    case AimStyle::AIMED:
        switch (firing_mode(*weapon)) {
        case FiringMode::STREAM:
        case FiringMode::GUNFIRE:
            block.burst_length = weapon->parameter;
            set_state(worm, WormState::FIRING, delivery);
            break;
        case FiringMode::CHARGED: {
            // The worm's voice, a match draw picking the line.
            const bool fire_line = (draw_match_random(match) & 0x10000) != 0;
            restart_voice(worm, delivery,
                          team_line(worm, fire_line ? ids::SpeechCategory::FIRE : ids::SpeechCategory::WATCH_THIS),
                          UNIT_SOUND, WORM_VOICE_PRIORITY);

            if (const std::int32_t power = weapon_settings<LaunchSettings>(*weapon).shots.fixed_power_percent;
                power != 0) {
                block.weapon_power = Fixed::from_raw(Fixed::from_int(power).raw() / 100);
                set_state(worm, WormState::FIRING, delivery);
            } else {
                set_state(worm, WormState::CHARGING, delivery);
            }

            break;
        }
        case FiringMode::FIXED_SPEED:
            set_state(worm, WormState::FIRING, delivery);
            break;
        default:
            break;
        }

        // The weapon's own sound as it powers up.
        if (const auto sound =
                powering_sound(*weapon, ids::EffectSample::THROW_POWERUP, ids::EffectSample::ROCKET_POWERUP)) {
            restart_action(worm, delivery, *sound);
        }

        break;
    case AimStyle::PLACED:
        if (placed_type(*weapon) != PlacedType::SINGLE) {
            block.burst_length = block.count_setting;
        }

        switch (placing_mode(*weapon)) {
        case PlacingMode::SET_DOWN:
        case PlacingMode::TIMED_CHARGE:
            block.weapon_power = Fixed::from_raw(3276);
            set_state(worm, WormState::FIRING, delivery);
            break;
        case PlacingMode::DROPPED:
            block.weapon_power = Fixed::from_raw(
                Fixed::from_int(weapon_settings<LaunchSettings>(*weapon).shots.fixed_power_percent).raw() / 100);
            set_state(worm, WormState::FIRING, delivery);
            break;
        default:
            break;
        }

        break;
    case AimStyle::TARGETED:
        set_state(worm, WormState::FIRING, delivery);
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(*weapon)) {
        case InPlaceType::FIRE_PUNCH:
        case InPlaceType::BASEBALL_BAT:
        case InPlaceType::DRAGON_BALL:
        case InPlaceType::KAMIKAZE:
        case InPlaceType::SUICIDE_BOMBER:
        case InPlaceType::PNEUMATIC_DRILL:
        case InPlaceType::PROD:
        case InPlaceType::BLOW_TORCH:
        case InPlaceType::SURRENDER:
        case InPlaceType::SKIP_GO:
        case InPlaceType::SELECT_WORM:
        case InPlaceType::NUCLEAR_BOMB:
        case InPlaceType::GIRDER:
        case InPlaceType::AXE:
        case InPlaceType::UTILITY:
        case InPlaceType::FREEZE:
        case InPlaceType::EARTH_QUAKE:
        case InPlaceType::SCALES:
        case InPlaceType::JET_PACK:
        case InPlaceType::ARMAGEDDON:
            set_state(worm, WormState::FIRING, delivery);
            break;
        case InPlaceType::TELEPORT:
            // A worm waiting to be placed fires it as a later shot.
            set_state(worm,
                      rules.placing_worm_fires_again() && state_of(worm) == WormState::AWAITING_SPAWN
                          ? WormState::FIRING_AGAIN
                          : WormState::FIRING,
                      delivery);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }

    if (direction != 0) {
        block.facing = direction;
    }
}

// Message FIRE: the fire key.
void fire_key(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const WormState state = state_of(worm);
    if (state == WormState::PNEUMATIC_DRILL || state == WormState::BLOW_TORCH) {
        set_state(worm, WormState::IDLE, delivery);
        return;
    }

    if (state == WormState::KNOCKED) {
        const WormBlock& block = worm.block;

        // Flung off the rope, it is thrown again where it last flew.
        if (block.rope_used != 0 && block.rope_flying == 0 && block.ropes_left != 0) {
            throw_rope(worm, block.rope_angle, delivery);
        }

        return;
    }

    // From rules 487 the key does nothing while the turn's retreat runs (the
    // manager's round query, its word 5).
    if (match.settings.rules().retreat_ignores_fire_key() &&
        turn_policy(match).teams().retreat_runs(match, match.objects.get<Manager>(match.objects.root()).turn,
                                                worm.block.team)) {
        return;
    }

    switch (state) {
    case WormState::AWAITING_SPAWN:
    case WormState::IDLE:
    case WormState::WALKING:
    case WormState::AIMING:
    case WormState::IDLE_BLOCKED:
        fire_from_aim(worm, delivery);
        return;
    case WormState::JUMP_WIND_UP:
    case WormState::JUMPING:
    case WormState::LANDING:
    case WormState::FALLING:
    case WormState::STUCK:
        fire_in_air(worm, delivery);
        return;
    case WormState::JET_PACK:
    case WormState::NINJA_ROPE:
    case WormState::BUNGEE:
    case WormState::PARACHUTE:
        fire_while_hanging(worm, delivery);
        return;
    default:
        return;
    }
}

// Message FIRE_RELEASED: letting go of the fire key fires a charged shot.
void release_key(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon != nullptr && worm.block.active != 0 && weapon->aim_style == AimStyle::AIMED &&
        state_of(worm) == WormState::CHARGING) {
        set_state(worm, WormState::FIRING, delivery);
    }
}

// After a shot of a repeated placed weapon (the Mad Cow), the worm fires the
// rest of the burst by itself, every 500 ms.
void start_repeats(Worm& worm, MatchState& match) {
    WormBlock& block = worm.block;
    if (block.weapon == 0) {
        return;
    }

    const WeaponDef& weapon = definition_of(match, block.weapon);
    if (weapon.aim_style != AimStyle::PLACED || placed_type(weapon) == PlacedType::SINGLE) {
        return;
    }

    block.repeat_count = static_cast<std::uint32_t>(block.count_setting);
    block.repeat_number = 2;
    block.repeat_delay_ms = REPEAT_INTERVAL_MS;
    block.repeat_weapon = weapon_kind(block.weapon);

    if (match.settings.rules().repeat_marks_turn_running()) {
        record_of(match, worm).turn_running = 1;
    }
}

// The Flame Thrower's flame starts 3 pixels ahead of the worm and steps at
// most 8 pixels further along the aim.
constexpr std::int32_t FLAME_AHEAD = 0x30000;
constexpr std::int32_t FLAME_REACH = 8;

}  // namespace

LaunchAim launch_aim(Worm& worm, const WeaponDef& weapon, MatchState& match) {
    const EntityBlock& entity = worm.entity.block;
    const WormBlock& block = worm.block;
    LaunchAim result{.x = entity.x, .y = entity.y, .dx = {}, .dy = {}};
    const auto along = [&](std::int32_t angle) {
        result.dx = math::sine(math::Angle{static_cast<std::uint16_t>(angle)});
        result.dy = math::cosine(math::Angle{static_cast<std::uint16_t>(angle)});
    };
    // The aim's angle turned to face the worm's way.
    const auto facing_angle = [&] {
        return block.facing < 0 ? math::wrapping_sub(0x20000, block.aim_angle) : block.aim_angle;
    };

    switch (weapon.aim_style) {
    case AimStyle::AIMED: {
        std::int32_t angle = facing_angle();
        const std::int32_t wobble = static_cast<std::int32_t>(draw_match_random(match) & 0xFFFF) - 0x8000;

        if (firing_mode(weapon) == FiringMode::GUNFIRE) {
            angle = math::wrapping_add(
                angle, math::wrapping_mul(wobble, weapon_settings<GunSettings>(weapon).wobble_degrees) / 360);
        }

        along(angle / 2);

        switch (aimed_type(weapon)) {
        case AimedType::BAZOOKA:
        case AimedType::HOMING_PIGEON:
            result.x += Fixed::from_raw(math::wrapping_mul(result.dx.raw(), 14));
            result.y += Fixed::from_raw(math::wrapping_mul(result.dy.raw(), 14));
            break;
        case AimedType::FLAME_THROWER: {
            // From 3 pixels ahead the flame steps along the aim, at most 8
            // pixels, to the first landscape pixel.
            result.x += Fixed::from_raw(math::wrapping_mul(block.facing, FLAME_AHEAD));
            std::int32_t steps = 0;
            while (steps < FLAME_REACH &&
                   !landscape_solid(
                       match, math::wrapping_add(math::wrapping_mul(result.dx.raw(), steps), result.x.raw()) >> 16,
                       math::wrapping_add(math::wrapping_mul(result.dy.raw(), steps), result.y.raw()) >> 16)) {
                ++steps;
            }

            result.x += Fixed::from_raw(math::wrapping_mul(result.dx.raw(), steps));
            result.y += Fixed::from_raw(math::wrapping_mul(result.dy.raw(), steps));
            break;
        }
        case AimedType::LONGBOW:
            result.x += Fixed::from_raw(math::wrapping_mul(result.dx.raw(), 6));
            result.y += Fixed::from_raw(math::wrapping_mul(result.dy.raw(), 6));
            break;
        case AimedType::MORTAR:
        case AimedType::HOMING_MISSILE:
            if (match.settings.rules().launch_ahead_of_worm()) {
                result.x += Fixed::from_raw(math::wrapping_mul(result.dx.raw(), 14));
                result.y += Fixed::from_raw(math::wrapping_mul(result.dy.raw(), 14));
            }

            break;
        default:
            break;
        }

        return result;
    }
    case AimStyle::PLACED:
        // Dropped ahead of the worm, 0.8 of a quarter turn down.
        along((block.facing < 0 ? 0x13334 : 0xCCCC) / 2);
        return result;
    case AimStyle::TARGETED:
        result.dx = Fixed::from_raw(math::wrapping_mul(block.target_direction, Fixed::ONE_RAW));
        return result;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::DRAGON_BALL:
            // From 4 pixels ahead and 3 up, straight ahead.
            result.x += Fixed::from_raw(math::wrapping_mul(block.facing, 0x40000));
            result.y -= Fixed::from_int(3);
            result.dx = Fixed::from_raw(math::wrapping_mul(block.facing, Fixed::ONE_RAW));
            return result;
        case InPlaceType::BASEBALL_BAT:
        case InPlaceType::KAMIKAZE:
        case InPlaceType::NINJA_ROPE:
            along(facing_angle() / 2);
            return result;
        case InPlaceType::BLOW_TORCH:
            if (match.settings.rules().blow_torch_aims_in_steps()) {
                // A third of the aim around the level, to whole steps of 256.
                const std::int32_t angle =
                    (math::wrapping_sub(math::wrapping_mul(block.aim_angle, 2), 0x10000) / 3 + 0x4000) & ~0xFF;
                along(angle);

                if (block.facing < 0) {
                    result.dx = -result.dx;
                }
            } else {
                along(facing_angle() / 2);
            }

            return result;
        default:
            return result;
        }
    default:
        return result;
    }
}

bool fire(Worm& worm, MatchDelivery& delivery) {
    const WeaponDef& weapon = definition_of(delivery.context(), worm.block.weapon);
    return fire_from(worm, launch_aim(worm, weapon, delivery.context()), delivery);
}

bool fire_from(Worm& worm, const LaunchAim& aimed, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);

    const bool repeat_shot = block.repeat_count != 0 && block.burst_shots > 1;
    if (!turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon), repeat_shot)) {
        return false;
    }

    // The camera's boxes are cleared when the burst's shots so far reach its
    // length.
    if (block.burst_shots == block.burst_length) {
        reset_focus(delivery, ALL_FOCUS_REASONS);
    }

    LaunchParams launch{};
    launch.team = static_cast<std::int32_t>(block.team);
    launch.worm = static_cast<std::int32_t>(block.slot);
    launch.x = aimed.x;
    launch.y = aimed.y;
    launch.target_x = Fixed::from_raw(block.target_x);
    launch.target_y = Fixed::from_raw(block.target_y);
    const auto scaled = [](Fixed d, std::int32_t factor) {
        return Fixed::from_raw(math::wrapping_mul(d.raw(), factor));
    };

    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        switch (firing_mode(weapon)) {
        case FiringMode::STREAM:
            launch.speed_x = scaled(aimed.dx, 24);
            launch.speed_y = scaled(aimed.dy, 24);
            break;
        case FiringMode::GUNFIRE:
            launch.speed_x = aimed.dx;
            launch.speed_y = aimed.dy;
            break;
        case FiringMode::CHARGED:
            launch.speed_x = scaled(block.weapon_power * aimed.dx, 24);
            launch.speed_y = scaled(block.weapon_power * aimed.dy, 24);
            break;
        case FiringMode::FIXED_SPEED:
            launch.speed_x = scaled(aimed.dx, 20);
            launch.speed_y = scaled(aimed.dy, 20);
            break;
        default:
            break;
        }

        break;
    case AimStyle::PLACED:
        launch.speed_x = scaled(block.weapon_power * aimed.dx, 24);
        launch.speed_y = scaled(block.weapon_power * aimed.dy, 24);

        if (state_of(worm) == WormState::JUMPING) {
            launch.speed_y += worm.entity.block.speed_y;
        }

        break;
    case AimStyle::TARGETED:
        launch.speed_x = aimed.dx;
        launch.speed_y = aimed.dy;
        break;
    case AimStyle::IN_PLACE:
        if (in_place_type(weapon) >= InPlaceType::FIRE_PUNCH && in_place_type(weapon) <= InPlaceType::ARMAGEDDON) {
            launch.speed_x = aimed.dx;
            launch.speed_y = aimed.dy;
        }

        break;
    default:
        break;
    }

    if (block.bounce_setting == Bounce::LOW) {
        launch.bounce = 30;
    } else if (block.bounce_setting == Bounce::HIGH) {
        launch.bounce = 60;
    }

    // A fuse setting in range (0..4, 0..9 with long fuses, from -1 under rules
    // 27 on) times the shot's fuse; the shot's own fuse may override it.
    {
        const Settings& settings = match.settings;
        const std::int32_t lowest = settings.long_fuses && settings.emulation_bucket >= 27 ? -1 : 0;
        const std::int32_t past = settings.long_fuses ? 10 : 5;
        if (static_cast<std::uint32_t>(block.fuse_setting - lowest) < static_cast<std::uint32_t>(past - lowest)) {
            launch.fuse_ms = math::wrapping_mul(1000, math::wrapping_add(block.fuse_setting, 1));
        }
    }

    if ((weapon_kind(block.weapon) == Weapon::GIRDER || weapon_kind(block.weapon) == Weapon::BRIDGEKIT) &&
        block.target_handle == 0) {
        block.shots = block.shot_limit;
    }

    send_manager(delivery, WeaponUsed{.team = launch.team,
                                      .worm = launch.worm,
                                      .shots = block.shots,
                                      .shot_limit = block.shot_limit,
                                      .burst_shots = block.burst_shots,
                                      .burst_length = block.burst_length,
                                      .repeats_pending = block.repeat_count != 0 ? 1 : 0,
                                      .weapon = weapon_kind(block.weapon)});
    WormRecord& record = record_of(match, worm);
    const Weapon kind = weapon_kind(block.weapon);
    if (super_weapon(kind, match.setup.select_worm_super != 0)) {
        ++record.use_counts[4];
    }

    if (utility(kind)) {
        ++record.use_counts[3];
    }

    if (weapon_stat_group_a(kind)) {
        ++record.use_counts[2];
    }

    if (weapon_stat_group_b(kind)) {
        ++record.use_counts[1];
    }

    if (weapon.aim_style == AimStyle::AIMED &&
        (aimed_type(weapon) == AimedType::UZI || aimed_type(weapon) == AimedType::MINIGUN ||
         aimed_type(weapon) == AimedType::SHOTGUN || aimed_type(weapon) == AimedType::HANDGUN)) {
        // The spent case flies out.
        delivery.emit(CaseEjected{.x = worm.entity.block.x,
                                  .y = worm.entity.block.y,
                                  .facing = worm.block.facing,
                                  .shotgun = aimed_type(weapon) == AimedType::SHOTGUN,
                                  .gravity = felt_gravity(match),
                                  .secondary_random = match.data.random.secondary_random});
        draw_secondary_random(match);
        draw_secondary_random(match);
    }

    // The camera is drawing.
    shot_sound(worm, weapon, delivery);
    // What the shot spawns, the worm out of the targets meanwhile.
    worm.entity.block.targetable = 0;
    launch_shot(delivery, weapon, launch);
    worm.entity.block.targetable = 1;
    return true;
}

namespace {

// What every weapon used in flight starts with: one more shot of the turn,
// a burst of one.
void start_shot_in_flight(WormBlock& block) {
    ++block.shots;
    block.aim_shown = 0;
    block.burst_shots = 1;
    block.burst_length = 1;
}

}  // namespace

void drop_charged_shot(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    start_shot_in_flight(block);
    // The worm's own speed is the launch: its direction, and a 24th of its
    // length as the power; slower than 0.01 it falls straight down.
    const EntityBlock& entity = worm.entity.block;
    Fixed dx = entity.speed_x;
    Fixed dy = entity.speed_y;
    block.weapon_power = Fixed::from_raw(math::normalize(dx, dy, match.settings.logic_version).raw() / 24);

    if (block.weapon_power.raw() < 655) {
        dx = {};
        dy = Fixed::from_int(1);
    }

    LaunchAim aimed{.x = entity.x, .y = entity.y, .dx = dx, .dy = dy};

    switch (aimed_type(weapon)) {
    case AimedType::BAZOOKA:
    case AimedType::HOMING_PIGEON:
    case AimedType::MORTAR:
    case AimedType::HOMING_MISSILE:
        // A launcher's shot leaves 14 pixels along the way.
        aimed.x += Fixed::from_raw(math::wrapping_mul(14, dx.raw()));
        aimed.y += Fixed::from_raw(math::wrapping_mul(14, dy.raw()));
        break;
    default:
        break;
    }

    if (!fire_from(worm, aimed, delivery)) {
        --block.shots;
        return;
    }

    weapon_put_away(worm, delivery);
}

bool drop_placed_weapon(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    const bool burst = placed_type(weapon) != PlacedType::SINGLE;
    const bool past_limit = match.settings.drops_past_shot_limit;
    if (match.settings.rules().burst_stops_at_shot_limit() && burst && !past_limit && block.shots >= block.shot_limit) {
        return false;
    }

    start_shot_in_flight(block);
    block.weapon_power = {};

    if (burst) {
        if (!past_limit && block.shots > block.shot_limit) {
            return false;
        }

        block.burst_length = block.count_setting;
    }

    switch (placing_mode(weapon)) {
    case PlacingMode::SET_DOWN:
    case PlacingMode::TIMED_CHARGE:
        block.weapon_power = Fixed::from_raw(3276);
        break;
    case PlacingMode::DROPPED:
        block.weapon_power = Fixed::from_raw(
            Fixed::from_int(weapon_settings<LaunchSettings>(weapon).shots.fixed_power_percent).raw() / 100);
        break;
    default:
        break;
    }

    if (!fire(worm, delivery)) {
        --block.shots;
        return false;
    }

    start_repeats(worm, match);

    if (block.burst_length == 1) {
        weapon_put_away(worm, delivery);
    }

    return true;
}

void fire_targeted_in_flight(Worm& worm, MatchDelivery& delivery) {
    start_shot_in_flight(worm.block);
    worm.block.weapon_power = {};
    if (!fire(worm, delivery)) {
        --worm.block.shots;
        return;
    }

    weapon_put_away(worm, delivery);
}

void use_in_place_in_flight(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (!turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
        return;
    }

    const WeaponDef& weapon = definition_of(match, block.weapon);
    start_shot_in_flight(block);
    block.weapon_power = {};

    // The Dragon Ball from a jump plays its own sprite. Some say their line,
    // or sound, from where the worm is.
    switch (in_place_type(weapon)) {
    case InPlaceType::FIRE_PUNCH:
        queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::DRAGON_PUNCH),
                       WEAPON_SOUND_PRIORITY);
        break;
    case InPlaceType::DRAGON_BALL:
        if (state_of(worm) == WormState::JUMPING) {
            reset_animation(worm.animation);
            queue_animation(worm.animation, 384, match);
        }

        queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::FIRE_BALL),
                       WEAPON_SOUND_PRIORITY);
        break;
    case InPlaceType::KAMIKAZE:
    case InPlaceType::SUICIDE_BOMBER:
        queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::KAMIKAZE),
                       WEAPON_SOUND_PRIORITY);
        break;
    case InPlaceType::TELEPORT:
        queue_sound_at(delivery, worm.entity.block, ids::EffectSample::COMMUNICATOR, WEAPON_SOUND_PRIORITY);
        break;
    default:
        break;
    }

    // The camera: drawing. The Surrender and the Skip Go keep the weapon out
    // from logic version 101.
    const bool keeps_weapon =
        (in_place_type(weapon) == InPlaceType::SURRENDER || in_place_type(weapon) == InPlaceType::SKIP_GO) &&
        match.settings.rules().surrender_and_skip_go_keep_weapon();
    const WormState before = state_of(worm);
    static_cast<void>(fire(worm, delivery));

    if (!keeps_weapon && state_of(worm) == before && block.shots == block.shot_limit) {
        weapon_put_away(worm, delivery);
    }
}

void mark_turn_ready(MatchState& match) {
    TurnSync& sync = match.transient.sync;
    if (sync.replaying != 0) {
        return;
    }

    sync.snapshot_taken = 0;
    sync.ready = 1;
}

std::int32_t limit_rope_aim(std::int32_t aim, const MatchState& match) {
    return limit_for_rope_swing(aim, rope_swing(match));
}

const WeaponDef* weapon_in_hand(const Worm& worm, const MatchState& match) {
    if (worm.block.weapon == 0 || worm.block.weapon >= WEAPON_COUNT) {
        return nullptr;
    }

    return &definition_of(match, worm.block.weapon);
}

bool receive_weapon_message(Worm& worm, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    // The worm a weapon message names, while no shot of its own is pending.
    const auto names_this_worm = [&block](std::int32_t named) {
        return named == static_cast<std::int32_t>(block.slot) && block.repeat_count == 0;
    };

    switch (message.id) {
    case MessageId::FIRE:
        fire_key(worm, delivery);
        return true;
    case MessageId::FIRE_RELEASED:
        release_key(worm, delivery);
        return true;
    case MessageId::SET_FUSE: {
        const auto setting = decode<SetFuse>(message);
        if (!names_this_worm(setting.worm)) {
            return true;
        }

        const Settings& settings = match.settings;
        std::int32_t fuse = setting.value;

        // The fuse is in seconds less one: from range.low - 1 to range.high - 1
        // (the command's value is any word; WA.exe's sub and add wrap).
        if (settings.rules().weapon_settings_checked()) {
            const FuseRange range = fuse_range(settings);
            if (static_cast<std::uint32_t>(math::wrapping_add(math::wrapping_sub(fuse, range.low), 1)) >
                static_cast<std::uint32_t>(range.high - range.low)) {
                return true;
            }
        }

        if (fuse == -1 && settings.emulation_bucket >= 32) {
            fuse = 0xFF;
        }

        set_fuse(worm, fuse, delivery);
        return true;
    }
    case MessageId::SET_COUNT: {
        const auto setting = decode<SetCount>(message);
        if (!names_this_worm(setting.worm)) {
            return true;
        }

        const std::int32_t count = setting.value;

        if (match.settings.rules().weapon_settings_checked() &&
            static_cast<std::uint32_t>(math::wrapping_sub(count, 1)) >
                static_cast<std::uint32_t>(count_limit(match.settings) - 1)) {
            return true;
        }

        set_count(worm, count, delivery);
        return true;
    }
    case MessageId::SET_BOUNCE: {
        const auto setting = decode<SetBounce>(message);
        if (names_this_worm(setting.worm)) {
            set_bounce(worm, setting.value, delivery);
        }

        return true;
    }
    case MessageId::SET_TARGET: {
        const auto target = decode<SetTarget>(message);
        if (names_this_worm(target.worm)) {
            set_target(worm, target, match);
        }

        return true;
    }
    case MessageId::SELECT_WEAPON: {
        const auto choice = decode<SelectWeapon>(message);
        if (names_this_worm(choice.worm)) {
            select_weapon(worm, choice.weapon, choice.announce != 0, delivery);
        }

        return true;
    }
    default:
        return false;
    }
}

void aim(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.active == 0) {
        return;
    }

    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        return;
    }

    // The keys lower and raise the aim's number (0 the aim straight down,
    // 0x10000 straight up); facing left, they swap.
    const bool facing_right = block.facing_right != 0;
    const bool turn_down = facing_right ? block.up_held != 0 : block.down_held != 0;
    const bool turn_up = facing_right ? block.down_held != 0 : block.up_held != 0;
    std::uint32_t& down_cooldown = facing_right ? block.aim_up_cooldown : block.aim_down_cooldown;
    std::uint32_t& up_cooldown = facing_right ? block.aim_down_cooldown : block.aim_up_cooldown;
    const auto take_aim = [&] {
        if (record_of(match, worm).turn_running == 0 && state_of(worm) != WormState::AIMING) {
            set_state(worm, WormState::AIMING, delivery);
        }
    };
    const auto turn = [&] {
        if (turn_down) {
            block.aim_angle = math::wrapping_sub(block.aim_angle, 512);
        }

        if (turn_up) {
            block.aim_angle = math::wrapping_add(block.aim_angle, 512);
        }
    };

    switch (weapon->aim_style) {
    case AimStyle::NONE:
    case AimStyle::TARGETED:
        return;
    case AimStyle::AIMED:
        take_aim();
        turn();

        if (aimed_type(*weapon) == AimedType::LONGBOW) {
            block.aim_angle = std::clamp(block.aim_angle, 0x4000, 0xC000);
        }

        break;
    case AimStyle::PLACED:
        if (state_of(worm) != WormState::AIMING) {
            set_state(worm, WormState::AIMING, delivery);
        }

        return;
    case AimStyle::IN_PLACE:
        switch (in_place_type(*weapon)) {
        case InPlaceType::BASEBALL_BAT:
            take_aim();
            turn();
            block.aim_angle = std::clamp(block.aim_angle, 0x8000, 55705);
            break;
        case InPlaceType::KAMIKAZE:
            // Four directions, a turn at a time, with a cooldown.
            take_aim();

            if (turn_down && down_cooldown == 0) {
                down_cooldown = 16;
                block.aim_angle = math::wrapping_sub(block.aim_angle, 0x4000);
            } else if (turn_up && up_cooldown == 0) {
                up_cooldown = 16;
                block.aim_angle = math::wrapping_add(block.aim_angle, 0x4000);
            }

            block.aim_angle =
                static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(math::wrapping_add(math::wrapping_mul(4, block.aim_angle), 0x8000) >> 16)
                    << 16) /
                4;
            break;
        case InPlaceType::NINJA_ROPE:
            take_aim();
            turn();
            block.aim_angle = limit_for_rope_swing(block.aim_angle, rope_swing(match));
            break;
        case InPlaceType::BLOW_TORCH:
            take_aim();

            if (!match.settings.rules().blow_torch_aims_in_steps()) {
                if (turn_down && down_cooldown == 0) {
                    down_cooldown = 16;
                    block.aim_angle = math::wrapping_sub(block.aim_angle, 10922);
                } else if (turn_up && up_cooldown == 0) {
                    up_cooldown = 16;
                    block.aim_angle = math::wrapping_add(block.aim_angle, 13107);
                }

                block.aim_angle = snapped_aim(block.aim_angle, 6, 2, 4);
            } else {
                if (turn_down && down_cooldown == 0) {
                    down_cooldown = 16;
                    block.aim_angle = math::wrapping_sub(block.aim_angle, 0x2000);
                } else if (turn_up && up_cooldown == 0) {
                    up_cooldown = 16;
                    block.aim_angle = math::wrapping_add(block.aim_angle, 0x2000);
                }

                block.aim_angle = snapped_aim(block.aim_angle, 8, 3, 5);
            }

            break;
        case InPlaceType::FIRE_PUNCH:
        case InPlaceType::DRAGON_BALL:
        case InPlaceType::SUICIDE_BOMBER:
        case InPlaceType::BUNGEE:
        case InPlaceType::PNEUMATIC_DRILL:
        case InPlaceType::PROD:
        case InPlaceType::TELEPORT:
        case InPlaceType::PARACHUTE:
        case InPlaceType::SURRENDER:
        case InPlaceType::SKIP_GO:
        case InPlaceType::SELECT_WORM:
        case InPlaceType::NUCLEAR_BOMB:
        case InPlaceType::GIRDER:
        case InPlaceType::AXE:
        case InPlaceType::UTILITY:
        case InPlaceType::FREEZE:
        case InPlaceType::EARTH_QUAKE:
        case InPlaceType::SCALES:
        case InPlaceType::JET_PACK:
        case InPlaceType::ARMAGEDDON:
            return;
        default:
            break;
        }

        break;
    default:
        break;
    }

    // In steps of 512, between straight down and straight up; past either,
    // the scheme may turn the worm round instead.
    std::int32_t angle = quantized_aim(block.aim_angle);

    if (match.settings.aim_wraps) {
        if (angle < 0) {
            angle = math::wrapping_neg(angle);
            block.shown_aim_angle = math::wrapping_neg(block.shown_aim_angle);
            block.facing_right ^= 1;
            block.facing = math::wrapping_neg(block.facing);
        } else if (angle > Fixed::ONE_RAW) {
            angle = math::wrapping_sub(0x20000, angle);
            block.shown_aim_angle = math::wrapping_sub(0x20000, block.shown_aim_angle);
            block.facing_right ^= 1;
            block.facing = math::wrapping_neg(block.facing);
        }
    } else {
        angle = std::clamp(angle, 0, Fixed::ONE_RAW);
    }

    block.aim_angle = angle;

    if (weapon_kind(block.weapon) == Weapon::MORTAR) {
        block.aim_angle = std::clamp(block.aim_angle, 0, 64512);
    }
}

void ease_aim(Worm& worm, MatchState& match) {
    WormBlock& block = worm.block;
    const AnimationFrame frame = animation_frame(worm.animation);
    if (block.aim_shown == 0 || block.weapon == 0) {
        return;
    }

    const std::int32_t aim_angle = block.aim_angle;
    if (frame.value != aim_angle && frame.glyph == aim_glyph(definition_of(match, block.weapon))) {
        std::int32_t shown = aim_angle;

        if (math::wrapping_abs(math::wrapping_sub(frame.value, aim_angle)) >= 364) {
            shown = (Fixed::from_raw(aim_angle) * Fixed::from_raw(0x4CCC)).raw() +
                    (Fixed::from_raw(frame.value) * Fixed::from_raw(0xB333)).raw();
        }

        if (weapon_kind(block.weapon) != Weapon::KAMIKAZE) {
            set_animation_value(worm.animation, shown);
        }
    }

    // The ramp and the shown aim ease by a fifth a frame; the presentation
    // copies are drawing.
    block.aim_ease_ramp = (Fixed::from_raw(block.aim_ease_ramp) * Fixed::from_raw(0xCCCC)).raw() + 0x3333;
    block.shown_aim_angle = (Fixed::from_raw(block.shown_aim_angle) * Fixed::from_raw(0xCCCC)).raw() +
                            (Fixed::from_raw(block.aim_angle) * Fixed::from_raw(0x3333)).raw();
}

void enter_aiming(Worm& worm, WormState previous_state, MatchState& match) {
    WormBlock& block = worm.block;
    block.weapon_power = {};

    if (previous_state == WormState::BURST_PAUSE) {
        return;
    }

    reset_animation(worm.animation);
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        match.unported.note("a worm taking aim without a weapon");
        return;
    }

    const std::int32_t glyph = aim_glyph(*weapon);
    block.aim_ease_ramp = 0;

    if (previous_state == WormState::IDLE || previous_state == WormState::IDLE_BLOCKED ||
        previous_state == WormState::STUCK) {
        // The worm draws the weapon; some weapons limit the aim.
        switch (glyph) {
        case 143:
            queue_animation(worm.animation, 304, match);
            break;
        case 242:
            queue_animation(worm.animation, 448, match);
            break;
        case 263:
            queue_animation(worm.animation, 391, match);
            break;
        case 266:
            queue_animation(worm.animation, 394, match);
            break;
        case 516:
            queue_animation(worm.animation, 494, match);
            block.aim_angle = std::clamp(block.aim_angle, 0x4000, 49152);
            break;
        case 519:
            queue_animation(worm.animation, 430, match);
            block.aim_angle = quantized_aim(std::clamp(block.aim_angle, 0x8000, 55705));
            break;
        case 525:
            queue_animation(worm.animation, 436, match);
            break;
        case 528:
            queue_animation(worm.animation, 439, match);
            break;
        case 531:
            queue_animation(worm.animation, 442, match);
            break;
        case 534:
            queue_animation(worm.animation, 445, match);
            break;
        case 537:
            queue_animation(worm.animation, 482, match);
            block.aim_angle = limit_for_rope_swing(block.aim_angle, rope_swing(match));
            block.aim_angle = quantized_aim(block.aim_angle);
            break;
        case 543:
            queue_animation(worm.animation, 491, match);
            break;
        case 558:
            queue_animation(worm.animation, 500, match);
            break;
        case 564:
            queue_animation(worm.animation, 488, match);
            break;
        case 570:
            queue_animation(worm.animation, 503, match);
            break;
        case 576:
            queue_animation(worm.animation, 313, match);
            break;
        case 579:
            queue_animation(worm.animation, 316, match);
            break;
        case 582:
            queue_animation(worm.animation, 319, match);
            break;
        case 585:
            queue_animation(worm.animation, 322, match);
            break;
        case 588:
            queue_animation(worm.animation, 325, match);
            break;
        case 685:
            queue_animation(worm.animation, 691, match);
            break;
        case 688:
            queue_animation(worm.animation, 694, match);
            break;
        default:
            break;
        }
    }

    // How the weapon's sprite shows the aim: 1 tilted with it, 2 in four
    // directions.
    block.aim_shown = 0;

    switch (weapon->aim_style) {
    case AimStyle::AIMED:
        block.aim_shown = 1;
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(*weapon)) {
        case InPlaceType::BASEBALL_BAT:
        case InPlaceType::NINJA_ROPE:
            block.aim_shown = 1;
            break;
        case InPlaceType::KAMIKAZE:
            block.aim_angle =
                static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(math::wrapping_add(math::wrapping_mul(4, block.aim_angle), 0x8000) >> 16)
                    << 16) /
                4;
            block.aim_shown = 2;
            break;
        case InPlaceType::BLOW_TORCH:
            block.aim_shown = 1;
            block.aim_angle = !match.settings.rules().blow_torch_aims_in_steps()
                                  ? snapped_aim(block.aim_angle, 6, 2, 4)
                                  : snapped_aim(block.aim_angle, 8, 3, 5);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }

    block.aim_angle = quantized_aim(block.aim_angle);

    if (block.aim_shown == 1) {
        queue_animation(worm.animation, glyph, 0x8000, match);
    } else {
        queue_animation(worm.animation, glyph, match);
    }

    if (weapon_kind(block.weapon) == Weapon::MORTAR) {
        block.aim_angle = std::clamp(block.aim_angle, 0, 0xFC00);
    }
}

void enter_firing(Worm& worm, std::int32_t previous_glyph, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    block.aim_snap = static_cast<std::uint8_t>(match.settings.aim_snap_after_shot);
    block.fire_delay = 1;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    const std::int32_t glyph = aim_glyph(weapon);
    if (previous_glyph == glyph) {
        set_animation_value(worm.animation, block.aim_angle);
    } else {
        reset_animation(worm.animation);
        queue_animation(worm.animation, glyph, block.aim_angle, match);
    }

    block.burst_delay_ms = 0;

    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        if (firing_mode(weapon) == FiringMode::GUNFIRE) {
            block.burst_delay_ms = weapon_settings<GunSettings>(weapon).burst_delay_ms;
        }

        if (aimed_type(weapon) == AimedType::SHOTGUN) {
            queue_animation(worm.animation, 546, block.aim_angle, match);
            block.fire_delay = 20;
            block.reload_sound_due = 1;
        }

        break;
    case AimStyle::TARGETED:
        queue_animation(worm.animation, 415, match);
        say_targeted_line(worm, delivery);
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
            reset_animation(worm.animation);
            queue_animation(worm.animation, 280, match);
            queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::DRAGON_PUNCH),
                           WEAPON_SOUND_PRIORITY);
            break;
        case InPlaceType::DRAGON_BALL:
            reset_animation(worm.animation);
            queue_animation(worm.animation, 378, match);
            queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::FIRE_BALL),
                           WEAPON_SOUND_PRIORITY);
            break;
        case InPlaceType::KAMIKAZE:
            block.aim_shown = 0;
            reset_animation(worm.animation);
            queue_animation(worm.animation, 371, match);
            queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::KAMIKAZE),
                           WEAPON_SOUND_PRIORITY);
            break;
        case InPlaceType::SUICIDE_BOMBER:
            block.aim_shown = 0;
            reset_animation(worm.animation);
            queue_animation(worm.animation, 375, match);
            queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::KAMIKAZE),
                           WEAPON_SOUND_PRIORITY);
            break;
        case InPlaceType::PROD:
            queue_animation(worm.animation, 365, match);
            break;
        case InPlaceType::TELEPORT:
            reset_animation(worm.animation);
            queue_animation(worm.animation, 421, match);

            // The communicator, heard from the worm, or from its target when
            // the worm is above y = -10000.
            if (worm.entity.block.y.raw() > FAR_ABOVE) {
                queue_sound_at(delivery, worm.entity.block, ids::EffectSample::COMMUNICATOR, WEAPON_SOUND_PRIORITY);
            } else {
                queue_sound_at_point(delivery, Fixed::from_raw(block.target_x), Fixed::from_raw(block.target_y),
                                     ids::EffectSample::COMMUNICATOR, WEAPON_SOUND_PRIORITY);
            }

            break;
        case InPlaceType::JET_PACK:
            block.aim_shown = 0;
            reset_animation(worm.animation);
            queue_animation(worm.animation, 331, match);
            restart_voice(worm, delivery, ids::EffectSample::JET_PACK_START, UNIT_SOUND, WORM_VOICE_PRIORITY);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }
}

void enter_recoil(Worm& worm, std::int32_t previous_value, MatchState& match) {
    WormBlock& block = worm.block;
    block.fire_delay = 0;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        switch (aimed_type(weapon)) {
        case AimedType::UZI:
            queue_animation(worm.animation, 567, previous_value, match);
            block.fire_delay = 2;
            break;
        case AimedType::THROWN:
            if (match.settings.rules().throw_restarts_recoil()) {
                reset_animation(worm.animation);
            }

            queue_animation(worm.animation, 591, previous_value, match);
            block.fire_delay = 5;
            break;
        case AimedType::MINIGUN:
            queue_animation(worm.animation, 573, previous_value, match);
            block.fire_delay = 0;
            break;
        case AimedType::SHOTGUN:
            queue_animation(worm.animation, 549, previous_value, match);
            block.fire_delay = 10;
            break;
        case AimedType::HANDGUN:
            queue_animation(worm.animation, 561, previous_value, match);
            block.fire_delay = 2;
            break;
        default:
            break;
        }

        break;
    case AimStyle::PLACED:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 591, 0x8000, match);
        block.fire_delay = 5;
        break;
    case AimStyle::TARGETED:
        block.fire_delay = 0;
        break;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
            queue_animation(worm.animation, 284, match);
            break;
        case InPlaceType::BASEBALL_BAT:
            queue_animation(worm.animation, 522, previous_value, match);
            block.fire_delay = 25;
            break;
        case InPlaceType::DRAGON_BALL:
            queue_animation(worm.animation, 381, match);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }
}

void enter_between_shots(Worm& worm, std::int32_t previous_glyph, std::int32_t previous_value, MatchState& match) {
    const WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    bool shows_aim = false;
    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        shows_aim = aimed_type(weapon) != AimedType::THROWN || block.burst_shots != block.burst_length ||
                    block.shots != block.shot_limit;
        break;
    case AimStyle::PLACED:
        shows_aim = block.burst_shots != block.burst_length || block.shots != block.shot_limit;
        break;
    default:
        break;
    }

    if (!shows_aim) {
        return;
    }

    const std::int32_t glyph = aim_glyph(weapon);
    if (previous_glyph != glyph) {
        queue_animation(worm.animation, glyph, previous_value, match);
    }
}

void tick_charge(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr || weapon->aim_style != AimStyle::AIMED) {
        return;
    }

    std::int32_t power = block.weapon_power.raw();

    if (block.weapon_retracting != 0) {
        // Falling back from full power, it fires when it reaches nothing.
        power = math::wrapping_sub(power, CHARGE_STEP);
        block.weapon_power = Fixed::from_raw(power);

        if (power >= 0) {
            return;
        }

        block.weapon_power = {};
        set_state(worm, WormState::FIRING, delivery);
        return;
    }

    power = math::wrapping_add(power, CHARGE_STEP);
    block.weapon_power = Fixed::from_raw(power);

    if (power < Fixed::ONE_RAW) {
        return;
    }

    block.weapon_power = Fixed::from_raw(Fixed::ONE_RAW);

    if (!match.settings.charge_falls_back) {
        set_state(worm, WormState::FIRING, delivery);
        return;
    }

    block.weapon_retracting = 1;

    // The weapon's sound at full power, as it falls back.
    if (const auto sound =
            powering_sound(*weapon, ids::EffectSample::THROW_POWERDOWN, ids::EffectSample::ROCKET_POWERDOWN)) {
        restart_action(worm, delivery, *sound);
    }
}

void tick_firing(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    const AnimationFrame frame = animation_frame(worm.animation);
    // The shot leaves when the delay runs out; the worm recovers after it.
    const auto count_down = [&] {
        const std::int32_t left = block.fire_delay;
        block.fire_delay = math::wrapping_sub(left, 1);

        if (left != 0) {
            return;
        }

        if (!fire(worm, delivery)) {
            if (block.shots > 0) {
                --block.shots;
            }

            set_state(worm, block.active != 0 ? WormState::AIMING : WormState::IDLE, delivery);
            return;
        }

        start_repeats(worm, match);
        const WormState state = state_of(worm);
        if (state == WormState::FIRING || state == WormState::FIRING_AGAIN) {
            set_state(worm, WormState::RECOIL, delivery);
        }
    };
    // Weapon type 5 first winds up on sprite 546; when that delay runs out
    // it shows 543 for 25 frames more before the shot's own delay.
    const auto wind_up = [&] {
        const std::int32_t left = block.fire_delay;
        block.fire_delay = math::wrapping_sub(left, 1);

        if (left != 0) {
            return false;
        }

        queue_animation(worm.animation, 543, frame.value, match);
        block.fire_delay = 25;
        return true;
    };

    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        // The shotgun's reload sound, due since its wind-up.
        if (block.reload_sound_due != 0) {
            queue_sound_at(delivery, worm.entity.block, ids::EffectSample::SHOTGUN_RELOAD, WEAPON_SOUND_PRIORITY);
        }

        block.reload_sound_due = 0;

        if (aimed_type(weapon) == AimedType::SHOTGUN && frame.glyph == 546 && !wind_up()) {
            return;
        }

        count_down();
        return;
    case AimStyle::TARGETED:
        if (frame.value >= Fixed::ONE_RAW) {
            count_down();
        }

        return;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
        case InPlaceType::DRAGON_BALL:
        case InPlaceType::PROD:
        case InPlaceType::JET_PACK:
            if (frame.value >= Fixed::ONE_RAW) {
                count_down();
            }

            return;
        case InPlaceType::KAMIKAZE:
            if (frame.value < Fixed::ONE_RAW) {
                return;
            }

            if (frame.glyph != 371) {
                count_down();
                return;
            }

            queue_animation(worm.animation, 374, match);
            return;
        case InPlaceType::TELEPORT:
            if (frame.value < Fixed::ONE_RAW) {
                return;
            }

            // From rules 175 the place is asked again; gone, the shot is
            // given back.
            if (!match.settings.rules().place_asked_again()) {
                count_down();
                return;
            }

            if (const auto clearance = find_clearance(match, delivery.self(), Fixed::from_raw(block.target_x),
                                                      Fixed::from_raw(block.target_y))) {
                block.target_x = clearance->x.raw();
                block.target_y = clearance->y.raw();
                count_down();
                return;
            }

            // Gone, the shot is given back with a beep at the target.
            warning_beep(delivery, target_point(block));
            --block.shots;
            set_state(worm, state_of(worm) == WormState::FIRING_AGAIN ? WormState::AWAITING_SPAWN : WormState::AIMING,
                      delivery);
            return;
        case InPlaceType::GIRDER: {
            // From rules 175 the place is asked again (from 350 not for a
            // girder without a handle); taken, the shot is given back.
            const Rules rules = match.settings.rules();
            if (!rules.place_asked_again() || (block.target_handle == 0 && rules.handleless_girder_not_asked_again()) ||
                girder_target_fits(worm, delivery)) {
                count_down();
                return;
            }

            warning_beep(delivery, target_point(block));
            --block.shots;
            set_state(worm, WormState::AIMING, delivery);
            return;
        }
        default:
            count_down();
            return;
        }
    default:
        count_down();
        return;
    }
}

void tick_recoil(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef& weapon = definition_of(match, block.weapon);
    if (weapon.aim_style == AimStyle::IN_PLACE &&
        (in_place_type(weapon) == InPlaceType::FIRE_PUNCH || in_place_type(weapon) == InPlaceType::DRAGON_BALL) &&
        animation_frame(worm.animation).value < Fixed::ONE_RAW) {
        return;
    }

    const std::int32_t left = block.fire_delay;
    block.fire_delay = math::wrapping_sub(left, 1);

    if (left != 0) {
        return;
    }

    // A repeating weapon goes straight back to standing; otherwise the worm
    // waits for the rest of the burst. Some schemes snap the aim after it.
    std::int32_t snap_from = 3;

    if (block.repeat_count != 0) {
        set_state(worm, WormState::IDLE, delivery);
        snap_from = 2;
    } else {
        set_state(worm, WormState::BURST_PAUSE, delivery);
    }

    if (static_cast<std::int8_t>(block.aim_snap) < snap_from) {
        return;
    }

    block.aim_snap = 0;
    const std::int32_t angle = block.aim_angle;
    if (angle < 0x4000) {
        block.aim_angle = 0x8000;
    } else if (angle < 0x8000) {
        block.aim_angle = 0;
    } else {
        block.aim_angle = angle >= 0xC000 ? 0x8000 : 0x10000;
    }
}

void tick_between_shots(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    if (block.burst_shots >= block.burst_length) {
        set_state(worm, block.active != 0 && block.shots < block.shot_limit ? WormState::AIMING : WormState::IDLE,
                  delivery);
        return;
    }

    block.burst_delay_ms = math::wrapping_sub(block.burst_delay_ms, FRAME_MS);

    if (block.burst_delay_ms > 0) {
        return;
    }

    ++block.burst_shots;
    set_state(worm, WormState::FIRING, delivery);
}

// The repeated burst
void tick_repeats(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.repeat_count == 0) {
        return;
    }

    block.repeat_delay_ms = math::wrapping_sub(block.repeat_delay_ms, FRAME_MS);

    if (block.repeat_delay_ms > 0) {
        return;
    }

    block.repeat_delay_ms = REPEAT_INTERVAL_MS;
    // The count is compared signed.
    const auto count = static_cast<std::int32_t>(block.repeat_count);
    if (block.repeat_number > count) {
        block.repeat_number = 0;
        block.repeat_count = 0;
        weapon_put_away(worm, delivery);
        return;
    }

    block.burst_length = count;
    block.weapon_power = {};
    block.burst_shots = block.repeat_number;
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        // Before logic version 42 the match shows a message (its text is
        // drawing); from 130 the burst goes on without a shot.
        if (!match.settings.rules().empty_burst_without_status()) {
            match.data.random.game_state = GameState::FAULT;
        } else if (match.settings.rules().empty_burst_goes_on()) {
            block.repeat_number = math::wrapping_add(block.repeat_number, 1);
        }

        return;
    }

    if (weapon->aim_style == AimStyle::PLACED) {
        if (placing_mode(*weapon) == PlacingMode::SET_DOWN) {
            block.weapon_power = Fixed::from_raw(REPEAT_SET_DOWN_POWER);
        } else if (placing_mode(*weapon) == PlacingMode::DROPPED) {
            block.weapon_power = Fixed::from_raw(
                Fixed::from_int(weapon_settings<LaunchSettings>(*weapon).shots.fixed_power_percent).raw() / 100);
        }
    }

    if (!fire(worm, delivery)) {
        block.repeat_count = 0;
        block.repeat_number = 0;
        if (block.shots > 0) {
            // The burst's first shot left: putting the weapon away takes its
            // owed ammo and runs its retreat.
            weapon_put_away(worm, delivery);
        } else if (keeps_weapon_out(state_of(worm))) {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    }

    block.repeat_number = math::wrapping_add(block.repeat_number, 1);
}

}  // namespace wh::sim