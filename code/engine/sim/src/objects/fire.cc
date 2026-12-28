// SPDX-License-Identifier: GPL-3.0-or-later
// A fire (the effect's handler): each frame it falls and
// drifts, puffs smoke, burns what it touches, spreads, cools and scorches the
// landscape.
#include <objects/fire.hh>

#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/countdowns.hh>
#include <match/draws.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <weapons/weapon_settings.hh>
#include <world/crater.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/line.hh>

#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

namespace wh::sim {

namespace {

constexpr std::int32_t STEAM_PRIORITY = 1;

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t FULL_HEAT = 0xFFFF;
// The layers a fire burns: the worms' four and the oil drums'.
constexpr std::uint32_t BURNED_LAYERS = 0x2003C;
// The landscape's scorch marks (MatchSetup::landscape_cuts), the largest for
// the hottest fire.
constexpr std::size_t HOTTEST_SCORCH = 12;

// The draws' low half, as WA.exe reads them.
std::int32_t draw_half(MatchState& match) { return static_cast<std::uint16_t>(draw_match_random(match)); }

// x + y with the sign of an overflow kept.
std::int32_t saturating_add(std::int32_t x, std::int32_t y) {
    const std::int32_t sum = wrapping_add(x, y);
    if (x < 0 && y < 0 && sum > 0) {
        return std::numeric_limits<std::int32_t>::min();
    }

    if (x > 0 && y > 0 && sum < 0) {
        return std::numeric_limits<std::int32_t>::max();
    }

    return sum;
}

// x - y with the sign of an overflow kept.
std::int32_t saturating_sub(std::int32_t x, std::int32_t y) {
    const std::int32_t difference = wrapping_sub(x, y);
    if (x < 0 && y > 0 && difference > 0) {
        return std::numeric_limits<std::int32_t>::min();
    }

    if (x >= 0 && y < 0 && difference < 0) {
        return std::numeric_limits<std::int32_t>::max();
    }

    return difference;
}

// (a * b) >> 16 through 64 bits, its low word.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> 16);
}

// The match's fires by their registry slot, rebuilt from the fires' own
// slots when its size does not match the scheme's (a match read from a stream
// starts without it), leaving out a fire not yet registered.
std::vector<ObjectId>& fire_registry(MatchState& match, ObjectId leaving_out = NO_OBJECT) {
    std::vector<ObjectId>& fires = match.transient.fires;
    if (fires.size() == match.settings.max_fires) {
        return fires;
    }

    fires.assign(match.settings.max_fires, NO_OBJECT);

    for (const auto& node : match.objects) {
        const auto* const fire = std::get_if<Fire>(&node.kind);
        if (fire == nullptr || node.removed || node.id == leaving_out) {
            continue;
        }

        const auto slot = static_cast<std::size_t>(fire->block.registry_slot);
        if (slot < fires.size()) {
            fires[slot] = node.id;
        }
    }

    return fires;
}

// Its destructor: it leaves its place among the match's fires and leaves the
// match.
void put_out(MatchState& match, ObjectId id) {
    std::vector<ObjectId>& fires = fire_registry(match);
    const auto slot = static_cast<std::size_t>(match.objects.get<Fire>(id).block.registry_slot);
    if (slot < fires.size() && fires[slot] == id) {
        fires[slot] = NO_OBJECT;
    }

    match.objects.remove(id);
}

// Whether a fire went out; it stays in the tree until the step's end.
bool gone(const MatchState& match, ObjectId id) { return match.objects.at(id).removed; }

// A frame given at once, as WA.exe's call to its handler.
void give_frame(MatchDelivery& delivery, ObjectId target) {
    delivery.send(target, Message{.id = MessageId::FRAME, .sender = target});
}

// The first free place, or the oldest fire's, which goes out. When the
// oldest is the fire it spreads from (`spreading` delivers to it), by the
// rules that one is cooled to nothing; before, that one is marked replaced
// while its first fire of two is lit, and is otherwise given a frame at once
// if it is hot and above the water. A fire then lit by one marked replaced
// is given a frame at once too.
void register_fire(MatchState& match, ObjectId id, MatchDelivery* spreading) {
    const ObjectId parent = spreading != nullptr ? spreading->self() : NO_OBJECT;
    std::vector<ObjectId>& fires = fire_registry(match, id);
    std::size_t slot = 0;
    while (slot < fires.size() && fires[slot] != NO_OBJECT) {
        ++slot;
    }

    if (slot == fires.size()) {
        if (fires.empty()) {
            match.unported.note("a fire with no room among the match's fires");
            return;
        }

        std::uint32_t oldest = 0;
        slot = 0;

        for (std::size_t at = 0; at < fires.size(); ++at) {
            const std::uint32_t stamp = match.objects.get<Fire>(fires[at]).block.registered_frame;
            if (at == 0 || static_cast<std::int32_t>(stamp) < static_cast<std::int32_t>(oldest)) {
                slot = at;
                oldest = stamp;
            }
        }

        const ObjectId old = fires[slot];
        if (old != parent) {
            put_out(match, old);
        } else if (match.settings.rules().spreading_fire_cooled()) {
            match.objects.get<Fire>(old).block.heat = 0;
        } else if (const Fire& from = match.objects.get<Fire>(parent); from.spreading < 0) {
            match.objects.get<Fire>(parent).replaced = true;
        } else if (from.block.y.whole() < match.data.frame.water_level) {
            // WA.exe also asks that it be hot, which a fire that spreads
            // is: at least 6553.
            give_frame(*spreading, parent);

            if (gone(match, parent)) {
                match.unported.note("a fire put out by the frame its spreading gives it, which WA.exe reads on");
                return;
            }
        }

        std::vector<ObjectId>& now = fire_registry(match, id);
        now[slot] = id;
        FireBlock& block = match.objects.get<Fire>(id).block;
        block.registry_slot = static_cast<std::int32_t>(slot);
        block.registered_frame = match.data.frame.frame;

        if (parent == NO_OBJECT) {
            return;
        }

        const Fire& from = match.objects.get<Fire>(parent);
        if (from.replaced && from.spreading >= 0) {
            match.objects.get<Fire>(id).spreading = from.spreading;
            give_frame(*spreading, id);
        }

        return;
    }

    fires[slot] = id;
    FireBlock& block = match.objects.get<Fire>(id).block;
    block.registry_slot = static_cast<std::int32_t>(slot);
    block.registered_frame = match.data.frame.frame;
}

ObjectId construct(MatchState& match, FireLaunch launch, MatchDelivery* spreading);

// `count` puffs of smoke from where it is, three draws each from the
// effects' generator; what they look like is drawing.
void smoke(MatchDelivery& delivery, const FireBlock& block, FireSmoke kind, std::int32_t count) {
    MatchState& match = delivery.context();

    if (count <= 0) {
        return;
    }

    delivery.emit(FireSmoked{.x = block.x,
                             .y = block.y,
                             .kind = kind,
                             .count = count,
                             .secondary_random = match.data.random.secondary_random});

    for (std::int32_t puff = 0; puff < count; ++puff) {
        draw_secondary_random(match);
        draw_secondary_random(match);
        draw_secondary_random(match);
    }
}

// Unless it rests on the landscape, it falls with twice the gravity,
// drifts with the wind and a draw each way, is slowed to 0.9 and moves
// along its speed in steps until the landscape stops it. Whether it
// moved.
bool drift(FireBlock& block, MatchState& match) {
    const Rules rules = match.settings.rules();

    if (block.speed_x == Fixed{} && block.speed_y == Fixed{} &&
        landscape_solid(match, block.x.whole(), block.y.whole() + 1)) {
        block.speed_x = Fixed{};
        block.speed_y = Fixed{};
        return false;
    }

    keep_physics_running(match);
    std::int32_t speed_x = wrapping_add(block.speed_x.raw(), match.world.water.wind);
    std::int32_t speed_y = wrapping_add(block.speed_y.raw(), wrapping_mul(2, felt_gravity(match)));
    speed_x = wrapping_add(speed_x, draw_half(match) - 0x8000);
    speed_y = wrapping_add(speed_y, draw_half(match) - 0x8000);
    speed_x = scaled(58982, speed_x);
    speed_y = scaled(58982, speed_y);
    block.speed_x = Fixed::from_raw(speed_x);
    block.speed_y = Fixed::from_raw(speed_y);
    // By the rules the steps are as fine as the speed needs, a pixel at
    // most each.
    std::int32_t step = 655;

    if (rules.fire_fine_steps()) {
        const std::int32_t fastest = std::max(wrapping_abs(speed_x), wrapping_abs(speed_y));
        if (fastest > 2) {
            step = std::min(math::fixed_divide(65500, fastest).value(), 655);
        }
    }

    std::int32_t to_x = block.x.raw();
    std::int32_t to_y = block.y.raw();

    for (std::int32_t time = 0;;) {
        const std::int32_t along_x = scaled(time, speed_x);
        const std::int32_t along_y = scaled(time, speed_y);
        const std::int32_t next_x = rules.fire_places_saturate() ? saturating_add(block.x.raw(), along_x)
                                                                 : wrapping_add(block.x.raw(), along_x);
        const std::int32_t next_y = rules.fire_places_saturate() ? saturating_add(block.y.raw(), along_y)
                                                                 : wrapping_add(block.y.raw(), along_y);
        if (landscape_solid(match, next_x >> 16, next_y >> 16)) {
            block.speed_x = Fixed{};
            block.speed_y = Fixed{};
            block.landed = 1;
            break;
        }

        to_x = next_x;
        to_y = next_y;

        if (!rules.fire_fine_steps()) {
            time += 655;

            if (time > Fixed::ONE_RAW) {
                break;
            }
        } else {
            if (time >= 65500) {
                break;
            }

            time = std::min(time + step, 65500);
        }
    }

    if (block.x.raw() == to_x && block.y.raw() == to_y) {
        return false;
    }

    block.x = Fixed::from_raw(to_x);
    block.y = Fixed::from_raw(to_y);

    if (landscape_solid(match, to_x >> 16, (to_y >> 16) + 1)) {
        block.speed_x = Fixed{};
        block.speed_y = Fixed{};
    }

    return true;
}

// The first worm or drum within 5.0 + 15 heat of it each way, in the world's
// order, takes a burn from it: a push away and up with its speed an eighth,
// its damage. An entity of a team its phasing lets through (2 or more) is
// passed over. The fire then rests a draw's 100..227 ms, puffs, and a
// lasting one loses heat by the scheme.
void burn_nearby(Fire& fire, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    // A fire's WA stream record carries its team but not the worm that lit
    // it; the attack binds to its team's earliest outstanding shot. A fire
    // of no team is an environmental attack.
    const ImmediateShotScope source(match, self);
    const AttackBinding binding(match, 0, fire.block.launch.team == 0);

    if (fire.block.burning == 0) {
        return;
    }

    const std::int32_t team = fire.block.launch.team;
    const std::int32_t alliance = team != 0 ? alliance_of(match, static_cast<std::uint32_t>(team)) : -1;
    const std::int32_t reach = wrapping_add(wrapping_mul(15, fire.block.heat), 0x50000);
    const SlotList& entities = match.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const ObjectId target = entities[index];
        const EntityBase* const entity = entity_of(match, target);
        if (entity == nullptr || ((1U << (std::to_underlying(entity->block.layer) & 31U)) & BURNED_LAYERS) == 0) {
            continue;
        }

        const FireBlock& block = match.objects.get<Fire>(self).block;
        const std::int32_t to_x = entity->block.x.raw();
        const std::int32_t to_y = entity->block.y.raw();
        if (wrapping_abs(wrapping_sub(block.x.raw(), to_x)) >= reach ||
            wrapping_abs(wrapping_sub(block.y.raw(), to_y)) >= reach) {
            continue;
        }

        if (alliance >= 0) {
            if (const std::int32_t other = owner_team(match, target); other != 0) {
                const bool allied = alliance_of(match, static_cast<std::uint32_t>(other)) == alliance;
                if ((allied ? match.settings.friendly_phasing : match.settings.enemy_phasing) >= Phasing::ENTITIES) {
                    continue;
                }
            }
        }

        Fixed dx = Fixed::from_raw(wrapping_sub(to_x, block.x.raw()));
        Fixed dy = Fixed::from_raw(wrapping_sub(wrapping_sub(to_y, block.y.raw()), 0x80000));
        math::normalize(dx, dy, match.settings.logic_version);
        const std::int32_t up = wrapping_add(dy.raw(), dy.raw() >= 0 ? 19660 : -19660);
        const Push push{.kind = PushKind::FIRE,
                        .x = block.x,
                        .y = block.y,
                        .dx = wrapping_add(dx.raw(), block.speed_x.raw() / 8),
                        .dy = wrapping_add(up, block.speed_y.raw() / 8),
                        .damage = block.launch.damage,
                        .team = block.launch.team};
        send_to(delivery, target, push);
        FireBlock& after = match.objects.get<Fire>(self).block;
        after.hurt_cooldown_ms = static_cast<std::int32_t>(draw_match_random(match) & 0x7F) + 100;
        smoke(delivery, after, FireSmoke::BURNING_SOMETHING, 1);

        if (after.launch.lasting != 0) {
            after.heat = wrapping_sub(after.heat, wrapping_mul(after.cooling, match.settings.fire_burn_cooling));
            hold_physics(match, 12);
        }

        return;
    }
}

