// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/ui.hh>

#include <filesystem>
#include <optional>

namespace wh::app {

// WORMHEAD's own mark over a match (pages/match-mark.rml, on the overlay):
// this build's version number and the version of the game folder's WA.exe,
// small in the top right corner. WA.exe draws no version in a match, so only
// a match SDL draws has it; one the CPU draws looks as WA.exe's does. The
// page reads the "version" model (pages/version_line.hh) and takes no input.
class MatchMark {
public:
    // A mark on the page in `page_file`.
    explicit MatchMark(std::filesystem::path page_file);

    // The mark shown while `shown`, and taken away when not: called every
    // moment, it opens or closes the page only when that changes. The WA
    // version is the file version of `game_folder`'s WA.exe, read once a
    // folder as the mark shows; a folder without one, or a WA.exe whose
    // version doesn't read, leaves the mark to name WORMHEAD alone.
    void follow(rmlui::UI& ui, bool shown, const std::filesystem::path& game_folder);

    [[nodiscard]] bool shown() const { return shown_; }

private:
    std::filesystem::path page_file_;
    std::optional<std::filesystem::path> version_folder_;
    bool shown_ = false;
};

}  // namespace wh::app
