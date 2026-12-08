// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/steam/install_folders.hh>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <wh/windows/registry.hh>
#else
#include <wh/sdl/files/folders.hh>
#endif

namespace wh::steam {

#ifdef _WIN32

std::vector<std::filesystem::path> install_folders() {
    // Steam keeps its folder for the user who installed it.
    auto folder = windows::user_registry_text(L"Software\\Valve\\Steam", L"SteamPath");
    if (!folder || folder->empty()) {
        return {};
    }

    return {std::filesystem::path(std::move(*folder))};
}

#else

std::vector<std::filesystem::path> install_folders() {
    const auto home = sdl::home_folder();
    if (!home) {
        return {};
    }

    const std::filesystem::path& root = *home;
    // Steam's own install, the package's, the Flatpak's, then the Snap's.
    return {root / ".steam/steam", root / ".local/share/Steam",
            root / ".var/app/com.valvesoftware.Steam/.local/share/Steam",
            root / "snap/steam/common/.local/share/Steam"};
}

#endif

}  // namespace wh::steam
