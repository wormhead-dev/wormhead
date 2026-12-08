// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/frontend/previews.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/math/fixed.hh>

#include <algorithm>
#include <format>

namespace wh::audio::frontend {

namespace {

constexpr std::int32_t FULL_PERCENT = 100;

// _splitpath's file name: the name without its last extension.
std::string base_name(std::string_view name) {
    const std::size_t dot = name.rfind('.');
    return std::string(dot == std::string_view::npos ? name : name.substr(0, dot));
}

}  // namespace

// The country's default fanfare.
std::string fanfare_path(std::int32_t country) {
    return std::format(R"(user\Fanfare\{}.wav)", assets::default_fanfare(country));
}

// The speech bank's sample names, as the team editor lists them.
std::vector<std::string> speech_preview_names(std::span<const ListedFile> wav_files) {
    std::vector<std::string> names;

    for (const ListedFile& file : wav_files) {
        if (file.directory || file.size <= 0) {
            continue;
        }

        names.push_back(base_name(file.name));

        if (names.size() == SPEECH_PREVIEW_LIMIT) {
            break;
        }
    }

    return names;
}

// A random line of the bank, as the team editor's preview picks it.
std::string speech_preview_path(std::string_view bank, std::span<const std::string> names, std::uint32_t draw) {
    if (names.empty()) {
        return {};
    }

    const std::size_t picked = names.size() == 1 ? 0 : draw % names.size();
    return std::format(R"(user\speech\{}\{}.wav)", bank, names[picked]);
}

// The front end's level for an effects volume.
std::int32_t frontend_level(std::int32_t percent) {
    const std::int32_t clamped = std::clamp(percent, 0, FULL_PERCENT);
    return classic::volume_millibels(clamped * math::Fixed::ONE_RAW / FULL_PERCENT);
}

}  // namespace wh::audio::frontend
