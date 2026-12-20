// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/gunfire.hh>

#include <effects/effects.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <world/line.hh>
#include <worms/worm.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/blast_message.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// A 16.16 product: bits 16..47 of the 64-bit product.
std::int32_t times(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> 16);
}

GunSettings gun_of(const WeaponDef& weapon) { return weapon_settings<GunSettings>(weapon); }

// The damage, varied by up to `spread` percent either way by a draw from
// the shooter's generator (its low byte).
std::int32_t varied(MatchState& match, std::uint32_t team, std::int32_t damage, std::int32_t spread) {
    const std::uint32_t roll = draw_team_random(match, team) & 0xFFU;
    const std::int32_t share = wrapping_mul(spread, damage) / 100;
    const std::uint32_t part = static_cast<std::uint32_t>(share) * roll / 0xFFU;
    return wrapping_sub(static_cast<std::int32_t>(static_cast<std::uint32_t>(damage) + part), share);
}

// One pellet along `shot`'s speed.
void pellet(MatchDelivery& delivery, Worm& worm, const GunSettings& gun, const LaunchParams& shot) {
    MatchState& match = delivery.context();
    const std::int32_t damage = varied(match, worm.block.team, gun.damage, gun.damage_spread);
    const std::int32_t x = shot.x.raw();
    const std::int32_t y = shot.y.raw();
    const std::int32_t dx = shot.speed_x.raw();
    const std::int32_t dy = shot.speed_y.raw();
    std::int32_t distance = ray_to_entity(match, delivery.self(), x >> 16, y >> 16, dx, dy, gun.range, gun.layers);

    if ((gun.layers & 2U) != 0) {
        // By the rules the ray may start on the pixel.
        const bool whole = !match.settings.rules().pellet_from_exact_position();
        const std::int32_t ground =
            cast_ray(match, whole ? x & ~0xFFFF : x, whole ? y & ~0xFFFF : y, dx, dy, gun.range);
        if (distance < 0 || (ground >= 0 && ground < distance)) {
            distance = ground;
        }
    }

    if (distance < 0) {
        // Smoke at the end of the range, up to sixteen speeds further along
        // each axis: the first draw picks how far down, the second across.
        const std::int32_t down = static_cast<std::int32_t>(draw_team_random(match, worm.block.team) & 0xFFFFU);
        const std::int32_t across = static_cast<std::int32_t>(draw_team_random(match, worm.block.team) & 0xFFFFU);
        const auto beyond = [&](std::int32_t from, std::int32_t speed, std::int32_t share) {
            constexpr std::int32_t TIMES_SIXTEEN = 4;
            const auto part = static_cast<std::int32_t>((std::int64_t{share} * speed) >> 16);
            return Fixed::from_raw(
                wrapping_add(wrapping_add(from, wrapping_mul(gun.range, speed)),
                             static_cast<std::int32_t>(static_cast<std::uint32_t>(part) << TIMES_SIXTEEN)));
        };
        throw_rings(delivery, gun.blast_kind, beyond(x, dx, across), beyond(y, dy, down), damage);
        return;
    }

    const Fixed hit_x = Fixed::from_raw(wrapping_add(x, wrapping_mul(distance, dx)));
    const Fixed hit_y = Fixed::from_raw(wrapping_add(y, wrapping_mul(distance, dy)));
    const auto team = static_cast<std::int32_t>(worm.block.team);
    const std::uint8_t rules = match.setup.control_rules;
    send_registered(delivery, 0, rules < 7 ? RegistryKind::LANDSCAPE : RegistryKind::MANAGER,
                    ExplosionWarning{.kind = gun.blast_kind,
                                     .x = hit_x,
                                     .y = hit_y,
                                     .push_percent = gun.push_percent,
                                     .strength = damage,
                                     .reports = 0,
                                     .team = team});
    const std::int32_t reach =
        std::max(wrapping_mul(gun.damage, static_cast<std::int32_t>(match.data.frame.movement_speed)), 16);
    const std::int32_t shots = worm.block.burst_shots;
    const std::int32_t length = worm.block.burst_length;
    if (length == 0) {
        // WA.exe divides by zero here.
        match.unported.note("a gun's pellet with no burst length");
        return;
    }

    std::uint32_t layers = 0x21C4CU;

    if (rules >= 2) {
        layers |= 0x20U;
    }

    if (rules >= 8) {
        layers |= 0x10U;
    }

    strike(delivery, Strike{.x = hit_x,
                            .y = hit_y,
                            .reach_x = Fixed::from_int(reach).raw(),
                            .reach_y = Fixed::from_int(reach).raw(),
                            .damage = gun.damage,
                            .dx = wrapping_mul(shots, wrapping_mul(dx, gun.push_percent) / 30) / length,
                            .dy = wrapping_mul(shots, wrapping_mul(dy, gun.push_percent) / 30) / length,
                            .kind = PushKind::GUNFIRE,
                            .layers = layers,
                            .at_rest_only = false,
                            .hit_sound = std::nullopt});
}

}  // namespace

