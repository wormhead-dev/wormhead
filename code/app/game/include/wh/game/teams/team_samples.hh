// SPDX-License-Identifier: GPL-3.0-or-later
// The samples WA.exe's Team editor plays of a team's voice and fanfare.
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// Which of the team's sounds the Team editor plays a sample of.
enum class TeamSample : std::uint8_t {
    VOICE,
    FANFARE,
};

// A line of the team's speech bank: of the *.wav files in its folder, the
// installed data's (Data\User\Speech) for a built-in bank, else the game
// folder's (User\Speech), the first 57 that aren't empty as the folder lists
// them, the one `draw` picks (draw % count, the only one of one). The file's
// bytes, when it is a WAV the front end reads; none for a bank with no lines.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> voice_sample(const filesystem::GameFolder& folder,
                                                                    const assets::Team& team, std::uint32_t draw);

// The team's fanfare: its file in Data\User\Fanfare for a built-in fanfare,
// else in User\Fanfare, or when that isn't a WAV the front end reads, the
// default fanfare's in Data\User\Fanfare. The file's bytes; none when neither
// reads.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> fanfare_sample(const filesystem::GameFolder& folder,
                                                                      const assets::Team& team);

}  // namespace wh::game