// A scorch mark under it, the larger the hotter, while it burns.
void scorch(const FireBlock& block, MatchDelivery& delivery) {
    if (block.burning == 0) {
        return;
    }

    const std::int32_t heat = block.heat;
    const std::size_t size = heat >= 0xC000   ? HOTTEST_SCORCH
                             : heat >= 0x8000 ? HOTTEST_SCORCH + 1
                             : heat >= 0x4000 ? HOTTEST_SCORCH + 2
                                              : HOTTEST_SCORCH + 3;
    cut_landscape(delivery, size, static_cast<std::int16_t>(block.x.whole()),
                  static_cast<std::int16_t>(block.y.whole()));
}

// A fire spread from the delivering one, (3..6) pixels its launch's way and
// up from there to the first pixel clear of the landscape. Six pixels up
// without one, it starts where its parent is, spreading the other way.
void spread_one(MatchDelivery& delivery, FireLaunch& launch) {
    const ImmediateShotScope source(delivery.context(), delivery.self());
    MatchState& match = delivery.context();
    const bool saturates = match.settings.rules().fire_places_saturate();
    const auto random = static_cast<std::int32_t>(draw_match_random(match) & 3U);
    std::int32_t x =
        wrapping_add(static_cast<std::int16_t>(launch.x.whole()), wrapping_mul(launch.spread_way, random + 3));
    const std::int32_t from_y = static_cast<std::int16_t>(launch.y.whole());
    if (saturates) {
        x = std::clamp(x, -0x8000, 0x7FFF);
    }

    // By the rules a row above the numbers' edge is tested as the edge.
    const auto row = [&](std::int32_t climbed) {
        return saturates ? std::max(from_y - climbed, -0x8000) : from_y - climbed;
    };
    std::int32_t climbed = 0;
    while (landscape_solid(match, x, row(climbed))) {
        if (climbed == 6) {
            launch.spread_way = math::wrapping_neg(launch.spread_way);
            construct(match, launch, &delivery);
            return;
        }

        ++climbed;
    }

    const std::int32_t y = row(climbed);
    launch.x = Fixed::from_int(x);
    launch.y = Fixed::from_int(y);
    construct(match, launch, &delivery);
}

