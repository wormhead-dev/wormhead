// SPDX-License-Identifier: GPL-3.0-or-later
// A team object, the owner of its worms (the team's handler). Most
// messages name a team in their first word; the team keeps those for its
// own and passes them, or some of them, to its worm whose turn it is.
#include <manager/lines.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handlers.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <turn/turn_policy.hh>
#include <weapons/traits.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/girder.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/events/weapon_chosen.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/aim_position.hh>
#include <wh/sim/messages/set_cursor_way.hh>
#include <wh/sim/messages/set_target_handle.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/team_header.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/messages/worm_message.hh>
#include <wh/sim/teams/cursor_view.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <span>

namespace wh::sim {

namespace {
// The cursor starts 32 pixels above the worm, and while the worm waits to be
// placed no lower than 24 above the water.
constexpr std::int32_t CURSOR_ABOVE_WORM = 32;
constexpr std::int32_t CURSOR_ABOVE_WATER = 24;

// The manager's messages the team sends.

bool for_this_team(const Team& team, const Message& message) {
    return decode<TeamHeader>(message).team == team.block.team;
}

// The message reaches the team's worm whose turn it is.
void send_turn_worm(const Team& team, MatchDelivery& delivery, const Message& message) {
    send_registered(delivery, team.block.worm + 16 * team.block.team, RegistryKind::WORM, message);
}

void clear_weapon_traits(Team& team) { team.transient.weapon_traits = {}; }

// The teams' sounds: the end-of-step queue's usual priority, and the
// opening line's.
constexpr std::int32_t TEAM_SOUND_PRIORITY = 8;
constexpr std::int32_t OPENING_LINE_PRIORITY = 3;
// A worm waiting to be placed is this far above the map, or more.
constexpr std::int32_t PLACEMENT_HEIGHT = -655360000;  // -10000 pixels, 16.16

// The entity that holds the keys of the team's worm whose turn it is (in
// WA.exe any entity can), and its id; the turn's start has found it.
const EntityBlock& turn_worm(const Team& team, MatchDelivery& delivery, ObjectId& id) {
    id = find_registered(delivery.objects(), team.block.worm + 16 * team.block.team, RegistryKind::WORM);
    const EntityBase* entity = entity_of(delivery.context(), id);
    assert(entity != nullptr);
    return entity->block;
}

// A sound for the end of the step, heard from the team's worm.
void queue_at_worm(MatchDelivery& delivery, ObjectId id, const EntityBlock& worm, ids::Sound sound) {
    delivery.emit(SoundQueued{.sound = sound, .priority = TEAM_SOUND_PRIORITY, .source = heard_from(id, worm)});
}

// A sound heard from the input cursor where it is now, as WA.exe's callers read
// it to pass on.
SoundSource heard_at_cursor(const MatchState& match) {
    return {.from = Heard::CURSOR, .x = match.transient.cursor.x, .y = match.transient.cursor.y, .object = NO_OBJECT};
}

// The turn's opening line: the team's "yes sir", heard from its worm, or
// from the cursor while the worm waits far above the map to be placed;
// nobody keeps it.
void say_yes_sir(const Team& team, MatchDelivery& delivery) {
    ObjectId id = NO_OBJECT;
    const EntityBlock& worm = turn_worm(team, delivery, id);
    const SoundSource source =
        worm.y.raw() <= PLACEMENT_HEIGHT ? heard_at_cursor(delivery.context()) : heard_from(id, worm);
    delivery.emit(SoundStarted{.sound = ids::SpeechLine{.team = static_cast<std::uint8_t>(team.block.team),
                                                        .line = ids::SpeechCategory::YES_SIR},
                               .priority = OPENING_LINE_PRIORITY,
                               .source = source,
                               .slot = NO_SLOT});
}

// A team still waiting has waited enough.
void end_wait(Team& team, MatchDelivery& delivery) {
    if (team.block.ready_countdown_ms == 0) {
        return;
    }

    team.block.ready_countdown_ms = 0;
    send_registered(delivery, 0, RegistryKind::MANAGER, TeamReady{});
}

// The used weapon's ammo is taken.
void take_owed_ammo(Team& team, MatchState& match) {
    team.block.ammo_owed = 0;
    if (!turn_policy(match).take_reserved_ammo(match, static_cast<std::uint32_t>(team.block.team))) {
        AllianceInventory& inventory =
            match.data.teams
                .inventories[static_cast<std::size_t>(alliance_of(match, static_cast<std::uint32_t>(team.block.team)))];
        std::int32_t& count = inventory.counts[weapon_index(team.block.weapon)];
        if (count > 0) {
            --count;
        }
    }

    team.block.weapon = Weapon::NONE;
}

bool usable_without_aim(const WeaponDef& weapon) {
    const WeaponTraits traits = weapon_traits(weapon);
    return traits.aims_at_point == 0 && traits.aims_with_direction == 0;
}

// The weapon a worm takes when it has none to keep: one fired at once
// while it hangs on in states JET_PACK and NINJA_ROPE..125, one of the team's favoured
// launchers, or the first the team can use that needs no aiming.
Weapon pick_weapon(const Team& team, const MatchState& match, std::int32_t worm) {
    const auto team_index = static_cast<std::uint32_t>(team.block.team);
    const auto& weapons = match.setup.weapons;
    const auto available = [&](std::int32_t weapon) {
        return available_ammo(match, team_index, weapon_kind(weapon)) != 0;
    };
    const WormState state =
        match.data.teams.teams[team_index - 1].worms[static_cast<std::size_t>(worm - 1)].control_state;
    if (keeps_weapon_control(state)) {
        for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
            const WeaponDef& definition = weapons[static_cast<std::size_t>(weapon)];
            if (definition.aim_style == AimStyle::PLACED && available(weapon) && definition.kept != 0 &&
                usable_without_aim(definition)) {
                return weapon_kind(weapon);
            }
        }

        for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
            const WeaponDef& definition = weapons[static_cast<std::size_t>(weapon)];
            if (definition.aim_style == AimStyle::PLACED && available(weapon) && usable_without_aim(definition)) {
                return weapon_kind(weapon);
            }
        }
    }

