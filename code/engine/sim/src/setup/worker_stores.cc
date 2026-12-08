// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/worker_stores.hh>

#include <algorithm>
#include <cstddef>

namespace wh::sim::setup {

PreMatch begin_pre_match(const MatchRequest& request) {
    PreMatch match;
    SettingsBlock& settings = match.settings;
    // The map descriptor: its kind; past a theme file its second dword,
    // and the number of a numbered map or a named map's name.
    const MatchRequest::MapRequest& map = request.map;
    settings.map_descriptor_kind = map.descriptor_kind;

    if (!theme_file(map.descriptor_kind)) {
        settings.map_seed = map.seed;

        if (numbered_map(map.descriptor_kind)) {
            const auto number = static_cast<std::uint32_t>(map.number);

            for (std::size_t byte = 0; byte < 4; ++byte) {
                settings.map_name[byte] = static_cast<std::uint8_t>(number >> (8 * byte));
            }
        } else if (map.descriptor_kind == MapKind::NAMED) {
            const std::size_t size = std::min(map.name.size(), settings.map_name.size() - 1);
            std::copy_n(map.name.begin(), size, settings.map_name.begin());
        }
    }

    settings.plays_recording = request.plays_recording ? 1 : 0;
    settings.container_format = request.container_format;
    settings.header_format = request.header_format;
    settings.build = request.build;
    // The online flag and its copy; the peers.
    settings.recorded_online = request.recorded_online ? 1 : 0;
    settings.recorded_online_copy = settings.recorded_online;
    settings.peers = request.peers;
    settings.logic_version = request.logic_version;
    // A match set up in the front end is won by the last alliance standing
    // (the front end's setting).
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.scheme = request.scheme;
    match.rolling_seed = request.rolling_seed;
    return match;
}

}  // namespace wh::sim::setup
