// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/filesystem/game_folder.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace wh::game {

// What WA.exe shows while a match loads: the screen cleared to black, and from
// the loading's first published step on, the CD icon at that step's phase,
// drawn as the game draws it on the match's display
// (renderer::loading_screen_calls), in the colours its warm-up leaves
// (renderer::build_loading_art).
class LoadingScene {
public:
    // The scene from the game's files in `folder`, for a picture `width` by
    // `height` pixels, drawn by `backend`. A folder whose Gfx0.dir doesn't
    // open, or whose cdrom.spr doesn't read, is no scene, and says why; one
    // without cdrom.spr shows black alone, as WA's does.
    [[nodiscard]] static std::expected<LoadingScene, std::string> load(const filesystem::GameFolder& folder,
                                                                       std::int32_t width, std::int32_t height,
                                                                       DrawBackend backend);

    LoadingScene(LoadingScene&&) noexcept;
    LoadingScene& operator=(LoadingScene&&) noexcept;
    ~LoadingScene();

    // The loading published a step at `phase` while the window was in
    // front: the icon is drawn at it from the next frame on, until the next
    // one.
    void show_phase(std::int32_t phase);

    // The scene as it is now, as any scene hands it to the GPU: a MenuFrame
    // is the menu's name for that, not a menu's. Every frame of ops must
    // reach the GPU, which keeps the pictures the next one reads.
    [[nodiscard]] MenuFrame frame();

    // The picture is `width` by `height` pixels from the next frame on, and
    // its frames are for a GPU that holds none of its pictures.
    void resize(std::int32_t width, std::int32_t height);

    // Drawn by `backend` from the next frame on. Another backend's frames are
    // for a GPU that holds none of the scene's pictures.
    void set_backend(DrawBackend backend);

    [[nodiscard]] DrawBackend backend() const;

private:
    // The art and the display that draws it, which points at it: on the
    // heap, so the scene moves.
    struct Parts;

    explicit LoadingScene(std::unique_ptr<Parts> parts);

    std::unique_ptr<Parts> parts_;
};

}  // namespace wh::game
