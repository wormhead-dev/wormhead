// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/standings.hh>

#include <match/countdowns.hh>
#include <teams/team_records.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <span>

namespace wh::sim {

namespace {

using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t SWAP_STEP = 0xF5C;
constexpr std::int32_t DROP_GRAVITY = 0x20C;
constexpr std::int32_t SETTLE_SPEED = 0x28F;
constexpr std::int32_t BAR_STEP = 0x28F;

std::span<const WormRecord> living_records(const TeamRecord& record) {
    return std::span(record.worms)
        .first(
            static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()))));
}

// 0 for a beaten team; else 1 for a passive one, or its health plus one
// (eight times its health with the newer rule).
std::int32_t team_key(const MatchState& match, std::int32_t team) {
    const TeamRecord& record = match.data.teams.teams[static_cast<std::size_t>(team - 1)];
    if (record.eliminated != 0 || record.worm_count <= 0) {
        return 0;
    }

    std::uint32_t health = 0;

    for (const WormRecord& worm : living_records(record)) {
        health += static_cast<std::uint32_t>(worm.health);
    }

    if (health == 0) {
        return 0;
    }

    if (match.settings.roster[static_cast<std::size_t>(team - 1)].passive != 0) {
        return 1;
    }

    if (match.setup.standings_weigh_health != 0) {
        return wrapping_add(wrapping_mul(static_cast<std::int32_t>(health), 8), 1);
    }

    return wrapping_add(static_cast<std::int32_t>(health), 1);
}

// The team's bar eases toward its health (with this turn's damage still to
// show) over the fullest team's, 0x28F a frame.
void tick_team_bar(MatchState& match, std::int32_t team) {
    const TeamRecord& record = match.data.teams.teams[static_cast<std::size_t>(team - 1)];
    std::uint32_t health = 0;
    for (const WormRecord& worm : living_records(record)) {
        health += static_cast<std::uint32_t>(worm.health);
    }

    std::uint32_t pending = 0;

    if (record.eliminated == 0) {
        for (const WormRecord& worm : living_records(record)) {
            pending += worm.pending_damage;
        }
    }

    const auto total = static_cast<std::int32_t>(pending + health);
    RandomBlock& random = match.data.random;
    const auto slot = static_cast<std::size_t>(team - 1);
    const std::int32_t most = match.data.frame.most_team_health;
    const auto full = math::Fixed::from_int(total).raw();
    if (most != 0) {
        random.health_bar_target[slot] = full / most;
    } else if (!match.settings.rules().healthless_standings_kept()) {
        match.unported.note("standings with no health end the match");
        return;
    } else {
        random.health_bar_target[slot] = full;
    }

    const std::int32_t gap = wrapping_sub(random.health_bar_target[slot], random.health_bar_shown[slot]);
    if (gap != 0) {
        keep_physics_running(match);
    }

    if (wrapping_abs(gap) > BAR_STEP) {
        random.health_bar_shown[slot] = wrapping_add(random.health_bar_shown[slot], gap >= 0 ? BAR_STEP : -BAR_STEP);
    } else {
        random.health_bar_shown[slot] = random.health_bar_target[slot];
    }
}

// A list's entries are alliances (the top list) or teams.
enum class Level {
    ALLIANCES,
    TEAMS,
};

StandingsList& list_of(MatchState& match, std::int32_t alliance) {
    return match.transient.standings.teams[static_cast<std::size_t>(alliance)];
}

const StandingsList& list_of(const MatchState& match, std::int32_t alliance) {
    return match.transient.standings.teams[static_cast<std::size_t>(alliance)];
}

std::int32_t list_key(const MatchState& match, const StandingsList& list);

std::int32_t entry_key(const MatchState& match, Level level, std::int32_t entry) {
    return level == Level::TEAMS ? team_key(match, entry) : list_key(match, list_of(match, entry));
}

// A list's key is the sum of its entries'.
std::int32_t list_key(const MatchState& match, const StandingsList& list) {
    std::int32_t total = 0;

    for (std::int32_t index = 0; index < list.count; ++index) {
        total = wrapping_add(total, team_key(match, list.entries[static_cast<std::size_t>(index)]));
    }

    return total;
}

// Closes the gap.
void remove_entry(StandingsList& list, std::int32_t index) {
    if (index < 0 || index >= list.count) {
        return;
    }

    for (std::int32_t at = index; at + 1 < list.count; ++at) {
        list.entries[static_cast<std::size_t>(at)] = list.entries[static_cast<std::size_t>(at) + 1];
    }

    --list.count;
    list.entries[static_cast<std::size_t>(list.count)] = 0;
}

void tick_list(MatchState& match, StandingsList& list, Level level, std::int32_t& bounce);

