// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/filesystem/game_folder.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/palette/palette.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace wh::game {

// A frame of the menu's scene or its stage: what its backend drew and the
// colours it is shown in.
struct MenuFrame {
    WorldPixels drawn;
    renderer::Palette palette{};
};

// What the main menu is drawn over: a theme's sky, and the clouds drifting
// across it, as WA.exe draws them in a match. The sky is the theme's
// gradient.img, built and pushed as a match's at the stock map height. The
// clouds are the match's landscape decor: scattered in WA's layout over a
// map as wide as the picture, moving 50 steps a second as WA moves them,
// with no wind. Nothing else is on the map.
class MenuScene {
public:
    // The scene from the game's files in `folder`, for a picture `width` by
    // `height` pixels, drawn by the SDL backend. A folder without the Gfx
    // archive, the theme's Level.dir, its gradient.img or a cloud sprite is
    // no scene, and says why.
    [[nodiscard]] static std::expected<MenuScene, std::string> load(const filesystem::GameFolder& folder,
                                                                    std::int32_t width, std::int32_t height);

    MenuScene(MenuScene&&) noexcept;
    MenuScene& operator=(MenuScene&&) noexcept;
    ~MenuScene();

    // The steps due by `now_ms`, the app's milliseconds.
    void advance(std::uint64_t now_ms);

    // The scene as it is now. Every frame of ops must reach the GPU, which
    // keeps the pictures the next one reads.
    [[nodiscard]] MenuFrame frame();

    // The picture is `width` by `height` pixels from the next frame on, and
    // its frames are for a GPU that holds none of its pictures. The clouds
    // stay where they are, on a map as wide as the new picture.
    void resize(std::int32_t width, std::int32_t height);

    // Drawn by `backend` from the next frame on. Another backend's frames are
    // for a GPU that holds none of the scene's pictures.
    void set_backend(DrawBackend backend);

    // The backend set last; the SDL backend at first.
    [[nodiscard]] DrawBackend backend() const;

private:
    // The art, the clouds and the display that draws them, which point at
    // each other: on the heap, so the scene moves.
    struct Parts;

    explicit MenuScene(std::unique_ptr<Parts> parts);

    std::unique_ptr<Parts> parts_;
};

}  // namespace wh::game
