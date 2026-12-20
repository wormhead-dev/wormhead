// SPDX-License-Identifier: GPL-3.0-or-later
// A worm taking crates.
#include <worms/worm_pickup.hh>

#include <manager/lines.hh>
#include <manager/turn.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <objects/crate.hh>
#include <teams/team_records.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/crate_bonus.hh>
#include <wh/sim/messages/crate_collected.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/status_line.hh>
#include <wh/sim/messages/utility_effect.hh>

#include <cstddef>
#include <optional>
#include <utility>

namespace wh::sim {

namespace {

// How far a crate may be from the worm, each way.
constexpr std::int32_t REACH = 0x200000;
// A team speaking Russian queues its pickup's sounds at priority
// 8.
constexpr std::int32_t PICKUP_SOUND_PRIORITY = 8;

// Its speech bank is "Russian".
bool speaks_russian(const MatchState& match, std::uint32_t team) { return match.setup.russian_speech.at(team - 1); }

struct Found {
    ObjectId crate = NO_OBJECT;
    CrateContents contents{};
};

// Whether an entity is on a crate's layer within reach of the worm.
bool crate_in_reach(const EntityBlock& entity, const EntityBlock& worm) {
    const Layer layer = entity.layer;
    if (layer != Layer::CRATES && layer != Layer::UNKNOWN_12) {
        return false;
    }

    return math::wrapping_abs(math::wrapping_sub(worm.x.raw(), entity.x.raw())) < REACH &&
           math::wrapping_abs(math::wrapping_sub(worm.y.raw(), entity.y.raw())) < REACH;
}

// The first crate within reach in the world's list, its hidden weapon
// drawn and its contents read (its contents query); a TIMED crate is
// passed over.
std::optional<Found> find_crate(MatchState& match, ObjectId self, const EntityBlock& worm) {
    const SlotList& entities = match.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const ObjectId id = entities[index];
        const EntityBase* const entity = entity_of(match, id);
        if (entity == nullptr || id == self || !crate_in_reach(entity->block, worm)) {
            continue;
        }

        auto* const crate = std::get_if<Crate>(&match.objects.at(id).kind);
        if (crate == nullptr) {
            match.unported.note("a worm touching an object of layer 11 or 12 that is no crate");
            continue;
        }

        reveal_contents(*crate, match);

        if (crate->block.contents.kind != CrateKind::TIMED) {
            return Found{.crate = id, .contents = crate->block.contents};
        }
    }