    if ((match.data.teams.teams[team_index - 1].flags & 4) != 0) {
        for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
            const WeaponDef& definition = weapons[static_cast<std::size_t>(weapon)];

            // WA.exe also asks whether it needs no aim, which these never do
            // (only a charged weapon aims among the aimed ones).
            if (definition.aim_style == AimStyle::AIMED &&
                (firing_mode(definition) == FiringMode::GUNFIRE ||
                 firing_mode(definition) == FiringMode::FIXED_SPEED) &&
                available(weapon) && definition.kept != 0) {
                return weapon_kind(weapon);
            }
        }
    }

    for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
        const WeaponDef& definition = weapons[static_cast<std::size_t>(weapon)];
        if (available(weapon) && definition.kept != 0 && usable_without_aim(definition)) {
            return weapon_kind(weapon);
        }
    }

    return Weapon::NONE;
}

// The worm takes its weapon: the placement weapon while it waits to be
// placed, else the one it kept, else a fresh pick. The manager hears
// message SELECT_WEAPON with it.
void give_worm_weapon(Team& team, MatchDelivery& delivery, std::int32_t worm) {
    MatchState& match = delivery.context();
    const auto team_index = static_cast<std::uint32_t>(team.block.team);
    if (team.block.player < 0 && match.settings.rules().computer_team_chooses_weapon()) {
        match.unported.note("a computer team's weapon choice");
    }

    WormRecord& record = worm_record(match, team_index, static_cast<std::uint32_t>(worm));
    Weapon weapon = Weapon::NONE;
    if (record.control_state == WormState::AWAITING_SPAWN) {
        std::int32_t& placements =
            match.data.teams.inventories[static_cast<std::size_t>(alliance_of(match, team_index))]
                .counts[static_cast<std::size_t>(Weapon::TELEPORT)];
        if (placements >= 0) {
            ++placements;
        }

        weapon = Weapon::TELEPORT;
    } else {
        const auto kept = static_cast<std::int32_t>(record.kept_weapon);
        weapon = kept != 0 && kept < static_cast<std::int32_t>(WEAPON_COUNT) &&
                         match.setup.weapons[static_cast<std::size_t>(kept)].kept != 0
                     ? weapon_kind(kept)
                     : pick_weapon(team, match, worm);
    }

    if (available_ammo(match, team_index, weapon) == 0) {
        weapon = pick_weapon(team, match, worm);
    }

    record.kept_weapon = static_cast<std::uint32_t>(weapon);

    if (weapon == Weapon::NONE) {
        return;
    }

    send_registered(delivery, 0, RegistryKind::MANAGER,
                    SelectWeapon{.team = team.block.team, .worm = worm, .weapon = weapon, .announce = 0},
                    0x408);  // WA.exe's 1032 bytes
}

// Another of the team's worms takes the turn: the worm leaving hears 55,
// the one coming 52, and it takes its weapon.
void switch_worm(Team& team, MatchDelivery& delivery, std::int32_t worm) {
    const MatchState& match = delivery.context();
    clear_weapon_traits(team);
    delivery.emit(CursorReleased{.team = team.block.team});
    const std::int32_t old = team.block.worm;
    team.unhashed.marked = 0;

    if (worm == old || team.block.has_turn == 0) {
        team.block.worm = worm;
        return;
    }

    send_turn_worm(team, delivery, Message{.id = MessageId::TURN_ENDS, .sender = delivery.self()});

    // WA.exe asks again whether the worm changes; the worm leaving cannot
    // change it.
    if (match.settings.rules().switched_worm_reselects()) {
        team.block.reselect_weapon = Weapon::NONE;
    }

    team.block.worm = worm;
    send_turn_worm(team, delivery, Message{.id = MessageId::TURN_STARTS, .sender = delivery.self()});
    delivery.emit(SoundQueued{.sound = ids::EffectSample::WORM_SELECT, .priority = TEAM_SOUND_PRIORITY});
    give_worm_weapon(team, delivery, team.block.worm);
}

// The team's next worm: the next one standing in roster order, or, with
// the scheme's random order, a draw from the team's worm bag.
std::int32_t next_worm(Team& team, MatchState& match) {
    TeamBlock& block = team.block;
    const auto team_index = static_cast<std::uint32_t>(block.team);
    const TeamRecord& record = team_record(match, team_index);
    const std::int32_t count = record.worm_count;
    const auto standing = [&](std::int32_t worm) {
        return worm >= 1 && worm <= 8 && record.worms[static_cast<std::size_t>(worm - 1)].health > 0;
    };

    if (match.settings.worm_select != WormSelect::RANDOM) {
        std::int32_t candidate = block.worm;

        for (std::int32_t tries = 0; tries < count; ++tries) {
            if (++candidate > count) {
                candidate = 1;
            }

            if (standing(candidate)) {
                return candidate;
            }
        }

        return 0;
    }

    const std::int32_t attempts_allowed = 2 * count;
    if (attempts_allowed <= 0) {
        match.data.random.game_state = GameState::FAULT;
        return 0;
    }

    for (std::int32_t attempts = 0;;) {
        std::int32_t picked = 0;

        for (;;) {
            if (block.worm_bag_count <= 0) {
                match.unported.note("a division WA.exe faults on (an empty worm bag)");
                return 0;
            }

            const auto roll = static_cast<std::uint16_t>(draw_match_random(match));
            const auto index = static_cast<std::size_t>(roll % static_cast<std::uint32_t>(block.worm_bag_count));
            picked = block.worm_bag[index];
            block.used_worm_bag[static_cast<std::size_t>(block.used_worm_bag_count)] = picked;
            --block.worm_bag_count;
            ++block.used_worm_bag_count;
            block.worm_bag[index] = block.worm_bag[static_cast<std::size_t>(block.worm_bag_count)];

            if (block.worm_bag_count == 0) {
                for (std::int32_t at = 0; at < block.used_worm_bag_count; ++at) {
                    block.worm_bag[static_cast<std::size_t>(at)] = block.used_worm_bag[static_cast<std::size_t>(at)];
                }

                block.worm_bag_count = block.used_worm_bag_count;
                block.used_worm_bag_count = 0;
            }

            if (match.setup.loose_worm_order != 0 || picked <= count) {
                break;
            }
        }

        const bool same_again = attempts < 2 && picked == block.worm &&
                                turn_policy(match).may_choose_worm(match, static_cast<std::uint32_t>(block.team));
        if (!same_again && standing(picked)) {
            return picked;
        }

        if (++attempts >= attempts_allowed) {
            match.data.random.game_state = GameState::FAULT;
            return 0;
        }
    }
}

