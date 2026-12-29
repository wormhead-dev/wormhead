// SPDX-License-Identifier: GPL-3.0-or-later
// A mine (the object's handler): it arms, checks for entities of its
// target layers within reach, counts its fuse down once one comes near and
// explodes 16 pixels below itself, unless the dud bag says it is a dud; it
// sinks in the water and goes below the map's bottom.
#include <objects/mine.hh>

#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <turn/shot_policy.hh>
#include <turn/turn_policy.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// Its collision shape (an object's construction's subtype).
constexpr std::uint32_t MINE_SHAPE = 2;
// What it collides with once placed: the landscape, the standing worms, the
// jumping ones, the mines, the crates, the projectiles' layer 12, layer 17
// and the water; the swinging worms under the control rules from 2, the
// floating ones from 8.
constexpr std::uint32_t MINE_LAYERS = 0x421846;
// The dud bag: a pair of bags holding five 0s and one 1 (bags 0 and 1).
constexpr std::size_t DUD_BAG = 0;
// Its explosion: the push and how far below the mine it goes off.
constexpr std::int32_t BLAST_PUSH_PERCENT = 100;
constexpr std::int32_t BLAST_DROP = 16;

std::uint32_t placed_layers(const MatchState& match) {
    const std::uint8_t rules = match.setup.control_rules;
    return MINE_LAYERS | (rules >= 8 ? 0x10U : 0U) | (rules >= 2 ? 0x20U : 0U);
}

// It has armed; it rubs with the scheme's friction and steps past
// walls.
void finish_arming(Mine& mine, const MatchState& match) {
    mine.entity.block.friction = Fixed::from_raw(match.settings.entity_friction);
    mine.entity.block.steps_past_walls = 1;
    mine.block.arm_ms = 0;
}

// The friction of a hit, a push and messages EXPLOSION and PUSH: while it still
// arms it rubs like a placed one, by the rules.
void refresh_friction(Mine& mine, const MatchState& match) {
    if (match.settings.rules().arming_mine_rubs() && mine.block.arm_ms > 0) {
        mine.entity.block.friction = Fixed::from_raw(match.settings.entity_friction);
    }
}

// The entity-registry rebuilt from the mines' own slots when its size does
// not match the scheme's (a match read from a stream starts without it).
std::vector<ObjectId>& mine_registry(MatchState& match, ObjectId leaving_out) {
    std::vector<ObjectId>& mines = match.transient.mines;
    if (mines.size() == match.settings.max_mines) {
        return mines;
    }

    mines.assign(match.settings.max_mines, NO_OBJECT);

    for (const auto& node : match.objects) {
        const auto* const mine = std::get_if<Mine>(&node.kind);
        if (mine == nullptr || node.removed || node.id == leaving_out) {
            continue;
        }

        const auto slot = static_cast<std::size_t>(mine->block.registry_slot);
        if (slot < mines.size()) {
            mines[slot] = node.id;
        }
    }

    return mines;
}

// When it goes, before the base's part: out of its place among the match's mines,
// its handle back.
void forget_mine(MatchState& match, ObjectId self) {
    const MineBlock& block = match.objects.get<Mine>(self).block;
    std::vector<ObjectId>& mines = match.transient.mines;
    if (static_cast<std::size_t>(block.registry_slot) < mines.size() &&
        mines[static_cast<std::size_t>(block.registry_slot)] == self) {
        mines[static_cast<std::size_t>(block.registry_slot)] = NO_OBJECT;
    }

    release_handle(match, block.handle_slot);
}

// The first free place, or the oldest
// mine's, which goes (its warning sound is drawing).
void register_mine(MatchState& match, ObjectId id, MatchDelivery* heard) {
    std::vector<ObjectId>& mines = mine_registry(match, id);
    std::size_t slot = 0;
    while (slot < mines.size() && mines[slot] != NO_OBJECT) {
        ++slot;
    }

    if (slot == mines.size()) {
        if (mines.empty()) {
            match.unported.note("a mine with no room among the match's mines");
            return;
        }

        std::int32_t oldest = 0;
        slot = 0;

        for (std::size_t at = 0; at < mines.size(); ++at) {
            const std::int32_t stamp = match.objects.get<Mine>(mines[at]).block.registered_frame;
            if (at == 0 || stamp < oldest) {
                slot = at;
                oldest = stamp;
            }
        }

        // The oldest goes through its destructor.
        const ObjectId oldest_mine = mines[slot];
        forget_mine(match, oldest_mine);

        if (heard != nullptr) {
            destroy_entity(*heard, oldest_mine);
        } else {
            destroy_entity(match, oldest_mine);
        }
    }

    mines[slot] = id;
    MineBlock& block = match.objects.get<Mine>(id).block;
    block.registered_frame = static_cast<std::int32_t>(match.data.frame.frame);
    block.registry_slot = static_cast<std::int32_t>(slot);
}