    return std::nullopt;
}

// WORMHEAD's hidden move (realtime.hh): every crate within reach, but a TIMED
// one, is claimed for the collecting team, its contents left hidden.
void claim_crates(MatchState& match, ObjectId self, const EntityBlock& at, std::uint32_t team) {
    for (const ObjectId id : match.world.entities.slots()) {
        const EntityBase* const entity = entity_of(match, id);
        if (entity == nullptr || id == self || !crate_in_reach(entity->block, at)) {
            continue;
        }

        const auto* const crate = std::get_if<Crate>(&match.objects.at(id).kind);
        if (crate != nullptr && crate->block.contents.kind != CrateKind::TIMED) {
            claim_crate(match, id, team);
        }
    }
}

// Under SettingsBlock::instant_utilities the Damage x2, the Crate
// Spy, the Double Time and the Crate Shower act at once, unless the team has
// a worm in play that is not waiting to be placed (from logic version 484
// placed or not). Whether it did.
bool used_at_once(MatchDelivery& delivery, std::uint32_t team, std::uint32_t slot, Weapon weapon) {
    MatchState& match = delivery.context();

    // The Crate Shower is the last weapon (WA.exe checks 70 too).
    if (!match.settings.instant_utilities || weapon < Weapon::DAMAGEX2) {
        return false;
    }

    if (team_record(match, team).active_worm != 0 &&
        (!worm_awaits_placement(match) || !match.settings.rules().instant_utilities_while_placing())) {
        return false;
    }

    if (inventory_of(match, team).flags.at(weapon_index(weapon)) == 0) {
        send_manager(delivery, UtilityEffect{.team = static_cast<std::int32_t>(team),
                                             .slot = static_cast<std::int32_t>(slot),
                                             .code = weapon});
    }

    return true;
}

// The alliance's count grows by the amount, or
// becomes endless for a negative one; an endless count stays.
void add_to_count(MatchState& match, std::uint32_t team, std::int32_t amount, Weapon weapon) {
    std::int32_t& count = inventory_of(match, team).counts.at(weapon_index(weapon));
    if (count < 0) {
        return;
    }

    count = amount >= 0 ? math::wrapping_add(count, amount) : -1;
}

void take_weapon(MatchDelivery& delivery, std::uint32_t team, std::uint32_t slot, std::int32_t amount, Weapon weapon) {
    if (!used_at_once(delivery, team, slot, weapon)) {
        add_to_count(delivery.context(), team, amount, weapon);
    }
}

// The line naming what was taken, in
// the team's voice: the count and the weapon's name, or from logic version
// 94 the name alone for a crate's endless supply.
void announce(MatchDelivery& delivery, std::uint32_t team, Weapon weapon, std::int32_t amount, bool name_alone) {
    const std::int32_t voice = team_line_kind(delivery.context().settings.roster.at(team - 1).speech_bank);
    const Payload words =
        encode(StatusLineWords{.line = {.team = static_cast<std::int32_t>(team), .team_only = 1, .kind = voice},
                               .text = {.kind = LineTextKind::WEAPONS_TAKEN,
                                        .id = std::to_underlying(weapon),
                                        .number = amount,
                                        .shown = name_alone ? 0 : 1}});
    delivery.send(delivery.objects().root(), message(delivery, MessageId::STATUS_LINE, words, PAYLOAD_SIZE));
}

// The rest of the pickup, for the crate found: taken by worm `slot` of `team` for the
// delivering entity `at`.
CrateKind take_crate(MatchDelivery& delivery, const Found& found, const EntityBlock& at, std::uint32_t team,
                     std::uint32_t slot, bool* double_time) {
    MatchState& match = delivery.context();
    const CrateContents& contents = found.contents;
    CrateKind taken = CrateKind::NONE;
    switch (contents.kind) {
    case CrateKind::WEAPON:
    case CrateKind::UTILITY:
        take_weapon(delivery, team, slot, contents.amount, contents.weapon);
        taken = CrateKind::WEAPON;
        announce(delivery, team, contents.weapon, contents.amount, false);

        if (double_time != nullptr && contents.weapon == Weapon::DOUBLE_TIME) {
            *double_time = true;
        }

        break;
    case CrateKind::HEALTH: {
        WormRecord& record = worm_record(match, team, slot);

        // The damage waiting is compared signed.
        if (!match.settings.rules().health_crate_waits_for_damage() ||
            record.health >= static_cast<std::int32_t>(record.pending_damage)) {
            record.health = math::wrapping_add(record.health, contents.health);
            say(delivery, team_line_kind(match.settings.roster.at(team - 1).speech_bank), 0,
                LineText{.kind = LineTextKind::HEALTH_GAIN, .number = contents.health});
        }

        taken = CrateKind::HEALTH;
        break;
    }
    case CrateKind::WEAPONS:
        for (std::size_t weapon = 0; weapon < CRATE_CHOICE_COUNT; ++weapon) {
            const std::int32_t amount = contents.weapons.at(weapon);
            if (amount == 0) {
                continue;
            }

            take_weapon(delivery, team, slot, amount, weapon_kind(weapon));
            // The alliance of the team that left it loses them.
            inventory_of(match, static_cast<std::uint32_t>(contents.left_by)).counts.at(weapon) = 0;
            announce(delivery, team, weapon_kind(weapon), amount,
                     match.settings.rules().endless_pickup_named_alone() && amount < 0);

            if (double_time != nullptr && weapon == weapon_index(Weapon::DOUBLE_TIME)) {
                *double_time = true;
            }
        }

        taken = CrateKind::WEAPONS;
        break;
    default:
        break;
    }

    remove_crate(delivery, found.crate);
    // The pickup's sound: a donor card's chime in the collector's own slot.
    // From logic version 35 a team whose speech is Russian queues the crate's
    // chime and its collect line at the collector, priority 8; any other
    // team's line goes in the collector's own slot.
    const ids::SpeechLine collect_line{.team = static_cast<std::uint8_t>(team), .line = ids::SpeechCategory::COLLECT};

    if (contents.kind == CrateKind::WEAPONS) {
        restart_own_sound(delivery, at, ids::EffectSample::DONOR_CARD_COLLECT, math::Fixed::ONE_RAW);
    } else if (match.settings.rules().russian_pickup_queued() && speaks_russian(match, team)) {
        queue_sound_at(delivery, at, ids::EffectSample::COLLECT, PICKUP_SOUND_PRIORITY);
        queue_sound_at(delivery, at, collect_line, PICKUP_SOUND_PRIORITY);
    } else {
        restart_own_sound(delivery, at, collect_line, math::Fixed::ONE_RAW);
    }

    send_manager(delivery,
                 CrateCollected{
                     .team = static_cast<std::int32_t>(team), .worm = static_cast<std::int32_t>(slot), .kind = taken});
    WormRecord& record = worm_record(match, team, slot);

    if (taken == CrateKind::WEAPON) {
        ++record.pickups_kind_1;
    } else if (taken == CrateKind::HEALTH) {
        ++record.pickups_kind_2;
    } else if (taken == CrateKind::WEAPONS) {
        ++record.pickups_kind_5;
    }

    send_manager(delivery, CrateBonus{.figure = static_cast<std::int32_t>(contents.several_dropped),
                                      .seconds = static_cast<std::int32_t>(contents.seconds)});
    return taken;
}

}  // namespace

