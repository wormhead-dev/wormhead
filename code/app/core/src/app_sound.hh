// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/audio_stream.hh>
#include <wh/sound/menu_sound.hh>
#include <wh/sound/volume.hh>
#include <wh/ui/sound.hh>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>

namespace wh::sound {
class MatchSound;
}  // namespace wh::sound

namespace wh::app {

namespace test {
struct AppAccess;
}  // namespace test

// The app's sound: the menu's sounds and its music, read from the game's
// folder, and the sounds of the match shown, playing on SDL's default
// playback device. Without a device, or without the game's files, it plays
// nothing and the app runs on. A device that isn't there as the app starts
// isn't looked for again.
class AppSound {
public:
    // The sounds of the game in `game_folder`, which may be empty or hold
    // none of them.
    explicit AppSound(const std::filesystem::path& game_folder);

    AppSound(AppSound&&) noexcept;
    // Assigning member by member would free the sounds before their stream.
    AppSound& operator=(AppSound&&) = delete;
    ~AppSound();

    // The game's folder is now `game_folder`: its sounds from here on. The
    // folder they are from already, however it is spelled, is kept, its
    // music playing on, once it gave all of them; until then it is read
    // again, for the files copied into it since.
    void load(const std::filesystem::path& game_folder);
    // A sound the interface asked for.
    void play(ui::Sound sound);
    // A sample of a team's voice or fanfare from the Team editor
    // (sound::MenuSound::play_sample). Whether it plays.
    bool play_sample(std::span<const std::uint8_t> wav);
    // The Team editor's sample stops, if it plays.
    void stop_sample();
    // Whether the Team editor's sample plays.
    [[nodiscard]] bool sample_playing() const;
    // The menu shows, or no longer does: its music plays from its start
    // while it shows, and stops as a match takes its place, as the Team
    // editor's sample does.
    void set_menu_shown(bool shown);
    // The window came to the front or went to the background, where the
    // music and a match are silent, unless heard in the background, and the
    // buttons' sounds are still heard.
    void set_focused(bool focused);
    // Whether the music and a match play on while the window is in the
    // background. Not at first.
    void set_heard_in_background(bool heard);
    // The system's folder dialog the app opened is open over the window, or
    // closed. While it is, the player hasn't left the game, so the music
    // plays on although the window lost the keyboard to it.
    void set_dialog_open(bool open);
    // The volume of the buttons' sounds, 0 to 100 and held to that: the
    // sounds played from now on are at it. 100 at first.
    void set_sounds_volume(int percent);
    // The music's volume, 0 to 100 and held to that, heard at once. 100 at
    // first.
    void set_music_volume(int percent);
    // The volume of a match's sounds, 0 to 100 and held to that, heard at
    // once. 100 at first.
    void set_game_volume(int percent);
    // A match's music's share of its volume, 0 to 100 and held to that,
    // heard at once (sound::MatchSound::set_music_volume).
    // sound::MATCH_MUSIC_VOLUME at first.
    void set_game_music_volume(int percent);
    // The match shown is heard, with the menu's sounds; none, or another,
    // and the one before is heard no more.
    void hear_match(std::shared_ptr<sound::MatchSound>&& match);

private:
    // The tests' way to the match heard.
    friend struct test::AppAccess;

    // Whether the music is heard: the window is in front, or the app's own
    // dialog is, or it is heard in the background too.
    [[nodiscard]] bool music_heard() const { return focused_ || dialog_open_ || in_background_; }

    // Whether a match is heard: the window is in front, or it is heard in
    // the background too.
    [[nodiscard]] bool match_heard() const { return focused_ || in_background_; }

    // Before the stream, which pulls from them on SDL's audio thread, so the
    // stream goes first.
    std::unique_ptr<sound::MenuSound> menu_;
    std::shared_ptr<sound::MatchSound> match_;
    std::optional<sdl::AudioStream> stream_;
    std::filesystem::path folder_;
    int game_volume_ = sound::FULL_VOLUME;
    int game_music_volume_ = sound::MATCH_MUSIC_VOLUME;
    bool menu_shown_ = false;
    bool focused_ = true;
    bool dialog_open_ = false;
    bool in_background_ = false;
};

}  // namespace wh::app