// The first entity in the world's order on one of its
// target layers within `radius` pixels, |dx| + |dy|.
ObjectId entity_in_reach(MatchState& match, const Mine& mine, std::int32_t radius) {
    const EntityBlock& self = mine.entity.block;
    const SlotList& entities = match.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const EntityBase* const other = entity_of(match, entities[index]);
        if (other == nullptr ||
            ((1U << (std::to_underlying(other->block.layer) & 31U)) & mine.block.target_layers) == 0) {
            continue;
        }

        const std::int32_t dy = (self.y - other->block.y).whole();
        const std::int32_t dx = (self.x - other->block.x).whole();
        if (wrapping_add(wrapping_abs(dy), wrapping_abs(dx)) <= radius) {
            return entities[index];
        }
    }

    return NO_OBJECT;
}

// Whether the frame checks for entities in reach: below logic version 29
// every so many frames by its speed; from 29 each time a phase passes
// 1.0, faster as it moves, and pulled at rest toward the frame's tenth.
bool checks_this_frame(Mine& mine, const MatchState& match) {
    const EntityBlock& entity = mine.entity.block;
    const auto frame = static_cast<std::int32_t>(match.data.frame.frame);
    const std::int32_t speed_y = wrapping_abs(entity.speed_y.raw());
    const std::int32_t speed_x = wrapping_abs(entity.speed_x.raw());

    if (!match.settings.rules().mine_checks_by_phase()) {
        const std::int32_t every = std::max(10 - (wrapping_mul(wrapping_add(speed_x, speed_y), 4) >> 16), 1);
        return frame % every == 0;
    }

    const std::int32_t room = wrapping_mul(wrapping_sub(wrapping_sub(0x28000, speed_y), speed_x), 4);
    // From 1.0 up the quotient is at most 1.0: the 16.16 division cannot fault.
    const std::int32_t step =
        room >= Fixed::ONE_RAW ? math::fixed_divide(Fixed::ONE_RAW, room).value() + 1 : Fixed::ONE_RAW;
    MineBlock& block = mine.block;
    block.check_phase = wrapping_add(block.check_phase, step);
    const bool checks = block.check_phase >= Fixed::ONE_RAW;
    if (checks) {
        block.check_phase = wrapping_sub(block.check_phase, Fixed::ONE_RAW);
    }

    // At rest the step is 6554, and the phase is pulled 1311 at a time
    // toward the frame's tenth.
    if (step == 6554) {
        const std::int32_t target = wrapping_mul(frame % 10, 6554) & 0xFFFF;
        std::int32_t gap = wrapping_sub(target, block.check_phase) & 0xFFFF;
        if (gap != 0) {
            if (gap > 0x8000) {
                gap -= Fixed::ONE_RAW;
            }

            block.check_phase = wrapping_abs(gap) > 1311 ? wrapping_add(block.check_phase, 1311) & 0xFFFF : target;
        }
    }

    return checks;
}

// When it is set off: a fuse left to chance is drawn when it is set off (the
// replay's fuse list is drawing).
void draw_late_fuse(Mine& mine, MatchState& match) {
    if (mine.block.fuse_ms < 0) {
        mine.block.fuse_ms = static_cast<std::int32_t>(draw_match_random(match) % 3000);
    }
}

// Whether the mine takes the team of the entity that set it off: when
// worms pass through the other side's entities.
bool takes_setter_team(const MatchState& match) {
    const bool friendly = match.settings.friendly_phasing >= Phasing::DAMAGE;
    const bool enemy = match.settings.enemy_phasing >= Phasing::DAMAGE;

    if (match.settings.rules().mine_takes_team_on_any_phasing()) {
        return friendly || enemy;
    }

    return friendly != enemy;
}

// The priority of every sound a mine queues.
constexpr std::int32_t MINE_SOUND_PRIORITY = 5;