CrateKind collect_crate(Worm& worm, MatchDelivery& delivery, bool* double_time) {
    return collect_crate(delivery, worm.entity.block, worm.block.team, worm.block.slot, double_time);
}

CrateKind collect_crate(MatchDelivery& delivery, const EntityBlock& at, std::uint32_t team, std::uint32_t slot,
                        bool* double_time) {
    MatchState& match = delivery.context();
    if (move_phase(match)) {
        claim_crates(match, delivery.self(), at, team);
        return CrateKind::NONE;
    }

    const std::optional<Found> found = find_crate(match, delivery.self(), at);
    if (!found) {
        return CrateKind::NONE;
    }

    return take_crate(delivery, *found, at, team, slot, double_time);
}

CrateKind take_claimed_crate(Worm& worm, MatchDelivery& delivery, ObjectId crate) {
    MatchState& match = delivery.context();
    auto* const node = match.objects.find(crate);
    auto* const object = node == nullptr || node->removed ? nullptr : std::get_if<Crate>(&node->kind);
    if (object == nullptr) {
        return CrateKind::NONE;
    }

    // Its hidden weapon is drawn now, from the match's generator.
    reveal_contents(*object, match);
    return take_crate(delivery, Found{.crate = crate, .contents = object->block.contents}, worm.entity.block,
                      worm.block.team, worm.block.slot, nullptr);
}

std::int32_t collect_crates(Worm& worm, MatchDelivery& delivery) {
    if (worm.block.pickup_scan_pending == 0) {
        return 0;
    }
    MatchState& match = delivery.context();
    if (hidden_turn(match) && !move_phase(match)) {
        worm.block.pickup_scan_pending = 0;
        return 0;
    }

    std::int32_t taken = 0;

    if (collect_crate(worm, delivery, nullptr) != CrateKind::NONE) {
        do {
            ++taken;
        } while (delivery.context().settings.rules().collects_every_crate_in_reach() &&
                 collect_crate(worm, delivery, nullptr) != CrateKind::NONE);
    }

    return taken;
}

}  // namespace wh::sim