// A fire done spreading spreads no more.
void spent(Fire& fire) {
    fire.spreading = -1;
    fire.block.spread_timer_ms = -1;
    fire.block.launch.generations = 0;
}

// Its spreading: fires of its launch's words, one generation fewer, at its
// place with three quarters of its speed; one each way when its launch spreads
// both ways (the second from where the first went). Whether it `moved` is kept
// while the last is lit.
void spread(MatchDelivery& delivery, bool moved) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    match.objects.get<Fire>(self).replaced = false;
    const FireBlock& block = match.objects.get<Fire>(self).block;
    FireLaunch launch = block.launch;
    launch.generations = wrapping_sub(launch.generations, 1);
    launch.x = block.x;
    launch.y = block.y;
    launch.speed_x = Fixed::from_raw(wrapping_mul(3, block.speed_x.raw()) / 4);
    launch.speed_y = Fixed::from_raw(wrapping_mul(3, block.speed_y.raw()) / 4);

    if (block.launch.spread_way == 0) {
        launch.spread_way = -1;
        spread_one(delivery, launch);
        launch.spread_way = 1;
    }

    match.objects.get<Fire>(self).spreading = static_cast<std::int8_t>(moved);
    spread_one(delivery, launch);
    spent(match.objects.get<Fire>(self));
}