// Then it explodes 16 pixels below itself and goes. A player's mine from this
// window binds its shot; a map mine or one left from an earlier window is an
// environmental blast.
void blow_up(Mine& mine, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const EntityBlock& entity = mine.entity.block;
    const std::uint32_t shot_worm = turn_policy(match).shots().mine_shot_worm(match, mine.block);
    const bool player_shot = shot_worm != 0;
    const ImmediateShotScope source(delivery.context(), delivery.self());
    const AttackBinding binding(match, shot_worm, !player_shot);
    explode(delivery, entity.x, entity.y + Fixed::from_int(BLAST_DROP), BLAST_PUSH_PERCENT, mine.block.strength, 0,
            mine.block.launch.team);
    destroy_mine(delivery, delivery.self());
}

// Messages EXPLOSION and PUSH from a side whose phasing reaches 3 pass through
// it.
bool passes_through(const MatchState& match, std::int32_t team, std::int32_t mine_team) {
    if (team == 0 || mine_team == 0) {
        return false;
    }

    const bool allied = alliance_of(match, static_cast<std::uint32_t>(team)) ==
                        alliance_of(match, static_cast<std::uint32_t>(mine_team));
    return (allied ? match.settings.friendly_phasing : match.settings.enemy_phasing) >= Phasing::DAMAGE;
}

// The fuse once a worm set it off: at its end the dud bag is drawn; a dud
// keeps still with no reach, anything else explodes. Returns whether it
// exploded.
bool burn_fuse(Mine& mine, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    MineBlock& block = mine.block;
    block.fuse_ms = wrapping_sub(block.fuse_ms, FRAME_MS);

    if (block.fuse_ms > 0) {
        // It ticks once a quarter second; the camera looks then too
        // (drawing).
        if (block.fuse_ms / 250 != block.fuse_quarter) {
            queue_sound_at(delivery, mine.entity.block, ids::EffectSample::MINE_TICK, MINE_SOUND_PRIORITY);
        }

        block.fuse_quarter = block.fuse_ms / 250;
        return false;
    }

    const std::uint32_t token = draw_from_bag(match, DUD_BAG, static_cast<std::uint16_t>(draw_match_random(match)));

    if (block.struck != 0 ||
        entity_in_reach(match, mine, wrapping_add(wrapping_mul(block.strength, 2), 10)) == NO_OBJECT ||
        !match.settings.dud_mines || token == 0 || block.never_dud != 0) {
        blow_up(mine, delivery);
        return true;
    }

    block.fuse_ms = 0;
    block.set_off = 0;
    block.dud = 1;
    block.trigger_radius = match.settings.rules().dud_mine_untriggered() ? -1 : 0;
    // A dud fizzles an octave up, and smokes where it is: ten puffs of
    // three draws each.
    queue_sound_at(delivery, mine.entity.block, ids::EffectSample::MINE_DUD, MINE_SOUND_PRIORITY, math::Fixed::ONE_RAW,
                   2 * math::Fixed::ONE_RAW);
    delivery.emit(DudSmoked{
        .x = mine.entity.block.x, .y = mine.entity.block.y, .secondary_random = match.data.random.secondary_random});

    for (int draw = 0; draw < 30; ++draw) {
        draw_secondary_random(match);
    }

    return false;
}

