// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/maps/import_pictures.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/ascii.hh>
#include <wh/sdl/files/picture_file.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

namespace {

struct PictureExtension {
    std::string_view extension;
    sdl::PictureType type;
};

// A pixel's bytes in a picture file read: red, green and blue.
constexpr std::size_t PIXEL_BYTES = 3;

// The extensions Import lists, in the order it searches for them.
constexpr std::array<PictureExtension, 4> PICTURE_EXTENSIONS{{
    {.extension = ".bmp", .type = sdl::PictureType::BMP},
    {.extension = ".jpg", .type = sdl::PictureType::JPG},
    {.extension = ".pcx", .type = sdl::PictureType::PCX},
    {.extension = ".tga", .type = sdl::PictureType::TGA},
}};

std::optional<sdl::PictureType> picture_type(std::string_view name) {
    const auto found = std::ranges::find_if(PICTURE_EXTENSIONS, [name](const PictureExtension& picture) {
        return ids::ends_with_ignoring_case(name, picture.extension);
    });
    return found == PICTURE_EXTENSIONS.end() ? std::nullopt : std::optional(found->type);
}

// The file's path to tell the player, in UTF-8.
std::string shown_path(const std::string& relative) { return filesystem::utf8_file_name(relative).value_or(relative); }

}  // namespace

std::vector<std::string> import_pictures(const std::filesystem::path& game_folder) {
    std::vector<std::string> names =
        filesystem::GameFolder(game_folder).entries(IMPORT_FOLDER, filesystem::EntryKind::FILES);
    std::erase_if(names, [](const std::string& name) { return !picture_type(name); });
    // std::string compares its bytes unsigned, as the list box's _mbscmp does.
    std::ranges::sort(names);
    return names;
}

std::expected<assets::RgbPicture, std::string> read_import_picture(const std::filesystem::path& game_folder,
                                                                   std::string_view name) {
    const std::string relative = std::format("{}\\{}", IMPORT_FOLDER, name);
    const auto type = picture_type(name);
    auto bytes = type ? filesystem::GameFolder(game_folder).read(relative) : std::nullopt;
    if (!bytes) {
        return std::unexpected(std::format("{} can't be read", shown_path(relative)));
    }

    auto file = sdl::read_picture_file(*bytes, *type);
    // A large picture is held once decoded and once converted below: the
    // file's own bytes go first.
    bytes.reset();
    if (!file) {
        return std::unexpected(std::format("{} can't be imported: {}", shown_path(relative), file.error()));
    }

    assets::RgbPicture picture{.width = file->width, .height = file->height, .pixels = {}};
    picture.pixels.reserve(file->rgb.size() / PIXEL_BYTES);
    for (std::size_t at = 0; at + PIXEL_BYTES <= file->rgb.size(); at += PIXEL_BYTES) {
        picture.pixels.push_back(
            assets::Rgb{.red = file->rgb[at], .green = file->rgb[at + 1], .blue = file->rgb[at + 2]});
    }
    return picture;
}

}  // namespace wh::game
