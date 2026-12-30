// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_map.hh>

#include <files/file_bytes.hh>
#include <maps/map_picture.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>

#include <filesystem>
#include <optional>

namespace wh::game {

namespace {

namespace wagame = protocol::wagame;

}  // namespace

std::optional<MapPicture> read_replay_map(const std::filesystem::path& file, const std::filesystem::path& game_folder,
                                          const assets::BuiltinSchemes& builtins) {
    const auto bytes = file_bytes(file);
    if (!bytes) {
        return std::nullopt;
    }

    const auto parsed = wagame::parse(*bytes);
    if (!parsed) {
        return std::nullopt;
    }

    const auto header = wagame::parse_header(parsed->header, parsed->container_format);
    if (!header) {
        return std::nullopt;
    }

    auto request = match_setup::request_from_header(*header, {}, builtins, parsed->wormhead_rules);
    const auto map = match_setup::map_request(parsed->map_descriptor);
    const auto source = match_setup::land_source(parsed->map_descriptor);
    if (!request || !map || !source) {
        return std::nullopt;
    }

    request->map = *map;
    const auto built = match_setup::set_up_land(*request, *source, filesystem::GameFolder(game_folder));
    if (!built) {
        return std::nullopt;
    }

    return map_picture(built->land_dat);
}

}  // namespace wh::game
