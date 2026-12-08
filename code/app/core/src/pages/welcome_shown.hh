// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/app/game_files.hh>

#include <cstdint>
#include <filesystem>
#include <optional>

namespace wh::app {

// Where the folder the Welcome page shows came from.
enum class FolderSource : std::uint8_t {
    STEAM,   // found in Steam's libraries
    CHOSEN,  // chosen in the folder dialog
};

// What the Welcome page shows: the folder, when there is one, where it came
// from, and what it holds; and the folder chosen last that isn't usable, with
// what it holds, when the page kept a usable folder in its place.
struct WelcomeShown {
    std::optional<std::filesystem::path> folder;
    FolderSource source = FolderSource::STEAM;
    FolderCheck check;
    std::optional<std::filesystem::path> missed = std::nullopt;
    FolderCheck missed_check = {};

    friend bool operator==(const WelcomeShown&, const WelcomeShown&) = default;
};

// What the Welcome page does with a folder chosen in the dialog.
struct WelcomeAnswer {
    // The folder is usable (FolderCheck::usable): it is WA's from now on,
    // and the menu opens.
    bool leave = false;
    // Else what the page shows next. A folder that isn't usable is never
    // kept in the settings, and doesn't take a usable folder's place: the
    // page says why it missed under that one's card.
    WelcomeShown shown;

    friend bool operator==(const WelcomeAnswer&, const WelcomeAnswer&) = default;
};

[[nodiscard]] WelcomeAnswer welcome_answer(const WelcomeShown& shown, const std::filesystem::path& chosen);

}  // namespace wh::app
