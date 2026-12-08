// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/team_pictures.hh>

#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/sim/state/roster_record.hh>
#include <wh/sim/state/settings_block.hh>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace wh::game {

std::vector<renderer::TeamPictures> team_pictures(const sim::SettingsBlock& settings) {
    std::vector<renderer::TeamPictures> teams;
    const std::size_t count = std::min<std::size_t>(settings.team_count, renderer::MAX_TEAMS);
    for (std::size_t team = 0; team < count; ++team) {
        const sim::RosterRecord& record = settings.roster.at(team);
        teams.push_back({.flag = record.flag_pixels,
                         .flag_palette = record.flag_palette,
                         .standard_grave = record.grave != 0,
                         .grave = record.grave_pixels,
                         .grave_palette = record.grave_palette});
    }

    return teams;
}

}  // namespace wh::game
