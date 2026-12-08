// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/filesystem/game_folder.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace wh::game {

// What the stage's worm does about the page, by the control lit on it.
enum class StageMood : std::uint8_t {
    // On with what it was at.
    NONE,
    // A Local Game: it draws a bazooka.
    LOCAL,
    // WormNET: it calls on the radio.
    WORMNET,
    // A Steam game: it looks out for friends.
    STEAM,
    // The teams: it stands to be picked.
    TEAMS,
    // Play: it jumps for joy.
    PLAY,
};

// The menu's stage: a worm on an island with a grave beside it, drawn as a
// match draws them, by the display, from WA's own sprites in the game's
// files. The worm is at rest as a worm in a match is: breathing, blinking,
// looking about, and making something of the page's lit control
// (StageMood). The grave is one of WA's, another from one stage to the
// next. The island is cut from a theme's art.
class MenuStage {
public:
    // The picture's size, a sprite's pixel to each of its pixels. The app
    // shows it larger.
    static constexpr std::int32_t WIDTH = 120;
    static constexpr std::int32_t HEIGHT = 88;

    // The stage from the game's files in `folder`, drawn by the SDL backend.
    // `seed` picks the grave, and sets when the worm fidgets and how. A
    // folder without the Gfx archive, the worm at rest in it, or the theme's
    // Level.dir with a text.img is no stage, and says why; any other sprite
    // it hasn't is a move the worm doesn't make, and without a grave's the
    // island has none.
    [[nodiscard]] static std::expected<MenuStage, std::string> load(const filesystem::GameFolder& folder,
                                                                    std::uint32_t seed);

    MenuStage(MenuStage&&) noexcept;
    MenuStage& operator=(MenuStage&&) noexcept;
    ~MenuStage();

    // The steps due by `now_ms`, the app's milliseconds: 50 a second.
    void advance(std::uint64_t now_ms);

    // A mood other than the last has the worm react, and then go back to
    // rest.
    void set_mood(StageMood mood);

    // The stage as it is now, for a picture WIDTH by HEIGHT: CLEAR where
    // the sky shows. Every frame of ops must reach the GPU, which keeps the
    // pictures the next one reads.
    [[nodiscard]] MenuFrame frame();

    // The palette index of a frame's pixels that are no part of the stage.
    static constexpr std::uint8_t CLEAR = 0;

    // The next frame is for a GPU that holds none of the stage's pictures:
    // after a frame that never reached it.
    void forget_pictures();

    // Drawn by `backend` from the next frame on. Another backend's frames are
    // for a GPU that holds none of the stage's pictures.
    void set_backend(DrawBackend backend);

    // The backend set last; the SDL backend at first.
    [[nodiscard]] DrawBackend backend() const;

private:
    struct Parts;

    explicit MenuStage(std::unique_ptr<Parts> parts);

    std::unique_ptr<Parts> parts_;
};

}  // namespace wh::game
