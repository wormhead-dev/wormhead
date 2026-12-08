// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/game_files.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/program/program_resource.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/steam/app_folders.hh>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::app {

namespace {

// Steam's id for Worms Armageddon.
constexpr std::uint32_t STEAM_APP_ID = 217200;

// Whether `folder` holds the file by WA's `path`, in any case.
bool holds(const std::filesystem::path& folder, std::string_view path) {
    // An empty root would find the files in the working folder instead.
    if (folder.empty()) {
        return false;
    }

    const auto file = filesystem::GameFolder(folder).path_of(path, false);
    std::error_code error;
    return file && std::filesystem::is_regular_file(*file, error);
}

}  // namespace

bool has_game_files(const std::filesystem::path& folder) { return holds(folder, GAME_GRAPHICS); }

FolderCheck check_folder(const std::filesystem::path& folder) {
    FolderCheck check{.program = holds(folder, match_setup::GAME_PROGRAM_FILE),
                      .graphics = has_game_files(folder),
                      .recordings = folder.empty() ? 0 : game::list_replays(folder).size()};
    if (check.program) {
        check.schemes = match_setup::game_builtin_schemes(filesystem::GameFolder(folder)).transform([](const auto&) {});
    }

    return check;
}

std::string unread_schemes_text(const assets::BuiltinSchemesFailure& failure) {
    switch (failure.error) {
    case assets::BuiltinSchemesError::NO_PROGRAM:
        return "The game folder has no WA.exe, which holds the game's built-in schemes.";
    case assets::BuiltinSchemesError::NOT_SCHEME:
        return std::format(
            "Built-in scheme {} in the game folder's WA.exe isn't one WORMHEAD reads: it needs "
            "Worms Armageddon 3.8.1's WA.exe.",
            failure.index);
    case assets::BuiltinSchemesError::PROGRAM:
        break;
    }

    if (failure.program == assets::ProgramError::NO_RESOURCES ||
        failure.program == assets::ProgramError::NO_SUCH_RESOURCE) {
        return "The game folder's WA.exe holds no built-in schemes: WORMHEAD needs Worms Armageddon 3.8.1's WA.exe.";
    }

    return "The game folder's WA.exe doesn't read as a program, so its built-in schemes don't either.";
}

std::optional<std::filesystem::path> find_steam_game(std::span<const std::filesystem::path> steam_folders) {
    const auto installs = steam::app_folders(steam_folders, STEAM_APP_ID);
    const auto game = std::ranges::find_if(installs, has_game_files);
    if (game == installs.end()) {
        return std::nullopt;
    }

    return *game;
}

}  // namespace wh::app