void cool(MatchDelivery& delivery, bool moved);

// Message FRAME.
void frame(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();

    // A frame given while a fire's fires are lit below logic version 60
    // only cools and ends it, as moved as that fire.
    if (Fire& fire = match.objects.get<Fire>(self); fire.spreading >= 0) {
        const bool moved = fire.spreading != 0;
        spent(fire);
        cool(delivery, moved);
        return;
    }

    FireBlock& block = match.objects.get<Fire>(self).block;
    if (block.launch.lasting == 0 || block.launch.generations > 0) {
        hold_physics(match, 12);
    }

    const bool moved = drift(block, match);
    block.smoke = wrapping_add(block.smoke, (Fixed::ONE_RAW - block.heat) / 24 + 1310);

    if (const std::int32_t puffs = block.smoke >> 16; puffs != 0) {
        smoke(delivery, block, FireSmoke::BURNING, puffs);
    }

    block.smoke &= 0xFFFF;

    if (block.hurt_cooldown_ms != 0) {
        block.hurt_cooldown_ms = std::max(block.hurt_cooldown_ms - FRAME_MS, 0);
    }

    // It burns on fifteen frames of sixteen.
    if (block.hurt_cooldown_ms == 0 &&
        ((static_cast<std::uint32_t>(block.launch.generations) + match.data.frame.frame) & 0xFU) != 0) {
        burn_nearby(match.objects.get<Fire>(self), delivery);
    }

    if (FireBlock& now = match.objects.get<Fire>(self).block;
        now.spread_timer_ms >= 0 && now.heat >= 6553 && now.launch.generations > 0) {
        now.spread_timer_ms = wrapping_add(now.spread_timer_ms, FRAME_MS);

        if (now.spread_timer_ms >= now.launch.spread_ms) {
            spread(delivery, moved);

            if (gone(match, self)) {
                return;
            }
        }
    }

    cool(delivery, moved);
}