// At the team's turn, once its alliance has played a turn, each weapon's
// delay counts down; any weapon that comes free is announced. Returns
// whether the announcement replaces the turn's opening sound.
bool count_down_delays(Team& team, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Rules rules = match.settings.rules();
    const auto team_index = static_cast<std::uint32_t>(team.block.team);
    const auto alliance = static_cast<std::size_t>(alliance_of(match, team_index));
    const std::int32_t turns =
        rules.delays_count_alliance_turns() ? match.data.alliance_turns[alliance] : team.block.turns_taken;
    if (turns <= 1) {
        return false;
    }

    AllianceInventory& inventory = match.data.teams.inventories[alliance];
    std::int32_t freed = 0;

    for (std::size_t weapon = 1; weapon < WEAPON_COUNT; ++weapon) {
        std::int32_t& delay = inventory.flags[weapon];
        if (delay <= 0) {
            continue;
        }

        if (--delay != 0) {
            continue;
        }

        if (!rules.freed_weapons_need_ammo() || inventory.counts[weapon] != 0) {
            ++freed;
        }
    }

    if (freed == 0) {
        return false;
    }

    say_reaction(delivery, -1, team_line_kind(team.block.speech_bank), team_record(match, team_index).name,
                 WEAPONS_FREED_LIST);
    const auto speaker = static_cast<std::uint8_t>(team_index);

    if (!rules.freed_weapons_line_queued()) {
        // Its collect line at once, on the screen.
        delivery.emit(SoundStarted{.sound = ids::SpeechLine{.team = speaker, .line = ids::SpeechCategory::COLLECT},
                                   .priority = TEAM_SOUND_PRIORITY,
                                   .slot = NO_SLOT});
        return false;
    }

    // The crate's chime and the team's drop line, heard from its
    // worm.
    ObjectId id = NO_OBJECT;
    const EntityBlock& worm = turn_worm(team, delivery, id);
    queue_at_worm(delivery, id, worm, ids::EffectSample::COLLECT);
    queue_at_worm(delivery, id, worm, ids::SpeechLine{.team = speaker, .line = ids::SpeechCategory::DROP});
    return true;
}

// Message TURN_STARTS: the team's turn starts.
void turn_starts(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    // The network's and the taskbar's notices are not the match's.
    delivery.forward(relabelled(message, MessageId::LEAVE_WATER));

    if (team.unhashed.target_handle == 0) {
        team.unhashed.target_handle = 1;
    }

    team.block.weapon_choice_open = 1;
    delivery.emit(CursorReleased{.team = team.block.team});
    team.unhashed.marked = 0;

    if (match.data.teams.worm_awaiting_spawn == 0) {
        ++team.block.turns_taken;
        ++match.data.alliance_turns[static_cast<std::size_t>(
            alliance_of(match, static_cast<std::uint32_t>(team.block.team)))];
    }

    // Message FOCUS_WORMS to itself, which it passes on.
    send_children(delivery, FocusWorms{});
    team.block.has_turn = 1;

    if (find_registered(delivery.objects(), team.block.worm + 16 * team.block.team, RegistryKind::WORM) == NO_OBJECT) {
        match.data.random.game_state = GameState::FAULT;
        return;
    }

    send_turn_worm(team, delivery, message);
    const bool announced = count_down_delays(team, delivery);

    if (team.block.player == match.settings.local_player) {
        clear_weapon_traits(team);
    }

    give_worm_weapon(team, delivery, team.block.worm);

    if (team.block.player < 0) {
        match.unported.note("a computer team's turn");
        team.block.computer_level = team.block.computer_level < 15 ? 0 : team.block.computer_level - 15;
        team.block.computer_turn = 1;
        return;
    }

    if (match.settings.ready_seconds != 0) {
        send_registered(delivery, 0, RegistryKind::MANAGER, Wait{});
        team.block.ready_countdown_ms = 1000 * match.settings.ready_seconds;
    }

    if (!announced) {
        say_yes_sir(team, delivery);
    }
}

// Message TURN_ENDS: the team's turn ends.
void turn_ends(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TeamBlock& block = team.block;
    const auto team_index = static_cast<std::uint32_t>(block.team);
    if (block.player < 0 && block.computer_turn != 0) {
        block.computer_level = std::min(block.computer_level + 40, 100);
    }

    if (worm_record(match, team_index, static_cast<std::uint32_t>(block.worm)).control_state != WormState::DEAD) {
        send_turn_worm(team, delivery, message);
    }

    block.has_turn = 0;
    block.worm_done = 0;
    set_active_worm(match, team_index, 0);

    if (block.ammo_owed != 0) {
        take_owed_ammo(team, match);
    }

    block.weapon = Weapon::NONE;
    block.reselect_weapon = Weapon::NONE;
    block.reselect_blocked = 0;
    delivery.emit(CursorReleased{.team = block.team});

    if (block.busy == 0) {
        team.unhashed.marked = 0;
    }

    end_wait(team, delivery);
    std::int32_t frames = 100;
    const Rules rules = match.settings.rules();
    if (rules.placement_turn_end_short() && worm_awaits_placement(match)) {
        frames = 12;
    } else if (rules.blocked_worm_holds_physics()) {
        // A worm of a team in play in state IDLE_BLOCKED.
        const TeamRegion& teams = match.data.teams;
        for (std::uint32_t other = 0; other < teams.team_count && other < 6; ++other) {
            const TeamRecord& record = teams.teams[other];
            if (record.eliminated != 0 || record.worm_count <= 0) {
                continue;
            }

            const auto worms = std::span(record.worms)
                                   .first(static_cast<std::size_t>(
                                       std::min(record.worm_count, static_cast<std::int32_t>(record.worms.size()))));

            if (std::ranges::any_of(
                    worms, [](const WormRecord& worm) { return worm.control_state == WormState::IDLE_BLOCKED; })) {
                frames = 36;
            }
        }
    }

    hold_physics(match, frames);

    if (block.player < 0) {
        match.unported.note("a computer team's end of turn");
    }
}

