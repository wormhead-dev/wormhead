// SPDX-License-Identifier: GPL-3.0-or-later
// A crate (the object's handler): it falls, on a parachute or without,
// sinks in the water and goes below the map's bottom; an explosion, a
// strike (message PUSH) or message BLOW_UP_CRATE sets it off.
#include <objects/crate.hh>

#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <objects/fire.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_load.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/match/spawn_keys.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <optional>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;

// Its collision shape, 6 at the base constructor and then 5, or 2 for a
// WEAPONS crate.
constexpr std::uint32_t CRATE_SHAPE = 5;
constexpr std::uint32_t WEAPONS_CRATE_SHAPE = 2;
// What it collides with once placed: the landscape, the standing, moving
// and jumping worms, the crates and the water; the swinging worms under
// the control rules from 2, the floating ones from 8.
constexpr std::uint32_t CRATE_LAYERS = 0x40080E;
// While the parachute is not open: how far it looks below itself before it
// opens it, and after, before it lets go of it.
constexpr std::int32_t OPEN_HEIGHT = 180;
constexpr std::int32_t RELEASE_HEIGHT = 100;
// The priority of a crate's sounds, and of a team's weapons crate's arrival.
constexpr std::int32_t CRATE_SOUND_PRIORITY = 2;
constexpr std::int32_t DONOR_CARD_SOUND_PRIORITY = 8;

// Its fires when it explodes.
constexpr std::int32_t CRATE_FIRE_MS = 3000;
constexpr std::int32_t CRATE_FIRE_GENERATIONS = 5;
// A crate's sheep: what it weighs among the weapons in flight, and its jump.
constexpr std::int32_t SHEEP_WEIGHT = 7;
constexpr std::int32_t SHEEP_SPEED_X = 0x18000;
constexpr std::int32_t SHEEP_SPEED_Y = -0x80000;

CrateState state_of(const Crate& crate) { return static_cast<CrateState>(crate.entity.block.state); }

// How many pixels free below the crate, looking in steps of 16 up to
// `height`.
std::int32_t free_below(MatchState& match, ObjectId self, const EntityBlock& entity, std::int32_t height) {
    std::int32_t below = 0;
    for (; below < height; below += 16) {
        if (find_collision(match, self, entity.x, entity.y + Fixed::from_int(below), entity.shape,
                           entity.collides_with) != NO_OBJECT) {
            break;
        }
    }

    return below;
}

// Its state change.
void set_state(Crate& crate, CrateState state) {
    EntityBlock& entity = crate.entity.block;

    switch (state) {
    case CrateState::DROPPING:
        entity.speed_scale = {};
        crate.block.parachute_wait = 0;
        break;
    case CrateState::PARACHUTE:
        // A TIMED crate's parachute brakes less the faster it is set to fall.
        if (crate.block.contents.kind == CrateKind::TIMED) {
            entity.speed_scale =
                Fixed::from_raw(math::wrapping_mul(crate.block.contents.fall_speed, Fixed::ONE_RAW) / 500 + 0xCCCC);
        } else {
            entity.speed_scale = Fixed::from_raw(0xE8F5);
        }

        break;
    default:
        entity.speed_scale = Fixed::from_raw(Fixed::ONE_RAW);
        break;
    }

    // Its sprite's phase restarts: drawing.
    entity.state = std::to_underlying(state);
}

// The game is over once a crate the mission needs is gone.
void note_ending(MatchState& match, const Crate& crate) {
    if (crate.block.contents.ends_match != 0) {
        match.data.random.game_state = GameState::OVER;
    }
}

// What a weapon in a crate that is not let loose cries as the crate goes off
// (the game's table, by the weapon's number, not its kind).
std::optional<ids::EffectSample> crate_cry(Weapon weapon) {
    using ids::EffectSample;

    switch (weapon) {
    case Weapon::HOMING_PIGEON:
        return EffectSample::PIGEON_COO;
    case Weapon::HOLY_GRENADE:
        return EffectSample::HOLY_GRENADE;
    case Weapon::SALLY_ARMY:
        return EffectSample::SALVATION_ARMY;
    case Weapon::MAD_COW:
        return EffectSample::COW_MOO;
    case Weapon::OLD_WOMAN:
        return EffectSample::OLD_WOMAN;
    case Weapon::DONKEY:
        return EffectSample::HOLY_DONKEY;
    default:
        return std::nullopt;
    }
}