// The frame's end: unless it lasts or moved it cools, and it goes out with
// its heat or once a fire of its took its place, or in the water; it
// flickers, shakes, scorches the landscape and settles.
void cool(MatchDelivery& delivery, bool moved) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    FireBlock& after = match.objects.get<Fire>(self).block;
    if (after.launch.lasting == 0 && !moved) {
        after.heat = wrapping_sub(after.heat, after.cooling);
    }

    if (after.heat <= 0 || match.objects.get<Fire>(self).replaced) {
        put_out(match, self);
        return;
    }

    if (after.y.whole() >= match.data.frame.water_level) {
        // It goes out in a burst of steam, with a sizzle where it was, priority
        // 1.
        smoke(delivery, after, FireSmoke::STEAM, wrapping_add(wrapping_mul(4, after.launch.generations), 4));
        queue_sound_at_point(delivery, after.x, after.y, ids::EffectSample::SIZZLE, STEAM_PRIORITY);
        put_out(match, self);
        return;
    }

    after.flicker = static_cast<std::uint16_t>(after.flicker + 1507);

    if (after.launch.lasting == 0) {
        record_focus(match, after.x, after.y, FocusReason::FIRE);
    }

    after.jitter_x = wrapping_mul(3, draw_half(match) - 0x8000);
    after.jitter_y = wrapping_mul(3, draw_half(match) - 0x8000);

    if (after.launch.lasting == 0) {
        if (after.landed != 0 && after.blown != 0) {
            scorch(after, delivery);
            after.blown = 0;
        } else {
            // A scorch each time its heat adds up to 40.0.
            after.scorch = wrapping_add(after.scorch, after.heat / 40);

            if (after.scorch >= Fixed::ONE_RAW) {
                after.scorch &= 0xFFFF;
                scorch(after, delivery);
            }
        }
    }

    if (after.blown != 0 &&
        wrapping_add(wrapping_abs(after.speed_x.raw()), wrapping_abs(after.speed_y.raw())) < 0x50000) {
        after.blown = 0;
    }
}

