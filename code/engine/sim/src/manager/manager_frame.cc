// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own frame work, after everything below it has had message FRAME:
// the standings and their health bars, the rising water, the rain of
// projectiles, the earthquake and the sky's flash. The camera's scroll and
// the kill feed's display are drawing.
#include <manager/manager_frame.hh>

#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <manager/standings.hh>
#include <match/countdowns.hh>
#include <match/draws.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_load.hh>
#include <weapons/weapon_settings.hh>
#include <world/entity_sound.hh>
#include <world/terrain_undo.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>

#include <algorithm>
#include <cstdlib>
#include <span>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The game's rain: a shot weighs 7 among the weapons in flight.
constexpr std::int32_t RAIN_SHOT_WEIGHT = 7;
constexpr std::int32_t RAIN_SOUND_PRIORITY = 8;

// The panel's slide, the fullest team's health, the standings' own frame and
// a queued team reaction.
void tick_standings_frame(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerFrameBlock& frame = manager.frame;
    if (frame.panel_hide_delay != 0) {
        --frame.panel_hide_delay;

        if (frame.panel_hide_delay == 0) {
            frame.panel_target = 0;
        }
    }

    // The fullest team's health (with this turn's damage, by the rules)
    // sets the health bars' full width.
    for (std::int32_t team = 1; team <= frame.team_count; ++team) {
        const TeamRecord& record = team_record(match, static_cast<std::uint32_t>(team));
        const auto worms = std::span(record.worms)
                               .first(static_cast<std::size_t>(
                                   std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()))));
        std::int32_t sum = 0;

        if (!match.settings.rules().bars_count_pending_damage()) {
            if (record.eliminated == 0) {
                for (const WormRecord& worm : worms) {
                    sum = wrapping_add(sum, worm.health);
                }
            }
        } else {
            for (const WormRecord& worm : worms) {
                sum = wrapping_add(sum, worm.health);
            }

            if (record.eliminated == 0) {
                for (const WormRecord& worm : worms) {
                    sum = wrapping_add(sum, static_cast<std::int32_t>(worm.pending_damage));
                }
            }
        }

        match.data.frame.most_team_health = std::max(sum, match.data.frame.most_team_health);
    }

    const std::int32_t target = frame.panel_target;
    if (wrapping_abs(wrapping_sub(target, frame.panel_shown)) <= 0x1999) {
        frame.panel_shown = target;
    } else {
        if (frame.panel_shown < target) {
            frame.panel_shown += 0xCCC;
        }

        if (frame.panel_shown > target) {
            frame.panel_shown -= 0xCCC;
        }
    }

    // A team that started to drop and the last team that bounced sound
    // after the standings' frame.
    const bool dropped = standings_drop_began(match);
    const std::int32_t bounce = tick_standings(match);
    if (dropped) {
        queue_screen_sound(delivery, ids::EffectSample::TEAM_DROP);
    }

    if (bounce != 0) {
        queue_screen_sound(delivery, ids::EffectSample::TEAM_BOUNCE, MANAGER_SOUND_PRIORITY, UNIT_SOUND, bounce);
    }

    // A queued team reaction is said unless the team is passive, which keeps
    // it queued.
    const std::int32_t team = match.transient.queued_team_reaction;
    if (team >= 1 && team <= static_cast<std::int32_t>(match.settings.roster.size())) {
        const RosterTeam& roster = match.settings.roster[static_cast<std::size_t>(team - 1)];
        if (roster.passive == 0) {
            say_reaction(delivery, -4, team_line_kind(roster.speech_bank),
                         team_record(match, static_cast<std::uint32_t>(team)).name, QUEUED_TEAM_LIST);
            match.transient.queued_team_reaction = 0;
        }
    } else if (team != 0) {
        match.unported.note("a queued reaction of a team past the roster");
    }
}

