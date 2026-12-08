// SPDX-License-Identifier: GPL-3.0-or-later
// The name WA gives the .WAgame of a round it records, and the first
// round's new name once a second is played.
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The kind of game a recording's name gives in brackets: "Offline" or "Online".
enum class RecordingKind : std::uint8_t {
    OFFLINE,
    ONLINE,
};

// The folder of the game's folder WA saves its recordings in.
inline constexpr std::string_view RECORDINGS_FOLDER = "User\\Games";

// The name WA.exe gives a round's recording: when it started, `started` seconds
// after 1970 began in UTC, as that moment's UTC date and time "2026-07-03
// 22.34.53", the kind in brackets and a space, then `participants` (WA's
// Windows-1252 bytes) joined with ", ", and ".WAgame". The characters no file
// name takes are mapped as WA maps them. From `round` 1 on, " Round n" follows
// the kind inside the brackets, put in after the mapping; round 0 is a match's
// first round while no second has been played. In UTF-8.
[[nodiscard]] std::string recording_name(std::int64_t started, RecordingKind kind,
                                         std::span<const std::vector<std::uint8_t>> participants,
                                         std::int32_t round = 0);

// A round's recording as saved: its file's name, and for a match's first
// round the name the file takes once a second round starts ("[... Round 1]"),
// which a later round has none of.
struct SavedRecording {
    std::string name;
    std::optional<std::string> first_round_name;

    friend bool operator==(const SavedRecording&, const SavedRecording&) = default;
};

// A second round starts: the first round's file in `game_folder`'s User\Games
// takes its round's name (a MoveFileExA, the name kept from the first round).
// Why not, when it can't.
[[nodiscard]] std::expected<void, std::string> name_first_round(const std::filesystem::path& game_folder,
                                                                const SavedRecording& first);

}  // namespace wh::game