void tick_entry(MatchState& match, Level level, std::int32_t entry, std::int32_t& bounce) {
    if (level == Level::TEAMS) {
        tick_team_bar(match, entry);
    } else {
        tick_list(match, list_of(match, entry), Level::TEAMS, bounce);
    }
}

void tick_list(MatchState& match, StandingsList& list, Level level, std::int32_t& bounce) {
    for (std::int32_t index = 0; index < list.count; ++index) {
        tick_entry(match, level, list.entries[static_cast<std::size_t>(index)], bounce);
    }

    if (list.swap_index >= 0) {
        list.swap_progress = wrapping_add(list.swap_progress, SWAP_STEP);

        if (list.swap_progress >= math::Fixed::ONE_RAW) {
            std::swap(list.entries[static_cast<std::size_t>(list.swap_index)],
                      list.entries[static_cast<std::size_t>(list.swap_index) + 1]);
            list.swap_index = -1;
            list.swap_progress = 0;
        }
    }

    if (list.drop_state == DropState::FALLING) {
        list.drop_velocity = wrapping_add(list.drop_velocity, DROP_GRAVITY);
        list.drop_progress = wrapping_add(list.drop_progress, list.drop_velocity);

        if (list.drop_progress >= math::Fixed::ONE_RAW) {
            list.drop_state = DropState::BOUNCING;
            list.drop_progress = 0;
            list.drop_velocity = 0;
        }

        return;
    }

    if (list.drop_state != DropState::BOUNCING) {
        return;
    }

    list.drop_velocity = wrapping_add(list.drop_velocity, DROP_GRAVITY);
    list.drop_progress = wrapping_add(list.drop_progress, list.drop_velocity);

    if (list.drop_progress < math::Fixed::ONE_RAW) {
        return;
    }

    // Landed: a team that bounces (not the list's top one) sounds as loud as
    // 4 times its speed (a team's; an alliance's does nothing). Three
    // quarters of the speed back, rounded toward zero; a slow or settled
    // entry leaves the list.
    if (level == Level::TEAMS && list.skip_bounce == 0 && list.drop_index != 0) {
        bounce = wrapping_mul(wrapping_abs(list.drop_velocity), 4);
    }

    list.drop_velocity = wrapping_sub(0, wrapping_mul(list.drop_velocity, 3)) / 4;
    list.drop_progress = math::Fixed::ONE_RAW;

    if (wrapping_abs(list.drop_velocity) >= SETTLE_SPEED && list.skip_bounce != 1) {
        return;
    }

    remove_entry(list, list.drop_index);
    list.drop_state = DropState::NONE;
}

bool out_of_order(const MatchState& match, const StandingsList& list, Level level) {
    for (std::int32_t index = 0; index < list.count - 1; ++index) {
        if (entry_key(match, level, list.entries[static_cast<std::size_t>(index)]) <
            entry_key(match, level, list.entries[static_cast<std::size_t>(index) + 1])) {
            return true;
        }
    }

    return false;
}

bool needs_reorder(const MatchState& match, const StandingsList& list, Level level) {
    if (level == Level::ALLIANCES) {
        for (std::int32_t index = 0; index < list.count; ++index) {
            if (needs_reorder(match, list_of(match, list.entries[static_cast<std::size_t>(index)]), Level::TEAMS)) {
                return true;
            }
        }
    }

    return out_of_order(match, list, level);
}

// Unlike the test, it asks the lower entry's key first; the keys are pure,
// so only the order of the pair matters.
bool try_begin_swap(MatchState& match, StandingsList& list, Level level) {
    if (list.drop_state != DropState::NONE) {
        return false;
    }

    if (list.swap_index >= 0) {
        return true;
    }

    if (!needs_reorder(match, list, level)) {
        return false;
    }

    for (std::int32_t index = 0; index < list.count - 1; ++index) {
        if (entry_key(match, level, list.entries[static_cast<std::size_t>(index)]) <
            entry_key(match, level, list.entries[static_cast<std::size_t>(index) + 1])) {
            list.swap_index = index;
            list.swap_progress = 0;
            return true;
        }
    }

    return false;
}

bool begin_reorder(MatchState& match, StandingsList& list, Level level) {
    if (level == Level::ALLIANCES) {
        for (std::int32_t index = 0; index < list.count; ++index) {
            if (begin_reorder(match, list_of(match, list.entries[static_cast<std::size_t>(index)]), Level::TEAMS)) {
                return true;
            }
        }
    }

    return try_begin_swap(match, list, level);
}

bool last_entry_beaten(const MatchState& match, const StandingsList& list, Level level) {
    return list.count > 0 && entry_key(match, level, list.entries[static_cast<std::size_t>(list.count - 1)]) == 0;
}

bool needs_drop(const MatchState& match, const StandingsList& list, Level level) {
    if (level == Level::ALLIANCES) {
        for (std::int32_t index = list.count - 1; index >= 0; --index) {
            if (needs_drop(match, list_of(match, list.entries[static_cast<std::size_t>(index)]), Level::TEAMS)) {
                return true;
            }
        }
    }

    return last_entry_beaten(match, list, level);
}