// A weapon in a crate going off. A Sheep, or any weapon under the
// scheme's option bit 1 while the drops leave out the Super Sheep, is let loose:
// a sheep (the match's data's copy of its definition) jumping 8 pixels a frame up and
// 1.5 left or right at random, and its bleat at the crate. Six
// other weapons only cry at the crate. Each sound goes through
// the camera's focus, which is the step's sound queue and the
// crate's place, not a camera move.
void let_loose(const Crate& crate, Weapon weapon, ObjectId launcher, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Rules rules = match.settings.rules();
    if (!drop_weight_kind(weapon, rules) &&
        !(match.data.random.excluded_drop_kind_shift != 0 && (match.settings.weapon_options & 1) != 0)) {
        if (const auto cry = crate_cry(weapon)) {
            queue_sound_at(delivery, crate.entity.block, *cry, CRATE_SOUND_PRIORITY);
        }

        return;
    }

    if (overloads(match, SHEEP_WEIGHT)) {
        // By the rules the match also shows a message (drawing).
        if (!rules.overload_shows_no_message()) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }

    const auto way = draw_from_bag(match, 1, static_cast<std::uint16_t>(draw_match_random(match) >> 8));

    if (launcher == NO_OBJECT) {
        match.unported.note("a crate's sheep without its launcher");
        return;
    }

    const EntityBlock& entity = crate.entity.block;
    LaunchParams launch{};
    launch.x = entity.x;
    launch.y = entity.y;
    launch.speed_x = Fixed::from_raw(way != 0 ? -SHEEP_SPEED_X : SHEEP_SPEED_X);
    launch.speed_y = Fixed::from_raw(SHEEP_SPEED_Y);
    launch.target_x = Fixed::from_raw(Fixed::from_int(match.setup.map_width).raw() / 2);
    launch.target_y = Fixed::from_raw(Fixed::from_int(match.setup.map_height).raw() / 2);
    drop_projectile(delivery, launcher, std::bit_cast<ShotSet>(match.setup.sheep_copy), launch);
    queue_sound_at(delivery, entity, ids::EffectSample::SHEEP_BAA, CRATE_SOUND_PRIORITY);
}

void blow_up(Crate& crate, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId launcher = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    CrateBlock& block = crate.block;
    if (block.contents.kind != CrateKind::TIMED) {
        note_ending(match, crate);
    }

    block.blown_up = 1;

    if (block.contents.kind == CrateKind::TIMED) {
        match.unported.note("a timed crate going off");
        return;
    }

    const EntityBlock& entity = crate.entity.block;
    const AttackBinding binding(match, 0, true);
    explode(delivery, entity.x, entity.y + Fixed::from_int(16), 100, 50, 0, block.blown_up_by);
    // Four fires thrown to the corners from where it stood, and their
    // whoosh.
    throw_fires_to_corners(match, entity.x, entity.y, CRATE_FIRE_MS, CRATE_FIRE_GENERATIONS, block.blown_up_by);
    queue_sound_at(delivery, entity, ids::EffectSample::PETROL, CRATE_SOUND_PRIORITY);
    reveal_contents(crate, match);

    if (block.contents.kind == CrateKind::WEAPON) {
        let_loose(crate, block.contents.weapon, launcher, delivery);
    }

    if (block.contents.kind == CrateKind::WEAPONS) {
        for (std::size_t weapon = 0; weapon < CRATE_CHOICE_COUNT; ++weapon) {
            if (block.contents.weapons.at(weapon) != 0) {
                let_loose(crate, weapon_kind(weapon), launcher, delivery);
            }
        }
    }
}

// Message FRAME.
void frame(Crate& crate, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    const EntityBlock& entity = crate.entity.block;
    CrateBlock& block = crate.block;
    if (physically_active(entity)) {
        touch_handle(match, block.handle_slot);
        record_focus(match, entity.x, entity.y, FocusReason::MOVING_OBJECT);
        hold_physics(match, 12);
    }

    if (entity.drowned != 0 && state_of(crate) != CrateState::SINKING) {
        set_state(crate, CrateState::SINKING);
    }

    if (!physically_active(entity) && block.contents.kind == CrateKind::TIMED && block.fuse_ms != 0) {
        match.unported.note("a timed crate's fuse");
        return;
    }

    if (state_of(crate) == CrateState::BLOWING_UP) {
        blow_up(crate, delivery);
        remove_crate(delivery, self);
        return;
    }

    if (entity.y.whole() >= match.data.frame.lowest_spawn_y) {
        note_ending(match, crate);
        remove_crate(delivery, self);
        return;
    }

    switch (state_of(crate)) {
    case CrateState::DROPPING:
        block.parachute_wait += 1310;

        if (block.parachute_wait >= Fixed::ONE_RAW) {
            set_state(crate, free_below(match, self, entity, OPEN_HEIGHT) < OPEN_HEIGHT ? CrateState::FALLING
                                                                                        : CrateState::PARACHUTE);
        }

        break;
    case CrateState::PARACHUTE:
        if (free_below(match, self, entity, RELEASE_HEIGHT) < RELEASE_HEIGHT) {
            set_state(crate, CrateState::FALLING);
        }

        break;
    case CrateState::SINKING:
        block.bubble_phase += 0x4000;

        while (block.bubble_phase >= Fixed::ONE_RAW) {
            block.bubble_phase -= Fixed::ONE_RAW;
            release_bubble(delivery, {.x = entity.x, .y = entity.y, .sizing = BubbleSizing::LOW_QUARTER});
        }

        break;
    default:
        break;
    }

    // Teams with the crate spy see what it holds.
    for (std::uint32_t team = 1; team <= match.data.teams.team_count; ++team) {
        if ((team_record(match, team).flags & 0x20) != 0) {
            reveal_contents(crate, match);
        }
    }
}