// Message FRAME.
void frame(Mine& mine, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    receive_as_entity(mine.entity, message, delivery);
    EntityBlock& entity = mine.entity.block;
    MineBlock& block = mine.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const Fixed speed_y = entity.speed_y;
    const bool checks = checks_this_frame(mine, match);
    const bool senses = block.proximity_on != 0;
    if (block.arm_ms < 0) {
        // At rest (WA.exe also asks that both speeds be 0, which being at
        // rest implies).
        if (!physically_active(entity)) {
            finish_arming(mine, match);
        }
    } else if (block.arm_ms > 0) {
        block.arm_ms = wrapping_sub(block.arm_ms, FRAME_MS);

        if (block.arm_ms <= 0) {
            finish_arming(mine, match);
        }
    } else if (block.set_off != 0) {
        if (entity.drowned == 0 && burn_fuse(mine, delivery)) {
            return;
        }
    } else if (entity.drowned == 0 && checks && senses) {
        if (const ObjectId setter = entity_in_reach(match, mine, block.trigger_radius); setter != NO_OBJECT) {
            // The turn's snapshot is due, unless one
            // is taken or a replay plays.
            if (match.transient.sync.snapshot_taken == 0 && match.transient.sync.replaying == 0) {
                match.transient.sync.ready = 1;
            }

            queue_sound_at(delivery, entity, ids::EffectSample::MINE_ARM, MINE_SOUND_PRIORITY);
            if (block.launch.team == 0 && takes_setter_team(match)) {
                block.launch.team = owner_team(match, setter);
            }

            draw_late_fuse(mine, match);
            block.set_off = 1;
            block.fuse_quarter = block.fuse_ms / 250;
        }
    }

    if (y.whole() >= match.data.frame.lowest_spawn_y) {
        destroy_mine(delivery, delivery.self());
        return;
    }

    if (physically_active(entity) || block.set_off != 0 || block.arm_ms != 0) {
        touch_handle(match, block.handle_slot);
        record_focus(match, x, y, entity.drowned != 0 ? FocusReason::SUNK_WEAPON : FocusReason::WEAPON);
        hold_physics(match, 12);
    }

    if (entity.drowned != 0) {
        block.bubble_phase += 0x4000;

        while (block.bubble_phase >= Fixed::ONE_RAW) {
            block.bubble_phase -= Fixed::ONE_RAW;
            release_bubble(delivery, {.x = x, .y = y, .sizing = BubbleSizing::HIGH_QUARTER});
        }

        if (block.sunk == 0) {
            entity.collides_with = layer_bit(Layer::WATER);
            block.sunk = 1;
        }
    }

    // Afloat it shows a splash once (drawing), and splashes if it fell in
    // faster than a pixel a frame.
    if (block.floating == 0 && entity.halve_impulse != 0) {
        block.floating = 1;

        if (speed_y.raw() > math::Fixed::ONE_RAW) {
            queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, MINE_SOUND_PRIORITY);
        }
    }

    if (block.floating != 0 && entity.halve_impulse == 0) {
        block.floating = 0;
    }

    if (!physically_active(entity)) {
        block.struck = 0;
    }

    if (entity.state != 0) {
        blow_up(mine, delivery);
    }
}

// Message EXPLOSION: the explosion of a side it passes through leaves it alone; it
// never reports the hit, and before logic version 78 the payload is cleared
// for the objects after it too.
void hit_by_explosion(Mine& mine, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    auto blast = decode<Explosion>(message);
    if (passes_through(match, blast.team, mine.block.launch.team)) {
        return;
    }

    refresh_friction(mine, match);
    clear_reports_for_the_rest(message, match);
    blast.reports = 0;
    const Payload words = encode(blast);
    receive_as_entity(mine.entity,
                      Message{.id = message.id, .sender = message.sender, .payload = words, .size = message.size},
                      delivery);
}

// Message PUSH: as message EXPLOSION, without the payload's word 5.
void hit_by_push(Mine& mine, const Message& message, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    if (passes_through(match, decode<Push>(message).team, mine.block.launch.team)) {
        return;
    }

    refresh_friction(mine, match);
    receive_as_entity(mine.entity, message, delivery);
}

}  // namespace

