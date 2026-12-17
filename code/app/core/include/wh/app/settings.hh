// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/sound/volume.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The frames a race player's input goes ahead of the step it is in, 0 to 2.
inline constexpr std::int32_t LEAST_RACE_DELAY = 0;
inline constexpr std::int32_t MOST_RACE_DELAY = 2;

// What the app keeps between runs, in a TOML file.
class Settings {
public:
    // The size is the one a restore, or leaving fullscreen, returns to, so a
    // maximized or fullscreen run doesn't lose it.
    struct Window {
        static constexpr int DEFAULT_WIDTH = 1280;
        static constexpr int DEFAULT_HEIGHT = 720;

        int width = DEFAULT_WIDTH;
        int height = DEFAULT_HEIGHT;
        bool maximized = false;
        // A fullscreen window keeps `maximized` too, for when it leaves
        // fullscreen.
        bool fullscreen = false;
        // Each frame waits for the screen's refresh; off, it shows as soon
        // as it is drawn, and the app, menu and match, draws no more frames
        // than the screen shows (App::next_frame_ns). On a GPU that can't
        // turn it off it stays on.
        bool vsync = true;
        // The screen the window was last on, where it opens, by its name as
        // sdl::screen_names gives it; empty where none was yet, for the
        // system's choice. Of two screens of the same name, which one is
        // " (2)" goes by the order the system lists them in, which may change
        // after a restart or a replug.
        std::string screen{};
        // Its monitor's own id (sdl::SavedScreen::id), which tells two
        // screens of the same name apart; looked for before the name. Empty
        // where the system gives none.
        std::string screen_id{};
        // What draws the worlds, the match and the menu's sky and stage: SDL
        // on the GPU, or the CPU as WA.exe does, with none of the app's own
        // effects.
        game::DrawBackend backend = game::DrawBackend::SDL;
        // The GPU driver SDL runs on, the menus' always and the worlds' on
        // the SDL backend, by SDL's name for it (sdl::gpu_drivers); empty
        // for the one SDL picks. Another one is taken at the next run.
        std::string gpu_driver{};
        // On the SDL backend, the way into a match is WORMHEAD's own: the
        // menu opens from its middle over the match. Off, and always on the
        // CPU, WA's loading screen shows while the match loads.
        bool modern_loading = true;

        bool operator==(const Window&) const = default;
    };

    // The sound's four volumes, each from 0, silent, to full: the menu's
    // buttons' sounds, its music, a match's whole sound, and its music's
    // share of that; and whether it plays on with another window in front.
    struct Sound {
        enum class Volume : std::uint8_t {
            UI_AUDIO,
            UI_MUSIC,
            GAME_VOLUME,
            GAME_MUSIC,
        };

        // Each of them, in the order the Sound section shows them.
        static constexpr std::array VOLUMES{Volume::UI_AUDIO, Volume::UI_MUSIC, Volume::GAME_VOLUME,
                                            Volume::GAME_MUSIC};
        static constexpr int FULL_VOLUME = sound::FULL_VOLUME;
        // Where each starts, but a match's music: half.
        static constexpr int DEFAULT_VOLUME = 50;
        // The Sound section's sliders move by this (pages/settings-sound.rml).
        static constexpr int VOLUME_STEP = 5;

        // The name of `which` in the file, in the settings model and in its
        // slider's action: "ui_audio", "ui_music", "game_volume" or
        // "game_music".
        [[nodiscard]] static std::string_view name(Volume which);
        // `volume` held to 0 to FULL_VOLUME, and between two of the sliders'
        // steps on the nearer, so a slider's bar and its number agree.
        [[nodiscard]] static int held(int volume);

        [[nodiscard]] int volume(Volume which) const;
        [[nodiscard]] int& volume(Volume which);