// Message EXPLOSION: it never reports the hit; before logic version 78 the payload
// is cleared for the objects after it too. Any push sets it off.
void hit_by_explosion(Crate& crate, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    auto blast = decode<Explosion>(message);
    clear_reports_for_the_rest(message, match);
    blast.reports = 0;
    const Payload words = encode(blast);
    receive_as_entity(crate.entity,
                      Message{.id = message.id, .sender = message.sender, .payload = words, .size = message.size},
                      delivery);
    const std::int32_t hit = crate.entity.block.impulse_total;
    crate.entity.block.impulse_total = 0;

    if (hit != 0) {
        set_state(crate, CrateState::BLOWING_UP);
        crate.block.blown_up_by = blast.team;
    }
}

}  // namespace

ObjectId spawn_crate(MatchDelivery& delivery, const CrateContents& contents, CrateEntry entry) {
    MatchState& match = delivery.context();
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a crate without its launcher");
        return NO_OBJECT;
    }

    Crate crate{};
    crate.entity.block = new_entity_block(match, Layer::CRATES, 6);
    crate.block.contents = contents;
    CrateContents& held = crate.block.contents;
    if ((held.kind == CrateKind::WEAPON || held.kind == CrateKind::UTILITY) && held.hidden == CrateReveal::KNOWN &&
        crate_kind_of(held.weapon) == CrateKind::UTILITY) {
        held.kind = CrateKind::UTILITY;
    }

    const ObjectId id = add_object(match, owner, std::move(crate));
    join_world(match, id, Layer::CRATES);
    Crate& placed = match.objects.get<Crate>(id);
    CrateBlock& block = placed.block;
    block.handle_slot = take_handle(match);
    touch_handle(match, block.handle_slot);
    ++match.transient.crate_count;

    if (block.contents.kind == CrateKind::TIMED) {
        block.fuse_ms = math::wrapping_mul(block.contents.fuse_seconds, 1000);
    }

    EntityBlock& entity = placed.entity.block;
    // It tests the new shape where the entity is; it collides with
    // nothing yet, so the shape is taken.
    entity.shape = block.contents.kind == CrateKind::WEAPONS ? WEAPONS_CRATE_SHAPE : CRATE_SHAPE;
    // Out of the landscape, 16 pixels at a time.
    entity.collides_with = layer_bit(Layer::LANDSCAPE);
    const Fixed x = block.contents.drop_x;
    Fixed y = block.contents.drop_y;
    while (find_collision(match, id, x, y, entity.shape, entity.collides_with) != NO_OBJECT) {
        y -= Fixed::from_int(16);
    }

    entity.x = x;
    entity.y = y;
    entity.resting = std::min(entity.resting, 0);
    entity.collides_with =
        CRATE_LAYERS | (match.setup.control_rules >= 2 ? 0x20 : 0) | (match.setup.control_rules >= 8 ? 0x10 : 0);
    entity.bounce_x = {};
    entity.bounce_y = Fixed::from_raw(0x8000);
    entity.wind_scale = {};
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.targetable = 1;

    // Its arrival's sound, queued at it.
    if (block.contents.kind == CrateKind::WEAPONS) {
        entity.speed_scale = Fixed::from_raw(Fixed::ONE_RAW);
        entity.state = std::to_underlying(CrateState::FALLING);
        entity.speed_x = {};
        entity.speed_y = Fixed::from_int(-4);
        change_layer(match, id, Layer::UNKNOWN_12);
        queue_sound_of(delivery, id, entity, ids::EffectSample::DONOR_CARD_APPEARS, DONOR_CARD_SOUND_PRIORITY);
    } else {
        switch (entry) {
        case CrateEntry::DROPPED:
            queue_sound_of(delivery, id, entity, ids::EffectSample::TELEPORT, CRATE_SOUND_PRIORITY);
            set_state(placed, CrateState::DROPPING);
            break;
        case CrateEntry::PARACHUTE:
            queue_sound_of(delivery, id, entity, ids::EffectSample::AIR_STRIKE, CRATE_SOUND_PRIORITY);
            set_state(placed, CrateState::PARACHUTE);
            break;
        default:
            match.unported.note("a crate placed on the ground");
            break;
        }
    }

    record_focus(match, entity.x, entity.y, FocusReason::MOVING_OBJECT);
    // Its place in the crate registry and its effects are drawing.
    if (block.contents.counted != 0) {
        match.unported.note("a crate a mission counts, as it is made");
    }

    return id;
}