// The water rises to its target a pixel row at a time; each row it covers
// is wiped from the landscape's collision mask.
void rise_water(Manager& manager, MatchState& match) {
    ManagerFrameBlock& frame = manager.frame;
    if (frame.water_rise_progress < 0) {
        return;
    }

    const auto part = static_cast<std::int32_t>((static_cast<std::int64_t>(frame.water_rise_progress) *
                                                 wrapping_sub(frame.water_rise_to, frame.water_rise_from)) >>
                                                16);
    const std::int32_t target = wrapping_add(frame.water_rise_from, part) >> 16;
    CollisionMask& mask = match.landscape.mask;
    while (match.data.frame.water_level > target) {
        const std::int32_t row = --match.data.frame.water_level;
        // The undo saves the row first.
        save_terrain_undo(match, 0, row, mask.width, math::wrapping_add(row, 1));

        if (row >= 0 && row < mask.height) {
            for (std::int32_t column = 0; column < mask.width; ++column) {
                mask.rows[static_cast<std::size_t>(row) * mask.stride + static_cast<std::size_t>(column / 8)] &=
                    static_cast<std::uint8_t>(~(1u << (column % 8)));
            }
        }
    }

    match.world.water.water_level = match.data.frame.water_level;
    // The lowest a worm may be is 200 px under the water, the map's top plus
    // 768 at least.
    std::int32_t ceiling = math::wrapping_mul(match.data.frame.water_level + 160, Fixed::ONE_RAW);
    const std::int32_t limit = wrapping_add(match.setup.map_top.raw(), 0x3000000);
    ceiling = std::max(ceiling, limit);

    if (match.settings.rules().spawn_floor_capped() && (ceiling >> 16) + 40 >= 0x8000) {
        ceiling = 0x7FD70000;
    }

    match.data.frame.lowest_spawn_y = static_cast<std::int16_t>(ceiling >> 16) + 40;

    // The rise's frames: WA.exe's multiply wraps, and its division faults on 0 (a
    // length of 0, or of INT_MIN, whose product wraps to 0).
    const std::int32_t rise_frames = wrapping_mul(FRAMES_A_SECOND, frame.water_rise_seconds);
    if (rise_frames == 0) {
        match.unported.note("a division WA.exe faults on (the water's rise)");
        return;
    }

    frame.water_rise_progress = wrapping_add(frame.water_rise_progress, Fixed::ONE_RAW / rise_frames);

    if (frame.water_rise_progress >= Fixed::ONE_RAW) {
        frame.water_rise_progress = -1;
    }

    keep_physics_running(match);
}

// An event's strength rises and falls over its length: twice the distance
// of its progress from the nearer end.
std::int32_t event_strength(std::int32_t progress) {
    return progress >= 0x8000 ? 2 * (0x10000 - progress) : 2 * progress;
}

// Eases a strength toward its target by 3276 a frame and keeps it in 0..1.
std::int32_t ease_strength(std::int32_t current, std::int32_t target) {
    if (current < target) {
        current += 3276;
    }

    if (current > target) {
        current -= 3276;
    }

    return current < 0 ? 0 : current > Fixed::ONE_RAW ? Fixed::ONE_RAW : current;
}

// An event's rumble: sounds 4 and 5 looped at priority 10, held at its
// strength in two of the manager's fields.
void hold_rumble(MatchDelivery& delivery, std::int32_t strength, ManagerSound low, ManagerSound high) {
    constexpr std::int32_t RUMBLE_PRIORITY = 10;

    for (const auto& [sound, field] :
         {std::pair{ids::EffectSample::NUKE_PART1, low}, std::pair{ids::EffectSample::NUKE_PART2, high}}) {
        delivery.emit(SoundHeld{.sound = sound,
                                .loop = true,
                                .priority = RUMBLE_PRIORITY,
                                .volume = math::Fixed::from_raw(strength),
                                .source = {},
                                .slot = manager_slot(delivery.self(), field)});
    }
}

// The earthquake; its strength times 8 shakes resting entities, and its
// rumble follows it.
void tick_quake(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerFrameBlock& frame = manager.frame;
    if (frame.quake_progress < 0) {
        frame.quake_target = {};
    } else {
        keep_physics_running(match);
        frame.quake_target = math::Fixed::from_raw(event_strength(frame.quake_progress) + 13107);

        const std::int32_t quake_frames = wrapping_mul(FRAMES_A_SECOND, frame.quake_seconds);
        if (quake_frames == 0) {
            match.unported.note("a division WA.exe faults on (the earthquake's length)");
            return;
        }

        frame.quake_progress = wrapping_add(frame.quake_progress, Fixed::ONE_RAW / quake_frames);

        if (frame.quake_progress >= Fixed::ONE_RAW) {
            frame.quake_progress = -1;
        }
    }

    frame.quake = math::Fixed::from_raw(ease_strength(frame.quake.raw(), frame.quake_target.raw()));
    hold_rumble(delivery, frame.quake.raw(), ManagerSound::QUAKE_LOW, ManagerSound::QUAKE_HIGH);
    match.data.random.quake_shake = math::wrapping_mul(8, frame.quake.raw());
}