// Message WEAPON_USED: the team's worm used its weapon; the weapon's ammo is owed,
// and the drop in its shots is announced.
void weapon_used(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    team.block.ammo_owed = 1;
    const auto used = decode<WeaponUsed>(message);
    if (used.repeats_pending != 0 && used.burst_shots > 1) {
        AllianceInventory& inventory =
            match.data.teams
                .inventories[static_cast<std::size_t>(alliance_of(match, static_cast<std::uint32_t>(team.block.team)))];
        std::int32_t& count = inventory.counts[weapon_index(team.block.weapon)];
        if (count > 0) {
            --count;
        }
    }

    const std::int32_t shots = used.shot_limit;
    if (shots > 1) {
        const std::int32_t gap = shots - used.shots;
        say(delivery, team_line_kind(team.block.speech_bank), gap > 1 && match.setup.plural_speech != 0 ? 0 : 1,
            count_left_text(gap, match.setup.plural_speech != 0));
    }

    if (used.shots == used.shot_limit) {
        delivery.emit(CursorReleased{.team = team.block.team});
    }

    delivery.forward(message);
}

// Message WEAPON_PUT_AWAY: the weapon is done with; the weapon to take next turn is
// chosen, and its ammo taken.
void weapon_done(Team& team, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TeamBlock& block = team.block;
    const auto team_index = static_cast<std::uint32_t>(block.team);
    const WormRecord& record = worm_record(match, team_index, static_cast<std::uint32_t>(block.worm));
    if (record.health <= 0) {
        block.reselect_weapon = Weapon::NONE;
    } else if (weapon_def(match.setup, block.weapon).kept != 0) {
        block.reselect_weapon = available_ammo(match, team_index, block.weapon) != 0 ? block.weapon : Weapon::NONE;
    } else {
        block.reselect_weapon = pick_weapon(team, match, block.worm);
    }

    if (block.ammo_owed != 0) {
        take_owed_ammo(team, match);
    }

    delivery.emit(CursorReleased{.team = block.team});
    clear_weapon_traits(team);

    if (team.unhashed.target_handle == 0 && match.settings.rules().done_weapon_sets_target_handle()) {
        team.unhashed.target_handle = 1;
    }
}

// The team aims its weapon with the cursor, which starts over the worm.
void take_cursor(const Team& team, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const TeamBlock& block = team.block;
    const auto team_index = static_cast<std::uint32_t>(block.team);
    MatchCursor& cursor = match.transient.cursor;
    if (worm_record(match, team_index, static_cast<std::uint32_t>(block.worm)).control_state ==
        WormState::AWAITING_SPAWN) {
        // No lower than above the water, and the camera on it.
        const std::int32_t lowest = math::wrapping_mul(
            math::wrapping_sub(match.data.frame.water_level, CURSOR_ABOVE_WATER), math::Fixed::ONE_RAW);
        if (cursor.y.raw() > lowest) {
            cursor.y = math::Fixed::from_raw(lowest);
        }

        reset_focus(delivery, ALL_FOCUS_REASONS);
        set_focus(match, cursor.x, cursor.y);
        delivery.emit(CursorTaken{.team = block.team, .y = lowest, .awaiting_spawn = true});
        return;
    }

    // The worm's position query.
    const ObjectId worm = find_registered(delivery.objects(), block.worm + 16 * block.team, RegistryKind::WORM);
    if (worm == NO_OBJECT) {
        match.unported.note("the cursor over a team without its worm (WA.exe reads a worm that is not there)");
        return;
    }

    const EntityBlock& entity = delivery.objects().get<Worm>(worm).entity.block;
    cursor.x = entity.x;
    cursor.y = math::Fixed::from_raw(math::wrapping_sub(entity.y.raw(), CURSOR_ABOVE_WORM * math::Fixed::ONE_RAW));
    delivery.emit(CursorTaken{.team = block.team, .x = cursor.x.raw(), .y = cursor.y.raw()});
}