namespace {

// A mine's construction, told to `heard` as the match runs, to nobody at setup.
ObjectId build_mine(MatchState& match, MatchDelivery* heard, ObjectId owner, const MineSettings& settings,
                    const MineLaunch& launch, bool settle, bool never_dud) {
    Mine mine{};
    mine.entity.block = new_entity_block(match, Layer::MINES, MINE_SHAPE);
    const ObjectId id = add_object(match, owner, std::move(mine));
    keep_immediate_shot_object(match, id);
    join_world(match, id, Layer::MINES);
    Mine& placed = match.objects.get<Mine>(id);
    MineBlock& block = placed.block;
    block.settings = settings;
    block.launch = launch;
    block.handle_slot = take_handle(match);
    touch_handle(match, block.handle_slot);
    block.proximity_on = 1;
    block.strength = settings.strength;
    block.trigger_radius = settings.trigger_radius;
    block.target_layers = settings.target_layers;
    block.fuse_ms = settings.fuse_ms;
    block.arm_ms = settings.arm_ms;
    block.fuse_quarter = settings.fuse_ms / 250;
    block.never_dud = never_dud ? 1 : 0;
    block.check_phase = wrapping_mul(static_cast<std::int32_t>(match.data.frame.frame) % 10, 6554);
    // Placed by the landscape alone, then colliding with its layers.
    placed.entity.block.collides_with = layer_bit(Layer::LANDSCAPE);
    move_to(match, id, launch.x, launch.y);
    EntityBlock& entity = match.objects.get<Mine>(id).entity.block;
    entity.speed_y = launch.speed_y;
    entity.speed_x = launch.speed_x;
    entity.collides_with = placed_layers(match);
    // Its buoyancy, by where it starts: ((x + y) / 256 & 0xFFFF) / 20 + 0.8.
    const std::int32_t start = wrapping_add(launch.y.raw(), launch.x.raw()) / 256;
    entity.buoyancy = Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint16_t>(start)) / 20 + 0xCCCC);
    entity.bounce_x = Fixed::from_raw(0x9999);
    entity.bounce_y = Fixed::from_raw(0x9999);
    entity.friction = {};
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.steps_past_walls = 0;
    entity.targetable = 1;

    // Armed at once, or once it rests: it rubs and steps past walls.
    if (block.arm_ms <= 0) {
        entity.friction = Fixed::from_raw(match.settings.entity_friction);
        entity.steps_past_walls = 1;
    }

    if (settle) {
        // It drops a pixel at a time to what is below or the water, then
        // tilts with the ground.
        Fixed y = launch.y + Fixed::from_int(1);
        for (; y.whole() < match.data.frame.water_level; y += Fixed::from_int(1)) {
            if (find_collision(match, id, launch.x, y, entity.shape, entity.collides_with) != NO_OBJECT) {
                break;
            }

            entity.x = launch.x;
            entity.y = y;
            entity.resting = std::min(entity.resting, 0);
        }

        if (const auto slope = ground_slope(match, id, launch.x, y, 4)) {
            entity.angle = math::atan(Fixed::from_raw(*slope)).units;
        }
    }

    register_mine(match, id, heard);
    return id;
}

}  // namespace

ObjectId construct_mine(MatchDelivery& delivery, ObjectId owner, const MineSettings& settings, const MineLaunch& launch,
                        bool settle, bool never_dud) {
    return build_mine(delivery.context(), &delivery, owner, settings, launch, settle, never_dud);
}

ObjectId construct_mine(MatchState& match, ObjectId owner, const MineSettings& settings, const MineLaunch& launch,
                        bool settle, bool never_dud) {
    return build_mine(match, nullptr, owner, settings, launch, settle, never_dud);
}

void destroy_mine(MatchDelivery& delivery, ObjectId self) {
    forget_mine(delivery.context(), self);
    destroy_entity(delivery, self);
}

std::int32_t mine_respond_to_hit(Mine& mine, ObjectId moving, HitSide direction, MatchDelivery& delivery) {
    refresh_friction(mine, delivery.context());
    return base_respond_to_hit(delivery, mine.entity, moving, direction);
}

bool mine_confirm_hit(Mine& mine, ObjectId other, HitSide direction, MatchDelivery& delivery) {
    const EntityBlock& entity = mine.entity.block;
    const std::int32_t clink = wrapping_add(wrapping_abs(entity.speed_y.raw()), wrapping_abs(entity.speed_x.raw())) / 5;
    if (delivery.context().data.random.quake_shake == 0 && clink != 0) {
        restart_own_sound(delivery, entity, ids::EffectSample::MINE_IMPACT, clink);
    }

    const bool counted = base_confirm_hit(delivery, mine.entity, other, direction);

    if (mine.block.struck != 0 && mine.block.dud != 0) {
        mine.entity.block.state = 1;
    }

    return counted;
}

void mine_push(Mine& mine, Fixed dx, Fixed dy, const MatchState& match) {
    refresh_friction(mine, match);
    mine.entity.block.speed_x += dx;
    mine.entity.block.speed_y += dy;
}

void receive(Mine& mine, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        frame(mine, message, delivery);
        return;
    case MessageId::RENDER:
        // Its sprite and fuse text are drawing.
        return;
    case MessageId::ROUND_OVER:
        mine.block.set_off = 0;
        mine.block.proximity_on = 0;
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(mine, message, delivery);
        return;
    case MessageId::PUSH:
        hit_by_push(mine, message, delivery);
        return;
    default:
        receive_as_entity(mine.entity, message, delivery);
        return;
    }
}

}  // namespace wh::sim
