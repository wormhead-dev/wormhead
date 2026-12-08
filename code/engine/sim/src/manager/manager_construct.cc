// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/manager_construct.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::int32_t NO_EVENT = -1;  // an event's progress while none runs
constexpr std::int32_t SETTLE_THRESHOLD = 0x6666;

// Per alliance, the team its first turn goes to,
// counted from 1 in roster order; by the rules the alliance's opening team
// plus one.
void seed_cursors(TurnCursors& cursors, const SettingsBlock& settings) {
    cursors.alliance = static_cast<std::uint32_t>(std::int32_t{settings.first_alliance});

    for (std::int32_t alliance = 0; alliance < settings.alliance_count; ++alliance) {
        std::int32_t opening = settings.alliances[static_cast<std::size_t>(alliance)].opening_team;
        std::int32_t team = 0;

        if (!Rules{settings.logic_version}.cursors_by_roster()) {
            team = opening;
        } else {
            for (; team < settings.team_count; ++team) {
                if (settings.roster[static_cast<std::size_t>(team)].alliance != alliance) {
                    continue;
                }

                if (opening == 0) {
                    break;
                }

                --opening;
            }
        }

        cursors.teams[static_cast<std::size_t>(alliance)] = static_cast<std::uint32_t>(team + 1);
    }
}

// A team still in the match has a worm waiting to
// be placed.
bool worm_awaits_placing(const TeamRegion& teams) {
    for (std::int32_t index = 0; index < static_cast<std::int32_t>(teams.team_count); ++index) {
        const TeamRecord& team = teams.teams[static_cast<std::size_t>(index)];
        if (team.eliminated != 0) {
            continue;
        }

        const std::int32_t worms = std::min(team.worm_count, static_cast<std::int32_t>(team.worms.size()));
        for (std::int32_t worm = 0; worm < worms; ++worm) {
            if (team.worms[static_cast<std::size_t>(worm)].control_state == WormState::AWAITING_SPAWN) {
                return true;
            }
        }
    }

    return false;
}

}  // namespace

ObjectId construct_manager_base(MatchState& match, const SettingsBlock& settings) {
    const std::int32_t water = Fixed::from_int(match.data.frame.water_level).raw();
    Manager manager{};
    manager.frame.water_rise_from = water;
    manager.frame.water_rise_to = water;
    manager.frame.water_rise_progress = NO_EVENT;
    manager.frame.flash_progress = NO_EVENT;
    manager.frame.quake_progress = NO_EVENT;
    manager.frame.team_count = settings.team_count;
    const ObjectId root = match.objects.add_root(manager);
    LineQueue& queue = match.transient.lines;
    queue.head = 0;
    queue.tail = 0;
    queue.state = LineState::NONE;
    queue.hold_ms = 0;
    queue.fade = 0;
    match.world.water.gravity = settings.gravity;
    init_settle_thresholds(match, settings);
    match.world.water.water_level = match.data.frame.water_level;
    return root;
}

void init_settle_thresholds(MatchState& match, const SettingsBlock& settings) {
    WorldSettling& settling = match.world.settling;
    const Rules rules{settings.logic_version};
    if (!rules.settling_by_gravity()) {
        settling.damp_below = Fixed::from_raw(SETTLE_THRESHOLD);
        settling.gravity_threshold = Fixed::from_raw(SETTLE_THRESHOLD);
        settling.settle_below = Fixed::from_raw(SETTLE_THRESHOLD);
        return;
    }

    // The wind's magnitude as a signed word, shifted in 32 bits, over
    // 250.
    const std::int32_t damp = rules.damping_by_wind()
                                  ? math::wrapping_mul(math::wrapping_abs(settings.max_wind), Fixed::ONE_RAW) / 250
                                  : SETTLE_THRESHOLD;
    const std::int32_t gravity = math::wrapping_add(math::wrapping_mul(match.world.water.gravity, 5), 2) / 3;
    settling.damp_below = Fixed::from_raw(damp);
    settling.gravity_threshold = Fixed::from_raw(gravity);
    settling.settle_below = Fixed::from_raw(std::max(damp, gravity));
}

void measure_team_health(MatchState& match, const Manager& manager) {
    for (std::int32_t index = 0; index < manager.frame.team_count; ++index) {
        const TeamRecord& team = match.data.teams.teams[static_cast<std::size_t>(index)];
        std::int32_t total = 0;
        const std::int32_t worms = std::min(team.worm_count, static_cast<std::int32_t>(team.worms.size()));
        for (std::int32_t worm = 0; worm < worms; ++worm) {
            total = math::wrapping_add(total, team.worms[static_cast<std::size_t>(worm)].health);
        }

        match.data.frame.most_team_health = std::max(match.data.frame.most_team_health, total);
    }
}

void construct_manager(MatchState& match, ObjectId manager, const SettingsBlock& settings) {
    ManagerTurnBlock& turn = match.objects.get<Manager>(manager).turn;
    // The first rich weapon drop's frame (an unsigned divide of the match
    // generator's low word, then not).
    turn.rich_drop_frame = ~((match.data.random.match_random & 0xFFFFu) % 9000u);
    turn.scheduler_team_count = settings.team_count;
    seed_cursors(turn.cursors, settings);
    const bool awaiting = worm_awaits_placing(match.data.teams);
    turn.cursors.placing_worms = awaiting ? 1 : 0;
    match.data.teams.worm_awaiting_spawn = awaiting ? 1 : 0;
    turn.match_start_pending = 1;
    turn.turn_end_phase = 1;
    turn.round_time_left_ms = 1000u * settings.round_seconds;

    // Without a round time, unless SettingsBlock::no_team_draw_after_delay is
    // set, one turn is left before sudden death.
    if (turn.round_time_left_ms == 0 && settings.no_team_draw_after_delay == 0) {
        turn.sudden_death_turns = 1;
    }

    turn.drop_pending = 1;
    turn.setup_queue_call_pending = 1;
    match.data.frame.worm_select = 0;
}

}  // namespace wh::sim