// Messages SELECT_WEAPON and WEAPON_SCAN: a weapon is chosen (SELECT_WEAPON), or aimed with (WEAPON_SCAN), by
// the team whose turn it is.
void weapon_chosen(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TeamBlock& block = team.block;
    const auto team_index = static_cast<std::uint32_t>(block.team);
    const Rules rules = match.settings.rules();
    // 128's words are command 51's.
    const auto choice = decode<SelectWeapon>(message);
    const Weapon weapon = choice.weapon;
    // The worm's record as WA.exe reads it: a team with no worm chosen yet
    // (worm 0) reads the dwords before its first record.
    const auto record_word = [&](std::size_t field) {
        return worm_record_word(match, team_index, static_cast<std::int32_t>(block.worm), field);
    };

    if (rules.weapon_choice_checked()) {
        if (block.weapon_choice_open == 0) {
            return;
        }

        if (weapon != Weapon::TELEPORT &&
            static_cast<WormState>(record_word(offsetof(WormRecord, control_state))) == WormState::AWAITING_SPAWN) {
            return;
        }
    }

    if (block.has_turn == 0) {
        return;
    }

    // By the rules Damage x2, the Crate Spy, Double Time and the Crate
    // Shower are not chosen.
    if (rules.utilities_not_chosen() && weapon >= Weapon::DAMAGEX2 && weapon <= Weapon::CRATE_SHOWER) {
        return;
    }

    if (block.worm_done != 0 || record_word(offsetof(WormRecord, turn_running)) != 0) {
        return;
    }

    if (std::to_underlying(weapon) < 0 || std::to_underlying(weapon) >= static_cast<std::int32_t>(WEAPON_COUNT) ||
        available_ammo(match, team_index, weapon) == 0) {
        return;
    }

    if (!rules.weapon_choice_ignores_rope()) {
        const ObjectId worm = find_registered(delivery.objects(), block.worm + 16 * block.team, RegistryKind::WORM);
        if (worm == NO_OBJECT) {
            match.data.random.game_state = GameState::FAULT;
            return;
        }

        bool busy = false;
        delivery.call(worm, [&](auto& object, MatchDelivery&) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                busy =
                    !(object.block.rope_flying == 0 || (rules.used_rope_frees_choice() && object.block.rope_used != 0));
            }
        });

        if (busy) {
            return;
        }
    }

    if (message.id == MessageId::WEAPON_SCAN) {
        team.transient.aim_weapon = weapon;
        return;
    }

    delivery.emit(WeaponChosen{.team = block.team, .weapon = weapon, .announce = choice.announce});
    block.weapon = weapon;
    const WeaponDef& definition = weapon_def(match.setup, weapon);
    if (definition.kept != 0) {
        // The owner's team is this team (word 0 was checked); WA.exe checks
        // it is 1..6 anyway.
        const std::int32_t owner_worm = choice.worm;
        if (owner_worm >= 1 && owner_worm <= 8) {
            worm_record(match, static_cast<std::uint32_t>(block.team), static_cast<std::uint32_t>(owner_worm))
                .kept_weapon = static_cast<std::uint32_t>(weapon);
        }
    }

    block.crate_pinged = 0;

    if (match.transient.sync.replaying == 0) {
        team.transient.weapon_traits = weapon_traits(definition);

        if (block.busy == 0) {
            team.unhashed.marked = 0;
        }

        delivery.emit(CursorReleased{.team = block.team});
        // A player's weapon aimed at a point or with a direction is aimed
        // with the cursor; by the rules not while the retreat
        // runs (the manager's round query, its word 5). The camera is drawing.
        const WeaponTraits& traits = team.transient.weapon_traits;

        if ((block.player == match.settings.local_player || block.player >= 0) &&
            (traits.aims_at_point != 0 || traits.aims_with_direction != 0) &&
            !(rules.retreat_holds_cursor() &&
              turn_policy(match).retreat_runs(match, match.objects.get<Manager>(match.objects.root()).turn,
                                              static_cast<std::uint32_t>(block.team)))) {
            take_cursor(team, delivery);
        }

        // The Girder and the Bridge kit keep the cursor where their picture
        // fits.
        if (weapon == Weapon::GIRDER || weapon == Weapon::BRIDGEKIT) {
            if (const auto limits = girder_cursor_limits(match, team)) {
                MatchCursor& cursor = match.transient.cursor;
                const CursorPoint kept = kept_in_view(*limits, {.x = cursor.x.raw(), .y = cursor.y.raw()});
                cursor = {.x = math::Fixed::from_raw(kept.x), .y = math::Fixed::from_raw(kept.y)};
                delivery.emit(*limits);
            } else {
                match.unported.note("a girder's cursor without its target image");
            }
        }
    }

    delivery.forward(message);
}

// A weapon the team asked for while its worm was busy is selected once the
// worm's turn is no longer running, if the team still has it.
void apply_pending_reselect(Team& team, MatchDelivery& delivery) {
    TeamBlock& block = team.block;
    if (block.has_turn == 0 || block.reselect_blocked != 0) {
        block.reselect_weapon = Weapon::NONE;
        return;
    }

    if (block.reselect_weapon == Weapon::NONE) {
        return;
    }

    MatchState& match = delivery.context();
    const auto team_index = static_cast<std::uint32_t>(block.team);
    if (worm_record(match, team_index, static_cast<std::uint32_t>(block.worm)).turn_running != 0) {
        return;
    }

    if (available_ammo(match, team_index, block.reselect_weapon) != 0) {
        send_manager(delivery, SelectWeapon{.team = block.team, .worm = block.worm, .weapon = block.reselect_weapon});
    }

    block.reselect_weapon = Weapon::NONE;
}

// A tick a little higher for each
// second left, not while a recording plays, and in a game with a network
// only for this machine's team. wh-sim plays no live network game, so
// every team's ticks are heard.
void ready_tick(MatchDelivery& delivery, std::int32_t seconds) {
    if (delivery.context().settings.plays_recording) {
        return;
    }

    delivery.emit(SoundQueued{.sound = ids::EffectSample::PAUSE_TICK,
                              .priority = TEAM_SOUND_PRIORITY,
                              .pitch = math::Fixed::from_raw(0x13333 - (seconds << 16) / 24)});
}

// The wait message WAIT started counts down, ticking each of its
// last three seconds and its end; when it is over the manager hears message
// 97.
void tick_ready_countdown(Team& team, MatchDelivery& delivery) {
    TeamBlock& block = team.block;
    if (block.ready_countdown_ms == 0) {
        return;
    }

    block.ready_countdown_ms = math::wrapping_sub(block.ready_countdown_ms, FRAME_MS);

    if (block.ready_countdown_ms <= 0) {
        block.ready_countdown_ms = 0;
        ready_tick(delivery, 0);
        send_manager(delivery, TeamReady{});
        return;
    }

    const std::int32_t left = block.ready_countdown_ms;
    if (left <= 3000 && block.previous_ready_countdown_ms / 1000 != left / 1000) {
        ready_tick(delivery, (left + 999) / 1000);
    }

    block.previous_ready_countdown_ms = block.ready_countdown_ms;
}

// On a drawn match, the team whose turn it is takes this machine's R as a
// wish for the turn's instant replay.
void poll_replay_key(const Team& team, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (match.setup.has_display && team.block.has_turn != 0 && match.transient.replay_wanted == 0 &&
        match.local_input.team_replay_key) {
        match.transient.replay_wanted = 1;
        delivery.emit(LocalRequestTaken{.request = LocalRequest::TEAM_REPLAY_KEY});
    }
}

