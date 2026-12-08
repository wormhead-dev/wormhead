// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_samples.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/sound/wav.hh>
#include <wh/audio/frontend/previews.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_folders.hh>
#include <wh/ids/ascii.hh>
#include <wh/match_setup/team_speech.hh>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace wh::game {

namespace {

constexpr std::string_view WAV = ".wav";

// The bytes of the file at `relative`, when they are a WAV the front end reads.
std::optional<std::vector<std::uint8_t>> frontend_wav(const filesystem::GameFolder& folder, std::string_view relative) {
    auto bytes = folder.read(relative);
    if (!bytes || !assets::read_wav(*bytes, assets::WavReader::FRONTEND)) {
        return std::nullopt;
    }

    return bytes;
}

// The *.wav files of the folder at `relative`, as its listing finds them,
// with their sizes.
std::vector<audio::frontend::ListedFile> wav_files(const filesystem::GameFolder& folder, std::string_view relative) {
    std::vector<audio::frontend::ListedFile> files;
    for (std::string& name : folder.entries(relative, filesystem::EntryKind::FILES)) {
        if (!ids::ends_with_ignoring_case(name, WAV)) {
            continue;
        }

        const auto path = folder.path_of(std::format("{}\\{}", relative, name), false);
        std::error_code failed;
        const std::uintmax_t size = path ? std::filesystem::file_size(*path, failed) : 0;
        // The listing's size is an int: a file past it reads as the most.
        const auto held = static_cast<std::int32_t>(std::min(
            failed ? std::uintmax_t{0} : size, static_cast<std::uintmax_t>(std::numeric_limits<std::int32_t>::max())));
        files.push_back({.name = std::move(name), .directory = false, .size = held});
    }

    return files;
}

}  // namespace

std::optional<std::vector<std::uint8_t>> voice_sample(const filesystem::GameFolder& folder, const assets::Team& team,
                                                      std::uint32_t draw) {
    const bool built_in = team.speech_bank_built_in != 0;
    const std::string bank = assets::team_text(team.speech_bank);
    const auto names = audio::frontend::speech_preview_names(
        wav_files(folder, std::format("{}\\{}", sound_path(SPEECH_BANKS, built_in), bank)));
    if (names.empty()) {
        return std::nullopt;
    }

    return frontend_wav(folder, sound_path(audio::frontend::speech_preview_path(bank, names, draw), built_in));
}

std::optional<std::vector<std::uint8_t>> fanfare_sample(const filesystem::GameFolder& folder,
                                                        const assets::Team& team) {
    const std::string own =
        std::format("{}\\{}.wav", sound_path(FANFARES, team.fanfare_built_in != 0), assets::team_text(team.fanfare));
    if (auto read = frontend_wav(folder, own)) {
        return read;
    }

    return frontend_wav(folder, sound_path(audio::frontend::fanfare_path(match_setup::PLAYER_COUNTRY), true));
}

}  // namespace wh::game
