// SPDX-License-Identifier: GPL-3.0-or-later
// The pictures the Map editor imports: the files in the game's User\Import,
// which WA's Import lists and makes a colour map of.
#pragma once

#include <wh/assets/pictures/rgb_picture.hh>

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The folder of the pictures to import, by WA's own path.
inline constexpr std::string_view IMPORT_FOLDER = "User\\Import";

// The pictures WA's Import lists: the .bmp, .jpg, .pcx and .tga files in
// User\Import, their extensions in any case, not its folders' files. Its list
// box sorts them byte by byte, so case counts: "Z.bmp" comes before "a.bmp".
// Each is its whole name, in the system's narrow encoding as the game folder
// lists it.
[[nodiscard]] std::vector<std::string> import_pictures(const std::filesystem::path& game_folder);

// The picture `name` (its whole file name) in User\Import, read by its
// extension. Why not, as the player can act on it.
[[nodiscard]] std::expected<assets::RgbPicture, std::string> read_import_picture(
    const std::filesystem::path& game_folder, std::string_view name);

}  // namespace wh::game