// It. A team that starts to fall queues its reaction; an alliance's fall
// says nothing.
bool try_begin_drop(MatchState& match, StandingsList& list, Level level) {
    if (list.swap_index >= 0) {
        return false;
    }

    if (list.drop_state == DropState::NONE) {
        if (!needs_drop(match, list, level)) {
            return false;
        }

        list.drop_index = list.count - 1;
        list.drop_progress = 0;
        list.drop_velocity = 0;
        list.drop_state = DropState::FALLING;

        if (level == Level::TEAMS) {
            match.transient.queued_team_reaction = list.entries[static_cast<std::size_t>(list.count - 1)];
        }
    }

    return true;
}

bool begin_drop(MatchState& match, StandingsList& list, Level level) {
    if (level == Level::ALLIANCES) {
        for (std::int32_t index = list.count - 1; index >= 0; --index) {
            if (begin_drop(match, list_of(match, list.entries[static_cast<std::size_t>(index)]), Level::TEAMS)) {
                return true;
            }
        }
    }

    return try_begin_drop(match, list, level);
}

// The children's commit, shared by both constructors.
void commit(StandingsList& list, std::int32_t count) {
    list = StandingsList{};
    // The constructors count at most the six teams.
    assert(count <= static_cast<std::int32_t>(list.entries.size()));
    list.count = count;
    list.skip_bounce = 1;
}

}  // namespace

void build_standings(MatchState& match) {
    Standings& standings = match.transient.standings;
    standings = Standings{};
    const auto team_count = std::min<std::size_t>(match.settings.team_count, match.settings.roster.size());
    std::array<std::int32_t, 6> alliances{};
    std::int32_t alliance_count = 0;
    for (std::size_t team = 0; team < team_count; ++team) {
        const std::int32_t alliance = match.settings.roster[team].alliance;
        const auto listed = std::span(alliances).first(static_cast<std::size_t>(alliance_count));
        if (std::ranges::find(listed, alliance) == listed.end()) {
            alliances[static_cast<std::size_t>(alliance_count++)] = alliance;
        }
    }

    for (std::int32_t slot = 0; slot < alliance_count; ++slot) {
        const std::int32_t alliance = alliances[static_cast<std::size_t>(slot)];
        standings.alliance_of[static_cast<std::size_t>(slot)] = alliance;
        std::array<std::int32_t, 6> teams{};
        std::int32_t count = 0;

        for (std::size_t team = 0; team < team_count; ++team) {
            if (match.settings.roster[team].alliance != alliance) {
                continue;
            }

            teams[static_cast<std::size_t>(count++)] = static_cast<std::int32_t>(team + 1);
            match.data.random.health_bar_shown[team] = math::Fixed::ONE_RAW;
            match.data.random.health_bar_target[team] = math::Fixed::ONE_RAW;
        }

        StandingsList& list = standings.teams[static_cast<std::size_t>(slot)];
        commit(list, count);
        std::copy_n(teams.begin(), list.count, list.entries.begin());
    }

    commit(standings.alliances, alliance_count);

    for (std::int32_t slot = 0; slot < standings.alliances.count; ++slot) {
        standings.alliances.entries[static_cast<std::size_t>(slot)] = slot;
    }
}

std::int32_t tick_standings(MatchState& match) {
    std::int32_t bounce = 0;
    tick_list(match, match.transient.standings.alliances, Level::ALLIANCES, bounce);
    return bounce;
}

// A drop starts with its progress and speed at 0, and the standings' next frame
// gives it speed.
bool standings_drop_began(const MatchState& match) {
    return std::ranges::any_of(match.transient.standings.teams, [](const StandingsList& list) {
        return list.drop_state == DropState::FALLING && list.drop_progress == 0 && list.drop_velocity == 0;
    });
}

bool standings_need_reorder(const MatchState& match) {
    return needs_reorder(match, match.transient.standings.alliances, Level::ALLIANCES);
}

bool standings_begin_reorder(MatchState& match) {
    return begin_reorder(match, match.transient.standings.alliances, Level::ALLIANCES);
}

bool standings_need_drop(const MatchState& match) {
    return needs_drop(match, match.transient.standings.alliances, Level::ALLIANCES);
}

bool standings_begin_drop(MatchState& match) {
    return begin_drop(match, match.transient.standings.alliances, Level::ALLIANCES);
}

std::int32_t standings_leader(const MatchState& match) {
    const StandingsList& alliances = match.transient.standings.alliances;
    if (alliances.count == 0) {
        return 0;
    }

    const StandingsList& teams = list_of(match, alliances.entries[0]);
    return teams.count != 0 ? teams.entries[0] : 0;
}

}  // namespace wh::sim