std::int32_t ray_to_entity(MatchState& match, ObjectId shooter, std::int32_t x, std::int32_t y, std::int32_t dx,
                           std::int32_t dy, std::int32_t range, std::uint32_t layers) {
    const std::uint32_t team = match.objects.get<Worm>(shooter).block.team;
    const std::int32_t own_alliance = alliance_of(match, team);
    layers &= 0xFFBFFFFDU;
    std::int32_t nearest = -1;

    for (std::size_t index = 0; index < match.world.entities.size(); ++index) {
        const ObjectId target = match.world.entities[index];
        if (target == NO_OBJECT || target == shooter) {
            continue;
        }

        const EntityBlock& block = entity_of(match, target)->block;
        if (((1U << (std::to_underlying(block.layer) & 31U)) & layers) == 0) {
            continue;
        }

        const std::int32_t radius = block.layer == Layer::MINES ? 0x80000 : 0x100000;
        const std::int32_t off_y = wrapping_sub(block.y.raw(), Fixed::from_int(y).raw());
        const std::int32_t off_x = wrapping_sub(block.x.raw(), Fixed::from_int(x).raw());
        const std::int32_t along = wrapping_add(times(dy, off_y), times(dx, off_x));
        if (along <= 0xA0000) {
            continue;
        }

        const std::int32_t pixels = along >> 16;
        if (pixels >= range) {
            continue;
        }

        if (math::wrapping_abs(wrapping_sub(times(dx, off_y), times(dy, off_x))) >= radius) {
            continue;
        }

        if (const std::int32_t owner = owner_team(match, target); owner != 0) {
            const bool allied = alliance_of(match, static_cast<std::uint32_t>(owner)) == own_alliance;
            if ((allied ? match.settings.friendly_phasing : match.settings.enemy_phasing) >= Phasing::ENTITIES) {
                continue;
            }
        }

        range = pixels;
        nearest = pixels;
    }

    return nearest;
}

void fire_gun(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& shot) {
    MatchState& match = delivery.context();
    Worm& worm = match.objects.get<Worm>(delivery.self());
    const GunSettings gun = gun_of(weapon);
    for (std::int32_t index = 0; index < gun.pellets; ++index) {
        // Each pellet turned off the aim by up to half the fan either way.
        const std::uint32_t roll = draw_team_random(match, worm.block.team) & 0xFFFFU;
        const std::int32_t units = wrapping_mul(gun.spread, static_cast<std::int32_t>(roll) - 0x8000) / 360;
        const math::Angle turn{static_cast<std::uint16_t>(units)};
        const std::int32_t cosine = math::cosine(turn).raw();
        const std::int32_t sine = math::sine(turn).raw();
        LaunchParams fanned = shot;
        const std::int32_t speed_x = shot.speed_x.raw();
        const std::int32_t speed_y = shot.speed_y.raw();
        fanned.speed_x = Fixed::from_raw(wrapping_add(times(speed_y, sine), times(speed_x, cosine)));
        fanned.speed_y =
            Fixed::from_raw(wrapping_add(times(speed_y, cosine), times(speed_x, math::wrapping_neg(sine))));
        pellet(delivery, worm, gun, fanned);
    }
}

}  // namespace wh::sim
