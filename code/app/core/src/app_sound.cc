// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_sound.hh>

#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sdl/audio.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/sound_rate.hh>
#include <wh/sound/volume.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

using audio::frontend::ButtonSound;
using sound::SOUND_RATE;

// The game's files by WA's own paths. No folder holds none: an empty path
// would otherwise be the folder the app runs in.
audio::FileSource files_of(const std::filesystem::path& game_folder) {
    if (game_folder.empty()) {
        return [](std::string_view /*path*/) -> std::optional<std::vector<std::uint8_t>> { return std::nullopt; };
    }

    return [folder = filesystem::GameFolder(game_folder)](std::string_view path) { return folder.read(path); };
}

std::unique_ptr<sound::MenuSound> menu_sound(const std::filesystem::path& game_folder) {
    auto menu = std::make_unique<sound::MenuSound>(files_of(game_folder), SOUND_RATE);
    if (game_folder.empty()) {
        spdlog::info("no menu sounds: no game folder");
    } else if (menu->sounds_read() == 0) {
        spdlog::warn("no menu sounds: none of them in {}", utils::utf8_text(game_folder));
    } else {
        spdlog::info("menu sounds: {} of {} read from {}, {}", menu->sounds_read(), audio::frontend::BUTTON_SOUND_COUNT,
                     utils::utf8_text(game_folder), menu->has_music() ? "with the music" : "without the music");
    }

    return menu;
}

// What the stream pulls: the menu's frames, and the match's added to them,
// each behind its own lock, which nothing holds while it calls the stream.
// `menu` outlives the stream, or the stream is given another source first;
// the source keeps the match.
sdl::AudioSource source_of(sound::MenuSound& menu, const std::shared_ptr<sound::MatchSound>& match) {
    return [&menu, match](std::span<std::int16_t> stereo) {
        menu.render(stereo);
        if (match) {
            match->mix_into(stereo);
        }
    };
}

// Whether `chosen` is `folder`, however the two are spelled: with a
// separator at the end or not, or in another case where the system doesn't
// tell cases apart.
bool same_folder(const std::filesystem::path& chosen, const std::filesystem::path& folder) {
    if (chosen == folder) {
        return true;
    }

    std::error_code error;
    return !chosen.empty() && !folder.empty() && std::filesystem::equivalent(chosen, folder, error) && !error;
}

ButtonSound button_sound(ui::Sound sound) {
    switch (sound) {
    case ui::Sound::HOVER:
        return ButtonSound::HOVER;
    case ui::Sound::CLICK:
        return ButtonSound::CLICK;
    case ui::Sound::REFUSED:
        return ButtonSound::REFUSED;
    case ui::Sound::YES:
        return ButtonSound::YES;
    case ui::Sound::NO:
        return ButtonSound::NO;
    }

    return ButtonSound::CLICK;
}

}  // namespace

AppSound::AppSound(const std::filesystem::path& game_folder) : menu_(menu_sound(game_folder)), folder_(game_folder) {
    auto stream = sdl::AudioStream::open(SOUND_RATE, source_of(*menu_, match_));
    if (!stream) {
        spdlog::warn("no sound: {}", stream.error());
        return;
    }

    stream_.emplace(*std::move(stream));
    spdlog::info("sound on SDL's {} driver, mixed for {} Hz", sdl::audio_driver(), SOUND_RATE);
}

AppSound::AppSound(AppSound&&) noexcept = default;

AppSound::~AppSound() = default;

void AppSound::load(const std::filesystem::path& game_folder) {
    // Read again, the music would start over, which WA's never does
    // outside a match. A folder that lacked some of its sounds is read
    // again, as the game's files may have been copied into it since.
    const bool whole = menu_->has_music() && menu_->sounds_read() == audio::frontend::BUTTON_SOUND_COUNT;
    if (whole && same_folder(game_folder, folder_)) {
        return;
    }

    folder_ = game_folder;
    auto menu = menu_sound(game_folder);
    menu->set_sounds_volume(menu_->sounds_volume());
    menu->set_music_volume(menu_->music_volume());
    menu->set_focused(music_heard());
    if (menu_shown_) {
        menu->play_music();
    }

    if (stream_) {
        // The stream pulls from the new sounds before the ones it had go.
        stream_->set_source(source_of(*menu, match_));
    }

    menu_ = std::move(menu);
}

void AppSound::play(ui::Sound sound) { menu_->play(button_sound(sound)); }

bool AppSound::play_sample(std::span<const std::uint8_t> wav) { return menu_->play_sample(wav); }

void AppSound::stop_sample() { menu_->stop_sample(); }

bool AppSound::sample_playing() const { return menu_->sample_playing(); }

void AppSound::set_menu_shown(bool shown) {
    if (shown == menu_shown_) {
        return;
    }

    menu_shown_ = shown;
    if (shown) {
        menu_->play_music();
    } else {
        // The menu's mixer plays on under a match: the Team editor's sample
        // isn't heard in it.
        menu_->stop_sample();
        menu_->stop_music();
    }
}

void AppSound::set_sounds_volume(int percent) { menu_->set_sounds_volume(percent); }

void AppSound::set_music_volume(int percent) { menu_->set_music_volume(percent); }

void AppSound::set_game_volume(int percent) {
    game_volume_ = std::clamp(percent, 0, sound::FULL_VOLUME);
    if (match_) {
        match_->set_volume(game_volume_);
    }
}

void AppSound::set_game_music_volume(int percent) {
    game_music_volume_ = std::clamp(percent, 0, sound::FULL_VOLUME);
    if (match_) {
        match_->set_music_volume(game_music_volume_);
    }
}

void AppSound::hear_match(std::shared_ptr<sound::MatchSound>&& match) {
    if (match == match_) {
        return;
    }

    match_ = std::move(match);
    if (match_) {
        match_->set_volume(game_volume_);
        match_->set_music_volume(game_music_volume_);
        match_->set_in_front(match_heard());
    }

    if (stream_) {
        stream_->set_source(source_of(*menu_, match_));
    }
}

void AppSound::set_focused(bool focused) {
    focused_ = focused;
    menu_->set_focused(music_heard());
    // A match in the background is silent, as WA's is, unless heard there.
    if (match_) {
        match_->set_in_front(match_heard());
    }
}

void AppSound::set_heard_in_background(bool heard) {
    in_background_ = heard;
    menu_->set_focused(music_heard());
    if (match_) {
        match_->set_in_front(match_heard());
    }
}

void AppSound::set_dialog_open(bool open) {
    dialog_open_ = open;
    menu_->set_focused(music_heard());
}

}  // namespace wh::app