// Message FRAME: the worms first, then the team's own frame work. After message AIM_POSITION
// the camera looks at the cursor, wherever it is by then; centring it on the
// worm with the camera key is a frontend's.
void frame(Team& team, const Message& message, MatchDelivery& delivery) {
    delivery.forward(message);
    apply_pending_reselect(team, delivery);

    if (team.transient.aim_shown != 0) {
        const MatchCursor& cursor = delivery.context().transient.cursor;
        record_focus(delivery.context(), cursor.x, cursor.y, FocusReason::CURSOR);
        team.transient.aim_shown = 0;
    }

    poll_replay_key(team, delivery);
    tick_ready_countdown(team, delivery);
}

// The one participant below build 583 on an older match: its
// placements are probed before their step.
bool old_participant(const MatchState& match, std::int32_t player) {
    const auto& marks = match.setup.participant_below_build_583;
    return static_cast<std::size_t>(player) < marks.size() && marks[static_cast<std::size_t>(player)] != 0;
}

// Per team: whether this machine sees the team. A played recording, or a
// match with no participants, sees every team; otherwise a team is seen when
// it shares a slot with the local player's teams: by its own slot by the
// rules, by every slot of its player's teams before. A team without a player
// is seen only in a played recording.
bool team_seen(const Settings& settings, std::int32_t team) {
    const RosterTeam& roster = settings.roster.at(static_cast<std::size_t>(team - 1));
    if (roster.player < 0) {
        return settings.plays_recording;
    }

    if (settings.participant_count == 0 || settings.plays_recording) {
        return true;
    }

    const auto slots_of = [&](std::int32_t player) {
        std::uint32_t mask = 0;

        for (std::size_t index = 0; index < settings.team_count; ++index) {
            if (settings.roster[index].player == player) {
                mask |= 1U << (settings.roster[index].speech_bank & 31U);
            }
        }

        return mask;
    };
    const std::uint32_t mine =
        settings.rules().team_seen_by_own_slot() ? 1U << (roster.speech_bank & 31U) : slots_of(roster.player);
    return (mine & slots_of(settings.local_player)) != 0;
}

// Message SET_TARGET: the cursor's target for the weapon in hand. For the Teleport
// it moves to where the worm fits there, and a place the worm does not fit
// leaves it as it was; the Girder and the Bridge Kit check where the girder
// fits. Another weapon only keeps it. The message goes on to the worm with
// the target it now has.
void target_chosen(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const TeamBlock& block = team.block;
    const Rules rules = match.settings.rules();
    auto target = decode<SetTarget>(message);
    const Weapon weapon = block.weapon;
    // Whether the target was placed: the Teleport's needs room for the worm,
    // a girder room for itself. A placed target sparkles, but a girder's
    // only where it was checked.
    bool placed = true;
    bool sparkles = false;

    switch (weapon) {
    case Weapon::NONE:
    case Weapon::GIRDER:
    case Weapon::BRIDGEKIT:
    case Weapon::TELEPORT:
    case Weapon::DONKEY: {
        // An invisible team's target is checked only where the team is
        // seen.
        if ((team_record(match, static_cast<std::uint32_t>(block.team)).flags & 8) != 0 &&
            !team_seen(match.settings, block.team)) {
            break;
        }

        if (!rules.targets_checked()) {
            sparkles = true;
            break;
        }

        const ObjectId worm = find_worm(delivery.objects(), block.team, block.worm);
        if (worm == NO_OBJECT) {
            break;
        }

        if (weapon == Weapon::TELEPORT) {
            // A target without a direction also marks the team's cursor:
            // the local input's.
            const auto clearance = find_clearance(match, worm, math::Fixed::from_int(target.target_x),
                                                  math::Fixed::from_int(target.target_y));
            placed = clearance.has_value();
            sparkles = placed;

            if (clearance) {
                target.target_x = static_cast<std::int16_t>(clearance->x.whole());
                target.target_y = static_cast<std::int16_t>(clearance->y.whole());
            }

            MatchCursor& cursor = match.transient.cursor;
            cursor.x = math::Fixed::from_raw(math::wrapping_mul(std::int32_t{target.target_x}, math::Fixed::ONE_RAW));
            cursor.y = math::Fixed::from_raw(math::wrapping_mul(std::int32_t{target.target_y}, math::Fixed::ONE_RAW));
            delivery.emit(CursorPlaced{.team = block.team,
                                       .x = cursor.x.raw(),
                                       .y = cursor.y.raw(),
                                       .place_when_ready = target.direction == 0,
                                       .from_aim = false});
        } else if ((weapon == Weapon::GIRDER || weapon == Weapon::BRIDGEKIT) &&
                   (!rules.handleless_girder_needs_no_place() || target.handle != 0)) {
            // Whether the girder fits there (and a sound, drawing).
            placed = girder_fits(match, worm, target.handle, target.target_x, target.target_y);
            sparkles = placed;
        } else if (weapon != Weapon::GIRDER && weapon != Weapon::BRIDGEKIT) {
            sparkles = true;
        }

        break;
    }
    default:
        team.unhashed.mark_x = math::wrapping_mul(target.target_x, math::Fixed::ONE_RAW);
        team.unhashed.mark_y = math::wrapping_mul(target.target_y, math::Fixed::ONE_RAW);
        team.unhashed.marked = 1;
        team.unhashed.mark_kept = 0;
        break;
    }

    if (sparkles) {
        delivery.emit(TargetSparkled{
            .x = math::Fixed::from_raw(math::wrapping_mul(std::int32_t{target.target_x}, math::Fixed::ONE_RAW)),
            .y = math::Fixed::from_raw(math::wrapping_mul(std::int32_t{target.target_y}, math::Fixed::ONE_RAW)),
            .colour = block.speech_bank});
    }

    // The cursor stays up while the worm keeps a weapon aimed with it in use,
    // and by the rules for a target not placed, which beeps at the cursor.
    const WormState state =
        worm_record(match, static_cast<std::uint32_t>(block.team), static_cast<std::uint32_t>(block.worm))
            .control_state;
    const bool keeps_cursor =
        team.transient.weapon_traits.uses_cursor != 0 &&
        ((state == WormState::KNOCKED && match.settings.super_weapons != SuperWeapons::OFF &&
          rules.knocked_super_worm_keeps_cursor()) ||
         state == WormState::AIMING || state == WormState::AWAITING_SPAWN || keeps_weapon_control(state));
    if (!keeps_cursor) {
        if (placed || !rules.unplaced_target_beeps()) {
            delivery.emit(CursorReleased{.team = block.team});
        } else {
            warning_beep(delivery, heard_at_cursor(match));
        }
    }

    // WA.exe rewrites the words in the sender's buffer; the copy here carries
    // the rest of the buffer as it was.
    Payload words = encode(target);
    const std::size_t given = std::min(message.payload.size(), words.size());
    const std::size_t kept = std::min(given, WORDS_IN<SetTarget>);
    std::ranges::copy(message.payload.first(given).subspan(kept), words.begin() + static_cast<std::ptrdiff_t>(kept));
    delivery.forward(Message{
        .id = message.id, .sender = message.sender, .payload = std::span(words).first(given), .size = message.size});
}

}  // namespace