        // The menu's buttons' sounds.
        int ui_audio = DEFAULT_VOLUME;
        int ui_music = DEFAULT_VOLUME;
        // A match's master volume.
        int game_volume = DEFAULT_VOLUME;
        // A match's music's share of its master volume, as WA's music volume
        // is: where WA's starts, so the music is heard as WA mixes it.
        int game_music = sound::MATCH_MUSIC_VOLUME;
        // The music and a match heard while another window is in front; off,
        // they fall silent there until the app's window is back in front.
        bool in_background = false;

        bool operator==(const Sound&) const = default;
    };

    // How big the interface is drawn.
    struct UI {
        // Automatic fits the pages to the window; the others are a fixed
        // number of pixels a dp, 1x to 3x.
        enum class Scale : std::uint8_t {
            AUTOMATIC,
            X1,
            X1_5,
            X2,
            X2_5,
            X3,
        };

        // Each of them, in the order the Display section steps through them.
        static constexpr std::array SCALES{Scale::AUTOMATIC, Scale::X1, Scale::X1_5, Scale::X2, Scale::X2_5, Scale::X3};

        // The name of `scale` in the file and in the Display section's
        // actions: "automatic", "1x", "1.5x", "2x", "2.5x" or "3x".
        [[nodiscard]] static std::string_view name(Scale scale);
        // The pixels a dp takes at `scale`; none for AUTOMATIC.
        [[nodiscard]] static std::optional<float> pixels_a_dp(Scale scale);

        Scale scale = Scale::AUTOMATIC;

        bool operator==(const UI&) const = default;
    };

    struct Game {
        // Worms Armageddon's folder, the one with DATA in it. Empty until one is set.
        std::filesystem::path folder;

        bool operator==(const Game&) const = default;
    };

    // Who plays, as the other players see it.
    struct Player {
        // The most letters a name has, as its fields take it.
        static constexpr std::size_t MAX_NAME_LENGTH = 15;

        // The name the games to join are asked with, and WormNET's nick is
        // made from: as typed, empty until it is. A nick of nothing is
        // "Worm".
        std::string name;

        bool operator==(const Player&) const = default;
    };

    // How the player's games reach their players.
    struct Hosting {
        // Whether a game hosted in a WormNET room takes its players through
        // the WormNAT2 proxy, so no port has to be open; off, they connect
        // straight to this computer, whose game port must be open to them.
        bool wormnat2 = true;

        bool operator==(const Hosting&) const = default;
    };

    // The keys and buttons a match this machine plays goes by: wh-controls'
    // defaults until the Controls section changes them. The file keeps only
    // the actions changed from those, each as its line of a bindings file
    // has it (controls::triggers_text), so the defaults of a later version
    // reach the rest.
    struct Controls {
        wh::controls::BindingSet bindings = wh::controls::default_bindings();

        bool operator==(const Controls&) const = default;
    };

    // Never fails. A missing file gives the defaults, and so does a value
    // missing from it, as a file an earlier version wrote has none of the
    // values added since. A broken file, or a value of the wrong type or out
    // of range, gives the default for it and a warning in the log, as does
    // an action wh-controls has no such name for, or triggers that don't
    // read. A name is cut to a name's length.
    [[nodiscard]] static Settings load(const std::filesystem::path& file);

    [[nodiscard]] std::expected<void, std::string> save(const std::filesystem::path& file) const;

    // These settings as a first run has them, but for the game folder, the
    // player's name, how hosted games reach their players, and the window's
    // size, maximize and screen, which say where WA is, who plays, what the
    // player's network lets in and where the window was put, more than how
    // it all looks and sounds.
    [[nodiscard]] Settings reset() const;

    bool operator==(const Settings&) const = default;

    Window window;
    Sound sound;
    UI ui;
    Game game;
    Player player;
    Hosting hosting;
    // How a match is drawn: WA's display options as WA has them out of the
    // box, and the drop shadow and effects on, until the player sets them.
    game::MatchLook match;
    // The frames a race player's input goes ahead of the step it is in.
    std::int32_t race_delay = MOST_RACE_DELAY;
    Controls controls;
};

}  // namespace wh::app
