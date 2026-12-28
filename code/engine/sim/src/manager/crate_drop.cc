// SPDX-License-Identifier: GPL-3.0-or-later
// The crate after a turn; the periodic crate: the Crate
// Shower's; and the scheme's every 250 frames.
#include <manager/crate_drop.hh>

#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <manager/turn.hh>
#include <match/countdowns.hh>
#include <match/draws.hh>
#include <objects/crate.hh>
#include <objects/drop_point.hh>
#include <teams/team_records.hh>
#include <weapons/traits.hh>
#include <world/entities.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match/spawn_keys.hh>

#include <cstddef>
#include <optional>
#include <utility>

namespace wh::sim {

namespace {

// The weapons a crate may hold: kinds 1..70 (the loop's bound).
constexpr std::int32_t LAST_DROPPABLE = 70;
constexpr std::int32_t FIRST_UTILITY = 62;
// A crate this high above the map falls with its parachute open.
constexpr math::Fixed PARACHUTE_HEIGHT = math::Fixed::from_int(-100);
// The drop weight the scheme's option bit 2 gives the sheep.
constexpr std::int32_t SHEEP_WEIGHT = 400;

// The tokens of the crate bag (pair 3).
constexpr std::int32_t WEAPON_TOKEN = 1;
constexpr std::int32_t HEALTH_TOKEN = 2;
constexpr std::int32_t UTILITY_TOKEN = 4;

// The Crate Shower: a crate each 4000 ms; by the rules the physics runs
// while it lasts.
constexpr std::int32_t SHOWER_INTERVAL_MS = 4000;

// From SettingsBlock::emulation_bucket at 19 the drop every 250 frames drops
// the scheme's count.
constexpr std::int8_t PERIODIC_REPEATS_FROM = 19;

// The lists stop at 70, the last utility.
bool is_utility(std::int32_t weapon) { return weapon >= FIRST_UTILITY; }

// Whether the team's alliance may have the weapon from a crate: its count
// is not withheld, and its delay is over (at most 1 while the alliance has
// had a turn, from logic version 406 on the plain list).
bool team_may_take(const MatchState& match, std::int32_t team, std::int32_t weapon, bool delay_rule) {
    const auto team_number = static_cast<std::uint32_t>(team);
    if (available_ammo(match, team_number, weapon_kind(weapon)) < 0) {
        return false;
    }

    const auto alliance = static_cast<std::size_t>(alliance_of(match, team_number));
    const std::uint32_t allowed = delay_rule && match.data.alliance_turns.at(alliance) != 0 ? 1 : 0;
    return static_cast<std::uint32_t>(inventory_of(match, team_number).flags.at(static_cast<std::size_t>(weapon))) <=
           allowed;
}

// Whether the scheme's option bit 2 raises the weapon's weight.
bool sheep_raised(const MatchState& match, std::int32_t weapon) {
    return match.data.random.excluded_drop_kind_shift != 0 && (match.settings.weapon_options & 4) != 0 &&
           drop_weight_kind(weapon_kind(weapon), match.settings.rules());
}

std::int32_t drop_weight(const MatchState& match, std::int32_t weapon) {
    return match.setup.weapons.at(static_cast<std::size_t>(weapon)).drop_weight;
}

// The list holds 71, more than the 70 weapons
// looked at, each once.
void add_choice(SpawnKeys& list, std::int32_t weapon, std::int32_t weight) {
    list.entries.push_back({.key = weapon, .weight = weight});
}

// The plain list, of weapons that are not super weapons: the utilities
// for a utility crate, the others for a weapon crate.
SpawnKeys plain_list(const MatchState& match, std::int32_t team, std::int32_t token) {
    SpawnKeys list;
    const bool select_worm_super = match.setup.select_worm_super != 0;
    // The sheep the participant rule withholds.
    const std::int32_t withheld =
        std::to_underlying(Weapon::AQUA_SHEEP) - (match.settings.withholds_super_sheep ? 1 : 0);

    for (std::int32_t weapon = 1; weapon <= LAST_DROPPABLE; ++weapon) {
        if (super_weapon(weapon_kind(weapon), select_worm_super)) {
            continue;
        }

        if (token == WEAPON_TOKEN ? is_utility(weapon) : !is_utility(weapon)) {
            continue;
        }

        if (weapon == withheld || !team_may_take(match, team, weapon, match.settings.rules().crate_lists_by_team())) {
            continue;
        }

        if (sheep_raised(match, weapon)) {
            add_choice(list, weapon, SHEEP_WEIGHT);
        } else if (const std::int32_t weight = drop_weight(match, weapon); weight > 0) {
            add_choice(list, weapon, weight);
        }
    }

    return list;
}

// The rich list, of the super weapons; by the rules a raised sheep
// weighs four times its weight.
SpawnKeys rich_list(const MatchState& match, std::int32_t team) {
    SpawnKeys list;
    const bool select_worm_super = match.setup.select_worm_super != 0;
    const Rules rules = match.settings.rules();

    for (std::int32_t weapon = 1; weapon <= LAST_DROPPABLE; ++weapon) {
        if (!super_weapon(weapon_kind(weapon), select_worm_super)) {
            continue;
        }

        const std::int32_t weight = drop_weight(match, weapon);
        if (weight == 0) {
            continue;
        }

        std::int32_t value = weight;

        if (rules.crate_lists_by_team()) {
            if (!team_may_take(match, team, weapon, true)) {
                continue;
            }

            if (sheep_raised(match, weapon)) {
                if (!rules.rich_sheep_four_times()) {
                    add_choice(list, weapon, SHEEP_WEIGHT);
                    continue;
                }

                value = math::wrapping_mul(weight, 4);
            }
        }

        if (value > 0) {
            add_choice(list, weapon, value);
        }
    }

    return list;
}

// The weapon from the list, or under the scheme's hidden crates the list
// itself. False when there is none.
bool fill_weapon(MatchState& match, const SpawnKeys& list, CrateContents& contents) {
    if (match.settings.hidden_crates) {
        if (list.entries.empty()) {
            return false;
        }

        contents.hidden = CrateReveal::FROM_CHOICES;
        contents.choice_count = static_cast<std::int32_t>(list.entries.size());

        for (std::size_t index = 0; index < list.entries.size(); ++index) {
            contents.choices.at(index) = {.weapon = weapon_kind(list.entries[index].key),
                                          .weight = list.entries[index].weight};
        }

        return true;
    }

    const std::optional<std::int32_t> weapon = pick_weighted_key(list, draw_match_random(match) >> 8);
    if (!weapon) {
        return false;
    }

    contents.weapon = weapon_kind(*weapon);
    contents.amount = match.setup.weapons.at(static_cast<std::size_t>(*weapon)).crate_payload;
    return true;
}

}  // namespace

bool drop_crate(MatchDelivery& delivery, std::int32_t team, bool announce) {
    MatchState& match = delivery.context();

    // The weapon pick returns at once without a next team, before its
    // draw.
    if (team == 0) {
        return false;
    }

    if (match.transient.crate_count >= match.settings.crate_limit) {
        return false;
    }

    const std::uint32_t draw = draw_match_random(match);

    if (match.data.random.bags[6].remaining == 0) {
        return false;
    }

    const auto token = static_cast<std::int32_t>(draw_from_bag(match, 3, static_cast<std::uint16_t>(draw >> 16)));
    if (token == 0) {
        return false;
    }

    const std::optional<DropPoint> point = find_drop_point(match, true, true);
    if (!point) {
        return false;
    }

    CrateContents contents{};
    contents.drop_x = point->x;
    contents.drop_y = point->y;
    Manager& manager = match.objects.get<Manager>(match.objects.root());
    ManagerTurnBlock& turn = manager.turn;
    const bool rich = turn.drops >= 5 * (turn.rich_drops + 1) && match.settings.super_weapons_available &&
                      match.data.frame.frame - turn.rich_drop_frame > 9000 && (draw_match_random(match) & 0x70000) == 0;
    if (rich) {
        if (!fill_weapon(match, rich_list(match, team), contents)) {
            return false;
        }

        contents.kind = CrateKind::WEAPON;
        ++turn.rich_drops;
        turn.rich_drop_frame = match.data.frame.frame;
    } else if (token == HEALTH_TOKEN) {
        if (turn.sudden_death_turns != 0 || turn.sudden_death != 0) {
            return false;
        }

        contents.kind = CrateKind::HEALTH;
        contents.health = match.settings.crate_health;
    } else {
        if (token == WEAPON_TOKEN || token == UTILITY_TOKEN) {
            if (!fill_weapon(match, plain_list(match, team, token), contents)) {
                return false;
            }

            contents.kind = static_cast<CrateKind>(token);
        }

        ++turn.drops;
    }

    // A line is said, and the camera looks; a crate of weapons or utilities,
    // announced or not, clacks on the screen.
    if (announce) {
        say_random_line(delivery, MATCH_LINE,
                        contents.kind == CrateKind::HEALTH    ? HEALTH_CRATE_LIST
                        : contents.kind == CrateKind::UTILITY ? UTILITY_CRATE_LIST
                                                              : WEAPON_CRATE_LIST);
    }

    if (contents.kind != CrateKind::HEALTH) {
        queue_screen_sound(delivery, ids::EffectSample::SHOTGUN_RELOAD);
    }

    spawn_crate(delivery, contents, contents.drop_y <= PARACHUTE_HEIGHT ? CrateEntry::PARACHUTE : CrateEntry::DROPPED);
    turn.drop_announced = 1;
    hold_physics(match, 12);
    return true;
}

void shower_crate(Manager& manager, MatchDelivery& delivery) {
    shower_crate(delivery, manager.turn.crate_shower_timer_ms, manager.turn.crate_shower_left);
}

void shower_crate(MatchDelivery& delivery, std::int32_t& timer_ms, std::uint32_t& left) {
    MatchState& match = delivery.context();
    if (!match.settings.rules().shower_lets_physics_settle()) {
        keep_physics_running(match);
    }

    timer_ms = math::wrapping_sub(timer_ms, FRAME_MS);

    if (timer_ms > 0) {
        return;
    }

    timer_ms = SHOWER_INTERVAL_MS;
    const std::optional<DropPoint> point = find_drop_point(match, false, true);
    if (!point) {
        left = 0;
        return;
    }

    const std::uint32_t draw = draw_match_random(match);

    if (match.data.random.bags[4].remaining == 0) {
        match.unported.note("a division WA.exe faults on (the crate shower's empty bag)");
        return;
    }

    const std::uint32_t token = draw_from_bag(match, 2, static_cast<std::uint16_t>(draw >> 8));
    if (token >= match.setup.weapons.size()) {
        match.unported.note("a crate shower's weapon past the table");
        return;
    }

    const Weapon weapon = weapon_kind(token);
    CrateContents contents{};
    contents.drop_x = point->x;
    contents.drop_y = point->y;

    if (!match.settings.hidden_crates) {
        // A weapon crate, which the crate makes a utility crate for a
        // utility.
        contents.kind = CrateKind::WEAPON;
        contents.amount = weapon_def(match.setup, weapon).crate_payload;
        contents.weapon = weapon;
    } else {
        contents.kind = crate_kind_of(weapon);
        contents.hidden = CrateReveal::FROM_BAG;
    }

    spawn_crate(delivery, contents, CrateEntry::DROPPED);
    --left;
}

void drop_periodic_crates(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    // Nothing falls while a crate moves: under SettingsBlock::early_emulation
    // an entity in the crates' list, otherwise one built as a crate.
    const SlotList& entities = match.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const EntityBase* const entity = entity_of(match, entities[index]);
        if (entity == nullptr) {
            continue;
        }

        const bool crate = settings.early_emulation ? entity->block.layer == Layer::CRATES
                                                    : kind_tag_of(match, entities[index]) == KindTag::CRATE;
        if (crate && (entity->block.speed_x.raw() != 0 || entity->block.speed_y.raw() != 0)) {
            return;
        }
    }

    // The weapon pick returns at once without a next team.
    const std::int32_t team = peek_next_turn_team(manager, match);
    if (team == 0) {
        return;
    }

    // The repeated weapon pick drops one for a count of 0, and otherwise the
    // count, all announced under SettingsBlock::early_emulation. Its first is
    // announced too when SettingsBlock::emulation_bucket is 4, which here it is
    // only under SettingsBlock::early_emulation.
    if ((settings.emulation_bucket < PERIODIC_REPEATS_FROM && !settings.early_emulation) ||
        settings.drops_after_shot == 0) {
        drop_crate(delivery, team, true);
        return;
    }

    for (std::int32_t left = settings.drops_after_shot; left > 0; --left) {
        drop_crate(delivery, team, settings.early_emulation);
    }
}

}  // namespace wh::sim