// An explosion of `strength` at (x, y) within reach heats it by its share
// of the strength in percent and throws it away by half of it.
void heated_by(FireBlock& block, const MatchState& match, const Explosion& blast) {
    const std::int32_t strength = blast.strength;
    const auto reach = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(wrapping_add(wrapping_mul(damage_multiplier(match, blast.team), strength), 1))
        << 18);
    if (reach == 0) {
        return;
    }

    std::int32_t dx = 0;
    std::int32_t dy = 0;
    std::int32_t distance = 0;

    if (match.settings.rules().fire_heat_saturates()) {
        dx = saturating_sub(block.x.raw(), blast.x.raw());
        dy = saturating_sub(block.y.raw(), blast.y.raw());
        // |INT_MIN| is taken as INT_MAX.
        const auto magnitude = [](std::int32_t value) {
            const std::int32_t absolute = wrapping_abs(value);
            return absolute < 0 ? std::numeric_limits<std::int32_t>::max() : absolute;
        };
        distance = saturating_add(magnitude(dx), magnitude(dy));
    } else {
        dx = wrapping_sub(block.x.raw(), blast.x.raw());
        dy = wrapping_sub(block.y.raw(), blast.y.raw());
        distance = wrapping_add(wrapping_abs(dx), wrapping_abs(dy));
    }

    if (distance > reach || distance == 0) {
        return;
    }

    distance = std::max(distance, 0);
    const std::int32_t share = scaled(math::fixed_divide(reach - distance, reach).value(), strength);
    block.heat = wrapping_add(block.heat, Fixed::from_int(share).raw() / 100);

    if (block.heat >= Fixed::ONE_RAW) {
        block.heat = FULL_HEAT;
    }

    Fixed away_x = Fixed::from_raw(dx);
    Fixed away_y = Fixed::from_raw(dy);
    math::normalize(away_x, away_y, match.settings.logic_version);
    block.speed_x = Fixed::from_raw(wrapping_add(block.speed_x.raw(), wrapping_mul(share, away_x.raw()) / 2));
    block.speed_y = Fixed::from_raw(wrapping_add(block.speed_y.raw(), wrapping_mul(share, away_y.raw()) / 2));
    block.blown = 1;
    block.landed = 0;
}

// Message EXPLOSION: by the rules, when enemies' explosions pass through
// and allies' do not, only an explosion of its own alliance reaches it.
void hit_by_explosion(FireBlock& block, const Message& message, const MatchState& match) {
    const auto blast = decode<Explosion>(message);
    const Settings& settings = match.settings;
    if (settings.rules().fire_heated_by_own_alliance() && blast.team != 0 && block.launch.team != 0 &&
        settings.enemy_phasing >= Phasing::DAMAGE && settings.friendly_phasing < Phasing::DAMAGE &&
        alliance_of(match, static_cast<std::uint32_t>(blast.team)) !=
            alliance_of(match, static_cast<std::uint32_t>(block.launch.team))) {
        return;
    }

    heated_by(block, match, blast);
}

}  // namespace

ObjectId construct_fire(MatchState& match, FireLaunch launch) { return construct(match, launch, nullptr); }

namespace {

ObjectId construct(MatchState& match, FireLaunch launch, MatchDelivery* spreading) {
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::FIRES);
    if (owner == NO_OBJECT) {
        match.unported.note("a fire without its listener");
        return NO_OBJECT;
    }

    if (launch.lifetime_ms == 0) {
        if (!match.settings.rules().timeless_fire_lit()) {
            // The match shows an error and the fire is gone (its text is
            // drawing).
            match.data.random.game_state = GameState::FAULT;
            return NO_OBJECT;
        }

        launch.lifetime_ms = 1;
    }

    const std::int32_t span = wrapping_mul(50, launch.lifetime_ms);
    if (span == 0) {
        match.unported.note("a fire's lifetime dividing by zero");
        return NO_OBJECT;
    }

    FireBlock block{};
    block.launch = launch;
    block.x = launch.x;
    block.y = launch.y;
    block.speed_x = launch.speed_x;
    block.speed_y = launch.speed_y;
    block.heat = FULL_HEAT;
    block.flicker = draw_half(match);
    block.cooling = draw_half(match) / 500 + math::divide(65536000, span).value();
    block.blown = 1;
    block.burning = 1;
    block.registered_frame = match.data.frame.frame;
    const ObjectId id =
        add_object(match, owner, Fire{.keys = {}, .block = block, .sprite_key = match.transient.fires_lit & 0xFFU});
    ++match.transient.fires_lit;
    keep_immediate_shot_object(match, id);
    register_fire(match, id, spreading);
    return id;
}

}  // namespace