void receive(Team& team, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TeamBlock& block = team.block;

    switch (message.id) {
    case MessageId::FRAME:
        frame(team, message, delivery);
        return;
    case MessageId::PRESENTATION:
        // The team panel's highlight eases (drawing); the worms ease their aim.
        delivery.forward(message);
        return;
    case MessageId::AIM_POSITION:
        // Where the turn's worm aims, for the camera and the cursor.
        if (for_this_team(team, message)) {
            const auto aim = decode<AimPosition>(message);
            MatchCursor& cursor = match.transient.cursor;
            cursor.x = math::Fixed::from_raw(math::wrapping_mul(aim.x, math::Fixed::ONE_RAW));
            cursor.y = math::Fixed::from_raw(math::wrapping_mul(aim.y, math::Fixed::ONE_RAW));
            team.transient.aim_shown = 1;
            delivery.emit(CursorPlaced{.team = block.team,
                                       .x = cursor.x.raw(),
                                       .y = cursor.y.raw(),
                                       .place_when_ready = false,
                                       .from_aim = true});
        }

        return;
    case MessageId::SET_TARGET_HANDLE:
        if (for_this_team(team, message)) {
            team.unhashed.target_handle = decode<SetTargetHandle>(message).value;
        }

        return;
    case MessageId::SET_CURSOR_WAY:
        if (for_this_team(team, message)) {
            const std::int32_t direction = decode<SetCursorWay>(message).direction;
            if (!match.settings.rules().cursor_way_checked() || direction == 1 || direction == -1) {
                team.unhashed.cursor_way = direction;
                delivery.emit(CursorTurned{.team = block.team, .way = direction});
            }
        }

        return;
    case MessageId::ARM_POSITION_LOCK:
    case MessageId::CAPTURE_POSITION_LOCK:
        if (!match.settings.rules().position_lock_to_worm()) {
            delivery.forward(message);
            return;
        }

        [[fallthrough]];
    case MessageId::WALK_LEFT:
    case MessageId::WALK_RIGHT:
    case MessageId::AIM_UP:
    case MessageId::AIM_DOWN:
    case MessageId::FACE_LEFT:
    case MessageId::FACE_RIGHT:
    case MessageId::JUMP:
    case MessageId::BACKFLIP:
    case MessageId::FIRE:
    case MessageId::FIRE_RELEASED:
        if (for_this_team(team, message) && block.worm_done == 0 && block.has_turn != 0) {
            if (turn_policy(match).blocks_action(match, static_cast<std::uint32_t>(block.team), message.id)) {
                return;
            }

            if (message.id == MessageId::FIRE) {
                const bool pending = team.unhashed.marked != 0;
                block.computer_turn = 0;

                if (pending) {
                    team.unhashed.mark_kept = 1;
                }
            }

            send_turn_worm(team, delivery, message);
        }

        return;
    case MessageId::SWIM:
        if (for_this_team(team, message)) {
            delivery.forward(message);
        }

        return;
    case MessageId::SURRENDER:
        if (for_this_team(team, message)) {
            if (match.settings.rules().surrender_leaves_water()) {
                delivery.forward(relabelled(message, MessageId::LEAVE_WATER));
            }

            team_record(match, static_cast<std::uint32_t>(block.team)).eliminated = 1;
            delivery.forward(message);
        }

        return;
    case MessageId::SET_FUSE:
    case MessageId::SET_COUNT:
    case MessageId::SET_BOUNCE:
        if (for_this_team(team, message) && block.worm_done == 0 && block.has_turn != 0 &&
            worm_record(match, static_cast<std::uint32_t>(block.team), static_cast<std::uint32_t>(block.worm))
                    .turn_running == 0) {
            if (!turn_policy(match).blocks_action(match, static_cast<std::uint32_t>(block.team), message.id)) {
                delivery.forward(message);
            }
        }

        return;
    case MessageId::SET_TARGET:
        if (for_this_team(team, message) && decode<SetTarget>(message).worm == block.worm && block.worm_done == 0 &&
            block.has_turn != 0) {
            if (turn_policy(match).blocks_action(match, static_cast<std::uint32_t>(block.team), message.id)) {
                return;
            }

            target_chosen(team, message, delivery);
        }

        return;
    case MessageId::SELECT_WEAPON:
    case MessageId::WEAPON_SCAN:
        if (for_this_team(team, message)) {
            if (turn_policy(match).blocks_action(match, static_cast<std::uint32_t>(block.team), message.id)) {
                return;
            }

            weapon_chosen(team, message, delivery);
        }

        return;
    case MessageId::TURN_STARTS:
        if (for_this_team(team, message)) {
            turn_starts(team, message, delivery);
        }

        return;
    case MessageId::WORM_DONE:
        if (for_this_team(team, message)) {
            send_turn_worm(team, delivery, message);
            block.worm_done = 1;
        }

        return;
    case MessageId::WORM_FREE:
        if (for_this_team(team, message)) {
            send_turn_worm(team, delivery, message);
            block.worm_done = 0;
            // The local team's sound channels stay held through the turn, so
            // its weapon traits are not cleared here.
        }

        return;
    case MessageId::TURN_ENDS:
        if (for_this_team(team, message)) {
            turn_ends(team, message, delivery);
        }

        return;
    case MessageId::RETREAT_STARTS:
    case MessageId::RETREAT_ENDS:
        if (for_this_team(team, message)) {
            block.reselect_blocked = message.id == MessageId::RETREAT_STARTS ? 1 : 0;
        }

        delivery.forward(message);
        return;
    case MessageId::SWITCH_WORM:
        if (for_this_team(team, message)) {
            const std::int32_t worm = decode<SwitchWorm>(message).worm;
            // WA.exe takes any number: with the turn it reads and writes the
            // worm's record wherever the number points, and without it the
            // later lookups of the team's worm do. Its own matches never
            // name one past the eight.
            if (worm < 1 || worm > 8) {
                match.unported.note("command 63 for a worm past the eight");
                return;
            }

            switch_worm(team, delivery, worm);
        }

        return;
    case MessageId::NEXT_WORM: {
        if (!for_this_team(team, message)) {
            return;
        }

        if (block.worm_done != 0 && match.settings.rules().done_worm_blocks_next_worm()) {
            return;
        }

        if (!match.settings.worm_choice_keeps_wait) {
            end_wait(team, delivery);
        }

        const std::int32_t worm = next_worm(team, match);
        if (worm != 0) {
            switch_worm(team, delivery, worm);
        } else if (!match.settings.rules().no_next_worm_no_error() &&
                   match.data.random.game_state != GameState::FAULT) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }
    case MessageId::ACTIVATE:
    case MessageId::CLOSE_WEAPON_CHOICE:
        block.weapon_choice_open = message.id == MessageId::ACTIVATE ? 1 : 0;
        delivery.forward(message);
        return;
    case MessageId::KEY_PRESSED:
        if (for_this_team(team, message)) {
            end_wait(team, delivery);
            delivery.forward(message);
        }

        return;
    case MessageId::WEAPON_USED:
        if (for_this_team(team, message)) {
            weapon_used(team, message, delivery);
        }

        return;
    case MessageId::WEAPON_PUT_AWAY:
        if (for_this_team(team, message)) {
            weapon_done(team, delivery);
        }

        return;
    case MessageId::PROJECTILE_LAUNCHED:
        ++block.busy;
        return;
    case MessageId::CRATE_PINGED:
        if (for_this_team(team, message) && block.crate_pinged == 0) {
            block.crate_pinged = 1;
            delivery.emit(decode<CratePinged>(message));

            // The beep of a homing shot locking on, heard from the shot that
            // told it.
            if (const EntityBase* const shot = entity_of(delivery.context(), message.sender); shot != nullptr) {
                queue_sound_of(delivery, message.sender, shot->block, ids::EffectSample::WEAPON_HOMING,
                               TEAM_SOUND_PRIORITY);
            }
        }

        return;
    case MessageId::PROJECTILE_GONE:
        if (block.busy-- == 1) {
            team.unhashed.marked = 0;
        }

        return;
    case MessageId::FLIGHT_STARTED:
        if (for_this_team(team, message)) {
            ++block.walking_shots;
        }

        return;
    case MessageId::FLIGHT_ENDED:
        if (for_this_team(team, message)) {
            --block.walking_shots;
        }

        return;
    case MessageId::DETONATOR_ARMED:
        if (for_this_team(team, message)) {
            ++block.detonators_out;
        }

        return;
    case MessageId::DETONATOR_GONE:
        if (for_this_team(team, message)) {
            --block.detonators_out;
        }

        return;
    case MessageId::ROUND_END_BEGINS:
        if (block.has_turn != 0) {
            send_turn_worm(team, delivery, message);
        }

        return;
    case MessageId::TIMEOUT:
        delivery.emit(CursorReleased{.team = block.team});
        clear_weapon_traits(team);

        if (team.unhashed.mark_kept == 0) {
            team.unhashed.marked = 0;
        }

        if (block.ammo_owed != 0 && match.settings.rules().timeout_takes_owed_ammo()) {
            take_owed_ammo(team, match);
        }

        block.weapon = Weapon::NONE;
        block.reselect_weapon = Weapon::NONE;

        if (!match.settings.worm_select_after_moving) {
            turn_policy(match).set_worm_choice(match, static_cast<std::uint32_t>(block.team), false);
        }

        return;
    case MessageId::SHOT_STOPPED:
        if (for_this_team(team, message)) {
            ++team.transient.stopped_shots;
        }

        return;
    case MessageId::STOPPED_SHOT_GONE:
        if (for_this_team(team, message)) {
            --team.transient.stopped_shots;
        }

        return;
    case MessageId::INPUT_SCAN:
        team.transient.aim_weapon = block.weapon;
        return;
    case MessageId::TARGET_SCAN:
        if (for_this_team(team, message) && decode<TargetScan>(message).worm == block.worm && block.worm_done == 0 &&
            block.has_turn != 0 && team.transient.aim_weapon == Weapon::TELEPORT && block.player >= 0 &&
            old_participant(match, block.player)) {
            delivery.forward(message);
        }

        return;
    case MessageId::RENDER:
    case MessageId::PRODUCE_INPUT:
    case MessageId::POINTER_MOVED:
    case MessageId::DISPLAY_FRAME:
        // Drawing, the local input, the pointer's move and the displayed frame:
        // nothing for the team's state.
        if (message.id == MessageId::RENDER || message.id == MessageId::PRODUCE_INPUT) {
            delivery.forward(message);
        }

        return;
    case MessageId::DETONATE_OWED:
        // For the team whose turn it is, its input's next Detonate.
        if (for_this_team(team, message) && block.has_turn != 0) {
            delivery.emit(DetonateQueued{.team = block.team});
        }

        return;
    default:
        delivery.forward(message);
        return;
    }
}

}  // namespace wh::sim
