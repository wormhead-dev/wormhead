// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace wh::game {

// A map picture's size, whatever the map's: the land keeps its shape inside.
inline constexpr std::int32_t MAP_PICTURE_WIDTH = 480;
inline constexpr std::int32_t MAP_PICTURE_HEIGHT = 160;

// A picture of a map: RGBA rows, not premultiplied, the land above the
// water in its own colours, standing in the middle on the picture's foot,
// and clear where there is none.
struct MapPicture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> rgba;

    friend bool operator==(const MapPicture&, const MapPicture&) = default;
};

// The map the recording `file` was played on, built from the theme files in
// `game_folder` as the match builds it, with the game's built-in schemes,
// `builtins`; none when the file doesn't read, or its map can't be built.
[[nodiscard]] std::optional<MapPicture> read_replay_map(const std::filesystem::path& file,
                                                        const std::filesystem::path& game_folder,
                                                        const assets::BuiltinSchemes& builtins);

}  // namespace wh::game