// It (the screen's shake before it is drawing): a rain of projectiles
// drops a shot of its weapon each interval, and up to 99 ms more, from
// above the map, leaning by up to two pixels in each one it starts above,
// with the Armageddon's sound for half of them; when the weapons in
// flight weigh too much it waits for the next.
void rain(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerFrameBlock& frame = manager.frame;
    if (frame.rain_left == 0) {
        return;
    }

    frame.rain_timer_ms = wrapping_sub(frame.rain_timer_ms, FRAME_MS);

    if (frame.rain_timer_ms > 0) {
        return;
    }

    const HandlingScope<MatchState> of_team(match, object_of_team(match, frame.rain_parameter));
    const std::uint32_t delay = (draw_match_random(match) & 0xFFFF) % 100;
    frame.rain_timer_ms =
        wrapping_add(frame.rain_timer_ms, wrapping_add(frame.rain_interval_ms, static_cast<std::int32_t>(delay)));
    const Rules rules = match.settings.rules();

    if (overloads(match, RAIN_SHOT_WEIGHT)) {
        // By the rules the match also shows a message (drawing).
        if (!rules.overload_shows_no_message()) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }

    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a rain's shot without its launcher");
        return;
    }

    if (std::to_underlying(frame.rain_weapon) < 0 ||
        std::cmp_greater_equal(std::to_underlying(frame.rain_weapon), match.setup.weapons.size())) {
        match.unported.note("a rain of a weapon past the table");
        return;
    }

    const WeaponDef& weapon = weapon_def(match.setup, frame.rain_weapon);
    const std::uint32_t across = draw_match_random(match) & 0xFFFF;

    if (match.setup.map_width == 0) {
        match.unported.note("a division WA.exe faults on (the rain's map width)");
        return;
    }

    const auto start = static_cast<std::int32_t>(across % static_cast<std::uint32_t>(match.setup.map_width));
    LaunchParams launch{};
    launch.team = rules.rain_shots_have_team() ? frame.rain_parameter : 0;
    launch.target_x = Fixed::from_raw(Fixed::from_int(match.setup.map_width).raw() / 2);
    launch.target_y = Fixed::from_raw(Fixed::from_int(match.setup.map_height).raw() / 2);
    const std::int32_t lean = static_cast<std::int32_t>((draw_match_random(match) & 0xFFFF) % 401) - 200;
    const std::int32_t height = match.setup.rain_height;
    launch.x = Fixed::from_raw(static_cast<std::int32_t>(
        static_cast<std::uint32_t>(wrapping_sub(start, wrapping_mul(height, lean) / 100)) << 16));
    launch.y = Fixed::from_raw(wrapping_mul(height, static_cast<std::int32_t>(0xFFFF0000)));
    launch.speed_x = Fixed::from_raw(wrapping_mul(lean, 0xA0000) / 100);
    launch.speed_y = Fixed::from_raw(0x140000);

    if (static_cast<std::int32_t>(draw_match_random(match)) >= 0) {
        queue_sound_at_point(delivery, launch.x, launch.y, ids::EffectSample::ARMAGEDDON, RAIN_SOUND_PRIORITY);
    }

    const ImmediateShotScope source(match, match.immediate_shots.rain_shot);
    drop_projectile(delivery, owner, weapon_settings<ArmageddonSettings>(weapon).rain, launch);
    delivery.emit(RainPuffed{.x = launch.x, .y = launch.y});
    frame.rain_left = wrapping_sub(frame.rain_left, 1);
    if (frame.rain_left == 0) {
        match.immediate_shots.rain_shot = 0;
    }
}

// The sky's flash, and its rumble.
void tick_flash(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerFrameBlock& frame = manager.frame;
    if (frame.flash_progress < 0) {
        frame.flash_target = 0;
    } else {
        keep_physics_running(match);
        frame.flash_target = event_strength(frame.flash_progress) + 13107;

        const std::int32_t flash_frames = wrapping_mul(FRAMES_A_SECOND, frame.flash_seconds);
        if (flash_frames == 0) {
            match.unported.note("a division WA.exe faults on (the flash's length)");
            return;
        }

        frame.flash_progress = wrapping_add(frame.flash_progress, Fixed::ONE_RAW / flash_frames);

        if (frame.flash_progress >= Fixed::ONE_RAW) {
            frame.flash_progress = -1;
        }
    }

    frame.flash = ease_strength(frame.flash, frame.flash_target);
    hold_rumble(delivery, frame.flash, ManagerSound::FLASH_LOW, ManagerSound::FLASH_HIGH);
}

}  // namespace

void manager_frame_work(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    tick_standings_frame(manager, delivery);
    rise_water(manager, match);
    rain(manager, delivery);
    tick_quake(manager, delivery);
    tick_lines(manager, match);
    tick_flash(manager, delivery);
}

}  // namespace wh::sim
