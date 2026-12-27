// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_kamikaze.hh>

#include <manager/lines.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <objects/gas_cloud.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/attack_scope.hh>
#include <turn/immediate_shots.hh>
#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <world/collision.hh>
#include <world/crater.hh>
#include <world/explosions.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/frame_rate.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t FLIGHT_GLYPH = 225;
constexpr std::uint32_t KAMIKAZE_PUFF = 79;  // The game's sprite
// The Suicide Bomber's clouds of gas.
constexpr std::int32_t GAS_CLOUDS = 20;
// The worm starts on its whole pixel at least 24 pixels inside a map whose
// top blocks worms, or below a border.
constexpr std::int32_t EDGE = 0x180000;
// It moves 16 times its aim a frame, a diagonal three fifths of that.
constexpr std::int32_t STEP_SCALE = 16;
constexpr std::int32_t DIAGONAL_BAND = 6553;
// The tunnel's cut shapes: straight and diagonal.
constexpr std::size_t STRAIGHT_CUT = 4;
constexpr std::size_t DIAGONAL_CUT = 5;
// The strike: 24 pixels each way.
constexpr std::int32_t STRIKE_REACH = 0x180000;
constexpr std::uint32_t STRUCK_LAYERS = 0x20C4C;
// It leaves the map 512 pixels past its right side or above or left of it.
constexpr std::int32_t FAR_OFF = 0x2000000;
constexpr std::int32_t FAR_OFF_PIXELS = 512;
constexpr std::int32_t WATER_MARGIN = 8;
constexpr std::int32_t SPARKS = 4;
constexpr std::int32_t WHOLE_PIXEL = static_cast<std::int32_t>(0xFFFF0000u);

const WeaponDef& held_definition(const Worm& worm, const MatchState& match) {
    const std::uint32_t kind = worm.block.weapon;
    return match.setup.weapons[kind < WEAPON_COUNT ? kind : 0];
}

// Each part of the aim to -1, 0 or 1, a
// diagonal three fifths of that.
std::int32_t snapped(std::int32_t part) {
    if (part < -0x8000) {
        return -Fixed::ONE_RAW;
    }

    return part <= 0x8000 ? 0 : 0x10000;
}

}  // namespace

void enter_kamikaze(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    const WeaponDef& weapon = held_definition(worm, match);
    block.flight_ms = weapon_settings<KamikazeSettings>(weapon).flight_ms;
    reset_animation(worm.animation);
    queue_animation(worm.animation, FLIGHT_GLYPH - (wrapping_add(wrapping_mul(4, block.aim_angle), 0x8000) >> 16),
                    match);
    const LaunchAim aim = launch_aim(worm, weapon, match);
    std::int32_t x = entity.x.raw() & WHOLE_PIXEL;
    std::int32_t y = entity.y.raw() & WHOLE_PIXEL;
    const std::int32_t right = Fixed::from_int(match.setup.map_width).raw();
    const std::int32_t bottom = Fixed::from_int(match.setup.map_height).raw();

    if (match.settings.roof_without_border) {
        x = std::max(x, EDGE);
        x = std::min(x, wrapping_sub(right, EDGE));
        y = std::max(y, EDGE);
        y = std::min(y, wrapping_sub(bottom, EDGE));
    } else if (match.setup.has_border && y < EDGE) {
        y = EDGE;
    }

    static_cast<void>(move_to(match, delivery.self(), Fixed::from_raw(x), Fixed::from_raw(y)));
    entity.speed_x = aim.dx;
    entity.speed_y = aim.dy;
    entity.spin = 0;

    // A turn with a Kamikaze is worth an instant replay.
    if (match.settings.replay_kills < 20) {
        match.transient.replay_wanted = 1;
    }
}

