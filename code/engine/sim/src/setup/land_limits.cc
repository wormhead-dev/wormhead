// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/land_limits.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

constexpr std::int32_t FIRST_CAPPED_BUILD = 29;     // builds below it are old peers
constexpr std::int32_t NEWEST_LOCAL_BUILD = 0x1B3;  // a local build from it defers to participant 0
constexpr std::uint32_t FIRST_CAPPED_HEADER = 15;
constexpr std::int32_t WATER_CAP = 50;

// Whether the recording came from a peer older than build 29.
bool from_old_peer(const SettingsBlock& settings) {
    if (settings.participant_count == 0) {
        return settings.header_format < FIRST_CAPPED_HEADER ||
               static_cast<std::uint32_t>(settings.build) < FIRST_CAPPED_BUILD;
    }

    bool old = settings.participants[0].build < FIRST_CAPPED_BUILD;

    if (settings.plays_recording != 0) {
        // The local participant is -1 or one of the 13 (team_selection.cc).
        if (settings.local_participant < 0) {
            return true;
        }

        const std::int32_t local = settings.participants[static_cast<std::size_t>(settings.local_participant)].build;
        if (local < NEWEST_LOCAL_BUILD) {
            old = local < FIRST_CAPPED_BUILD;
        }
    }

    return old;
}

// It on the selectors: the worms of every team in them.
std::int32_t team_worms(const MatchRequest& request) {
    std::int32_t worms = 0;

    for (const auto& team : request.teams) {
        if (team) {
            worms += team->worm_count;
        }
    }

    return worms;
}

}  // namespace

LandLimits land_limits(const MatchRequest& request, const PreMatch& match) {
    const SettingsBlock& settings = match.settings;
    const Rules rules{settings.logic_version};
    LandLimits limits;
    if (!rules.old_peer_water_uncapped() && from_old_peer(settings)) {
        limits.water_percent_cap = WATER_CAP;
    }

    const std::uint8_t placed = settings.placed_objects;
    const bool raised =
        (rules.many_worms_raise_spawn_limit() && team_worms(request) > 18) ||
        (rules.placed_objects_raise_spawn_limit() && (match.scheme[0x11] >= 8 || (placed != 0 && placed != 8)));
    limits.spawn_limit = raised ? 300 : 32;
    limits.quota_raises_spawn_limit = rules.quota_raises_spawn_limit();
    return limits;
}

}  // namespace wh::sim::setup
