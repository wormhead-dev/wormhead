// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/scales.hh>

#include <match/registry.hh>
#include <match/send.hh>

#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/state/match_data.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

namespace {

// The alliances the game counts in: six.
constexpr std::size_t ALLIANCE_SLOTS = 6;

// The worms a team's record holds, as far as its worm count goes.
std::span<WormRecord> worms_of(TeamRecord& record) {
    const auto count = static_cast<std::size_t>(std::clamp(record.worm_count, 0, 8));
    return std::span(record.worms).first(count);
}

// A team's health, or 0 for a team out of the match.
std::int32_t team_health(TeamRecord& record) {
    if (record.eliminated != 0) {
        return 0;
    }

    std::int32_t health = 0;

    for (const WormRecord& worm : worms_of(record)) {
        health += worm.health;
    }

    return health;
}

std::size_t alliance_of(const MatchState& match, std::size_t team) {
    return static_cast<std::size_t>(match.settings.roster[team].alliance);
}

}  // namespace

void balance_health(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    auto& teams = match.data.teams.teams;
    const std::size_t team_count = std::min<std::size_t>(match.settings.team_count, teams.size());
    std::array<std::int32_t, ALLIANCE_SLOTS> teams_in_alliance{};
    std::int32_t alliances = 0;
    std::int32_t total = 0;
    for (std::size_t team = 0; team < team_count; ++team) {
        const std::int32_t health = team_health(teams[team]);
        if (health <= 0) {
            continue;
        }

        std::int32_t& count = teams_in_alliance.at(alliance_of(match, team));
        if (count == 0) {
            ++alliances;
        }

        ++count;
        total += health;
    }

    // By the rules the share is per alliance of the scheme, living or not,
    // and only the living ones are walked.
    const Rules rules = match.settings.rules();
    std::int32_t walked = match.settings.alliance_count;
    if (!rules.scales_share_by_living_alliances()) {
        alliances = match.settings.alliance_count;
    }

    if (!rules.scales_walk_scheme_alliances()) {
        walked = alliances;
    }

    if (alliances == 0) {
        match.unported.note("a division WA.exe faults on (the Scales of Justice with no living alliance)");
        return;
    }

    const std::int32_t alliance_share = total / alliances;

    for (std::int32_t alliance = 0; alliance < walked; ++alliance) {
        const std::int32_t members = teams_in_alliance.at(static_cast<std::size_t>(alliance));
        if (members == 0) {
            continue;
        }

        const std::int32_t team_share = alliance_share / members;
        const std::int32_t team_rest = alliance_share % members;
        std::int32_t team_carry = 0;

        for (std::size_t team = 0; team < team_count; ++team) {
            if (alliance_of(match, team) != static_cast<std::size_t>(alliance) || team_health(teams[team]) <= 0) {
                continue;
            }

            const auto worms = worms_of(teams[team]);
            const auto living = static_cast<std::int32_t>(
                std::ranges::count_if(worms, [](const WormRecord& worm) { return worm.health > 0; }));
            // The alliance's remainder goes one each to its first teams.
            std::int32_t share = team_share;
            team_carry += team_rest;

            if (team_carry >= members) {
                ++share;
                team_carry %= members;
            }

            const std::int32_t worm_share = share / living;
            const std::int32_t worm_rest = share % living;
            std::int32_t worm_carry = 0;

            for (std::size_t slot = 0; slot < worms.size(); ++slot) {
                WormRecord& worm = worms[slot];
                if (worm.health <= 0) {
                    continue;
                }

                std::int32_t health = worm_share;
                worm_carry += worm_rest;

                if (worm_carry >= living) {
                    ++health;
                    worm_carry %= living;
                }

                const std::int32_t before = worm.health;
                worm.health = health;

                if (health < before) {
                    send_registered(delivery, 0, RegistryKind::MANAGER,
                                    HealthLost{.team = static_cast<std::int32_t>(team + 1),
                                               .worm = static_cast<std::int32_t>(slot + 1),
                                               .amount = before - health,
                                               .counts = 1});
                }
            }
        }
    }
}

}  // namespace wh::sim