void throw_fire_fragments(MatchState& match, Fixed x, Fixed y, const std::array<std::int32_t, 7>& fragments,
                          std::int32_t team) {
    construct_fire(match, FireLaunch{.x = x,
                                     .y = y,
                                     .speed_x = Fixed{},
                                     .speed_y = Fixed::from_raw(0x40000),
                                     .spread_way = 0,
                                     .unknown_1 = 8,
                                     .damage = 1,
                                     .lifetime_ms = fragments[4],
                                     .spread_ms = fragments[3],
                                     .generations = fragments[2] / 2,
                                     .lasting = fragments[5],
                                     .team = team});
}

namespace {

// By the rules a scattered fire's place saturates at the ends of the 32-bit
// range instead of wrapping.
std::int32_t scattered(std::int32_t at, std::int32_t offset, Rules rules) {
    return rules.fire_places_saturate() ? saturating_add(at, offset) : wrapping_add(at, offset);
}

}  // namespace

void scatter_bounce_fires(MatchState& match, Fixed x, Fixed y, std::int32_t team) {
    constexpr std::int32_t FIRES = 12;

    for (std::int32_t fire = 0; fire < FIRES; ++fire) {
        // Two draws, their middle 16 bits centred, times 16.
        const auto dx = static_cast<std::int32_t>((draw_match_random(match) >> 8) & 0xFFFF) - 0x8000;
        const auto dy = static_cast<std::int32_t>((draw_match_random(match) >> 8) & 0xFFFF) - 0x8000;
        const Rules rules = match.settings.rules();
        construct_fire(match, FireLaunch{.x = Fixed::from_raw(scattered(x.raw(), 16 * dx, rules)),
                                         .y = Fixed::from_raw(scattered(y.raw(), 16 * dy, rules)),
                                         .speed_x = Fixed{},
                                         .speed_y = Fixed::from_raw(0x40000),
                                         .spread_way = 0,
                                         .unknown_1 = 8,
                                         .damage = 1,
                                         .lifetime_ms = 5000,
                                         .spread_ms = 100,
                                         .generations = 0,
                                         .lasting = 0,
                                         .team = team});
    }
}

void throw_flame(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    const FlameSettings flame = weapon_settings<FlameSettings>(weapon);
    construct_fire(delivery.context(), FireLaunch{.x = launch.x,
                                                  .y = launch.y,
                                                  .speed_x = launch.speed_x,
                                                  .speed_y = launch.speed_y,
                                                  .spread_way = 0,
                                                  .unknown_1 = 4,
                                                  .damage = 1,
                                                  .lifetime_ms = flame.lifetime_ms,
                                                  .spread_ms = flame.spread_ms,
                                                  .generations = flame.generations,
                                                  .lasting = flame.lasting,
                                                  .team = launch.team});
}

void throw_fires_to_corners(MatchState& match, Fixed x, Fixed y, std::int32_t lifetime_ms, std::int32_t generations,
                            std::int32_t team) {
    constexpr std::int32_t SPEED = 0x80000;

    for (const auto& [dx, dy] :
         {std::pair{-SPEED, -SPEED}, std::pair{SPEED, -SPEED}, std::pair{-SPEED, SPEED}, std::pair{SPEED, SPEED}}) {
        construct_fire(match, FireLaunch{.x = x,
                                         .y = y,
                                         .speed_x = Fixed::from_raw(dx),
                                         .speed_y = Fixed::from_raw(dy),
                                         .spread_way = 0,
                                         .unknown_1 = 4,
                                         .damage = 1,
                                         .lifetime_ms = lifetime_ms,
                                         .spread_ms = 100,
                                         .generations = generations,
                                         .lasting = 0,
                                         .team = team});
    }
}

void receive(Fire& fire, const Message& message, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();

    switch (message.id) {
    case MessageId::FRAME:
        frame(delivery);
        return;
    case MessageId::ROUND_OVER:
        fire.block.burning = 0;
        return;
    case MessageId::TURN_OVER:
        if (fire.block.launch.lasting != 0) {
            fire.block.heat = wrapping_sub(fire.block.heat, match.settings.fire_turn_cooling);

            if (fire.block.heat >= Fixed::ONE_RAW) {
                fire.block.heat = FULL_HEAT;
            }
        }

        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(fire.block, message, match);
        return;
    default:
        // Its sprite (message RENDER) is drawing; it passes nothing on.
        return;
    }
}

}  // namespace wh::sim