KamikazeFlight tick_kamikaze(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    const WeaponDef& weapon = held_definition(worm, match);
    const Rules rules = match.settings.rules();
    const LaunchAim aim = launch_aim(worm, weapon, match);
    std::int32_t x = entity.x.raw();
    std::int32_t y = entity.y.raw();
    if (!rules.kamikaze_exact_position()) {
        x &= WHOLE_PIXEL;
        y &= WHOLE_PIXEL;
    }

    std::int32_t dx = snapped(aim.dx.raw());
    std::int32_t dy = snapped(aim.dy.raw());
    if (dx != 0 && dy != 0) {
        dx = 3 * dx / 5;
        dy = 3 * dy / 5;
    }

    record_worm_focus(match, worm);
    const std::size_t cut =
        math::wrapping_abs(dx) < DIAGONAL_BAND || math::wrapping_abs(dy) < DIAGONAL_BAND ? STRAIGHT_CUT : DIAGONAL_CUT;

    if (block.flight_ms != 0) {
        block.flight_ms = std::max(wrapping_sub(block.flight_ms, FRAME_MS), 0);
    }

    if (block.flight_ms != 0) {
        cut_landscape(delivery, cut, x >> 16, y >> 16);
    }

    const bool met = cut_meets_landscape(match, cut, x >> 16, y >> 16);
    bool meets = met;

    if (block.flight_ms == 0 && rules.kamikaze_stops_at_landscape()) {
        cut_landscape(delivery, cut, x >> 16, y >> 16);
        meets = cut_meets_landscape(match, cut, x >> 16, y >> 16);
    }

    const std::int32_t step_x = wrapping_mul(STEP_SCALE, dx);
    const std::int32_t step_y = wrapping_mul(STEP_SCALE, dy);
    x = wrapping_add(x, step_x);
    y = wrapping_add(y, step_y);
    static_cast<void>(move_to(match, delivery.self(), Fixed::from_raw(x), Fixed::from_raw(y)));

    // It strikes what is near, along the weapon's angle (in degrees) at
    // its strength in tenths, for its damage.
    const KamikazeSettings kamikaze = weapon_settings<KamikazeSettings>(weapon);
    const math::Angle angle{static_cast<std::uint16_t>(Fixed::from_int(kamikaze.degrees).raw() / 360)};
    const std::int32_t strength = kamikaze.strength;
    const std::uint8_t control = match.setup.control_rules;
    const std::uint32_t layers = (control >= 8 ? 0x10U : 0U) | (control >= 3 ? 0x20U : 0U) | STRUCK_LAYERS;
    strike(delivery, Strike{.x = Fixed::from_raw(x),
                            .y = Fixed::from_raw(y),
                            .reach_x = STRIKE_REACH,
                            .reach_y = STRIKE_REACH,
                            .damage = kamikaze.damage,
                            .dx = wrapping_mul(block.facing, wrapping_mul(strength, math::sine(angle).raw()) / 10),
                            .dy = wrapping_mul(strength, math::cosine(angle).raw()) / -10,
                            .kind = PushKind::KAMIKAZE,
                            .layers = layers,
                            .at_rest_only = true,
                            .hit_sound = ids::EffectSample::FIRE_PUNCH_IMPACT,
                            .hit_puff = KAMIKAZE_PUFF});

    bool out = met;
    if (!out) {
        const std::int32_t width = match.setup.map_width;

        if (x >= -FAR_OFF && y >= -FAR_OFF) {
            out = !rules.kamikaze_exact_position() ? x > Fixed::from_int(width + FAR_OFF_PIXELS).raw()
                                                   : wrapping_sub(x, FAR_OFF) > Fixed::from_int(width).raw();
        } else {
            out = true;
        }
    }

    // The flame's spark: four draws of the second generator.
    delivery.emit(FlameSparked{
        .x = Fixed::from_raw(x), .y = Fixed::from_raw(y), .secondary_random = match.data.random.secondary_random});

    for (std::int32_t draw = 0; draw < SPARKS; ++draw) {
        draw_secondary_random(match);
    }

    if ((y >> 16) < wrapping_add(match.data.frame.water_level, WATER_MARGIN) ||
        (meets && rules.kamikaze_stops_at_landscape())) {
        const WormRecord& record = record_of(match, worm);
        if (!out && record.pending_damage == 0) {
            return KamikazeFlight::GOES_ON;
        }

        const ImmediateShotScope source(delivery.context(), static_cast<std::int32_t>(block.team),
                                        static_cast<std::int32_t>(block.slot));
        const AttackBinding binding(delivery.context(), block.slot);
        explode(delivery, Fixed::from_raw(x), Fixed::from_raw(y), 100, kamikaze.blast_strength, 0,
                static_cast<std::int32_t>(block.team));

        if (const std::int32_t health = record_of(match, worm).health; health != 0) {
            spend_health(worm, health, true, 1, delivery);
        }

        if (match.settings.roster[block.team - 1].passive == 0) {
            say_reaction(delivery, -3, team_line_kind(block.speech_bank), block.name_text, DEATH_LIST);
        }

        set_state(worm, WormState::DEAD, delivery);
        destroy_worm(worm, delivery);
        return KamikazeFlight::GONE;
    }

    entity.speed_x = Fixed::from_raw(step_x);
    entity.speed_y = Fixed::from_raw(step_y);
    set_state(worm, WormState::DROWNING, delivery);
    return KamikazeFlight::STOPS;
}

bool tick_suicide_bomber(Worm& worm, MatchDelivery& delivery) {
    // The worm's animation plays out first.
    if (animation_frame(worm.animation).value < Fixed::ONE_RAW) {
        return false;
    }

    MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        match.unported.note("the Suicide Bomber without its weapon (WA.exe reads a weapon that is not there)");
        return false;
    }

    const auto team = static_cast<std::int32_t>(block.team);
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    // Twenty gas clouds, each within 16 times half a pixel's 65536ths of
    // it: two draws for the place, then the cloud's own.
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);

    for (std::int32_t cloud = 0; cloud < GAS_CLOUDS; ++cloud) {
        const auto dx = static_cast<std::int32_t>(draw_match_random(match) & 0xFFFF) - 0x8000;
        const auto dy = static_cast<std::int32_t>(draw_match_random(match) & 0xFFFF) - 0x8000;

        if (owner == NO_OBJECT) {
            match.unported.note("the Suicide Bomber's gas without its launcher");
            continue;
        }

        construct_gas_cloud(match, owner, x + Fixed::from_raw(wrapping_mul(16, dx)),
                            y + Fixed::from_raw(wrapping_mul(16, dy)), weapon->options, team);
    }

    const ImmediateShotScope source(delivery.context(), static_cast<std::int32_t>(block.team),
                                    static_cast<std::int32_t>(block.slot));
    const AttackBinding binding(delivery.context(), block.slot);
    if (const std::int32_t health = record_of(match, worm).health; health != 0) {
        const AttackScope scope(match, team);
        spend_health(worm, health, true, 1, delivery);
    }

    if (match.settings.roster[block.team - 1].passive == 0) {
        say_reaction(delivery, -3, team_line_kind(block.speech_bank), block.name_text, DEATH_LIST);
    }

    // Its own blast, of the weapon's strength, which asks for hit reports.
    explode(delivery, x, y, 100, weapon->parameter, 1, team);
    set_state(worm, WormState::DEAD, delivery);
    destroy_worm(worm, delivery);
    return true;
}

}  // namespace wh::sim