void reveal_contents(Crate& crate, MatchState& match) {
    CrateContents& contents = crate.block.contents;
    Weapon weapon = Weapon::NONE;
    if (contents.hidden == CrateReveal::FROM_CHOICES) {
        SpawnKeys choices;

        for (std::int32_t index = 0; index < contents.choice_count; ++index) {
            const CrateChoice& choice = contents.choices.at(static_cast<std::size_t>(index));
            choices.entries.push_back({.key = std::to_underlying(choice.weapon), .weight = choice.weight});
        }

        // WA.exe leaves the weapon as it was when the roll finds none.
        weapon = weapon_kind(pick_weighted_key(choices, draw_match_random(match) >> 8).value_or(0));
    } else if (contents.hidden == CrateReveal::FROM_BAG) {
        // Drawn from the crate bag until it is of the crate's kind.
        do {
            weapon = weapon_kind(draw_from_bag(match, 2, static_cast<std::uint16_t>(draw_match_random(match) >> 8)));
        } while (contents.kind != crate_kind_of(weapon));
    } else {
        return;
    }

    contents.weapon = weapon;
    contents.amount = match.setup.weapons.at(weapon_index(weapon)).crate_payload;
    contents.hidden = CrateReveal::KNOWN;
    // The crate registry's copy is drawing.
}

void remove_crate(MatchDelivery& delivery, ObjectId crate_id) {
    MatchState& match = delivery.context();
    const Crate& crate = match.objects.get<Crate>(crate_id);
    if (crate.block.contents.counted != 0) {
        match.unported.note("a crate a mission counts, as it goes");
    }

    release_handle(match, crate.block.handle_slot);
    --match.transient.crate_count;
    destroy_entity(delivery, crate_id);
}

CrateKind crate_kind_of(Weapon weapon) { return utility(weapon) ? CrateKind::UTILITY : CrateKind::WEAPON; }

bool drop_weight_kind(Weapon weapon, Rules rules) {
    switch (weapon) {
    case Weapon::SHEEP_LAUNCHER:
        return rules.sheep_launcher_is_sheep();
    case Weapon::SHEEP:
    case Weapon::SUPER_SHEEP:
    case Weapon::AQUA_SHEEP:
    case Weapon::SHEEP_STRIKE:
        return true;
    default:
        return false;
    }
}

void receive(Crate& crate, const Message& message, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();

    // While the scheme drops several crates after a shot.
    if (match.settings.drops_after_shot != 0 && match.settings.emulation_bucket != 4) {
        crate.block.contents.several_dropped = 1;
    }

    switch (message.id) {
    case MessageId::FRAME:
        receive_as_entity(crate.entity, message, delivery);
        frame(crate, delivery);
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(crate, message, delivery);
        return;
    case MessageId::PUSH:
        set_state(crate, CrateState::BLOWING_UP);
        crate.block.blown_up_by = decode<Push>(message).team;
        return;
    case MessageId::ANNOUNCE:
        // Message ANNOUNCE lets go of the parachute.
        if (state_of(crate) == CrateState::PARACHUTE || state_of(crate) == CrateState::DROPPING) {
            crate.entity.block.bounce_y = Fixed::from_raw(0x3333);
            set_state(crate, CrateState::FALLING);
        }

        return;
    case MessageId::BLOW_UP_CRATE:
        set_state(crate, CrateState::BLOWING_UP);
        return;
    case MessageId::RENDER:
    case MessageId::PRESENTATION:
        // Drawing, and its sprite's phase.
        return;
    default:
        receive_as_entity(crate.entity, message, delivery);
        return;
    }
}

}  // namespace wh::sim
