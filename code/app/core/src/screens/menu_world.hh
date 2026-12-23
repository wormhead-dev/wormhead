// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <screens/world_picture.hh>

#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace wh::app {

// What the menu's pages are drawn over: the menu's scene (game::MenuScene),
// a theme's sky with WA's clouds drifting over it, over the whole screen.
// The scene's picture is the screen divided by a whole number
// (game::scene_picture), each of its pixels a square of the screen's.
class MenuWorld {
public:
    // The scene from the game's files in `game_folder`, for a screen of
    // `size` pixels in `format` (sdl::swapchain_format), drawn by `backend`
    // on `device`. A scene that doesn't load is no world, and says why.
    [[nodiscard]] static std::expected<MenuWorld, std::string> create(const std::filesystem::path& game_folder,
                                                                      const sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format,
                                                                      const sdl::PixelSize& size,
                                                                      game::DrawBackend backend);

    // The scene's steps due by `now_ms`, the app's milliseconds.
    void advance(std::uint64_t now_ms);

    // The scene drawn by `backend` from the next frame on, its picture made
    // again on `device` for it: whether it is. When that picture can't be
    // made it stays drawn as it was, with a warning.
    [[nodiscard]] bool set_backend(const sdl::GpuDevice& device, game::DrawBackend backend);

    // Whose frames the scene is drawn by.
    [[nodiscard]] game::DrawBackend backend() const { return scene_.backend(); }

    // The scene as it is now over `screen`, recorded into `commands`. A
    // screen of another size than the last gets a picture of its own on
    // `device`, each of its pixels a square of the screen's, so the last
    // row or column of squares may run past the screen's edge. When that
    // picture can't be made the scene stays at the size it had, stretched
    // over the screen, with a warning.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::GpuDevice& device,
                                                        const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen);

    [[nodiscard]] std::optional<std::string> fallback_reason() const { return picture_.fallback_reason(); }

    [[nodiscard]] std::optional<std::string> global_illumination_fallback_reason() const {
        return picture_.global_illumination_fallback_reason();
    }

private:
    MenuWorld(game::MenuScene&& scene, WorldPicture&& picture);

    game::MenuScene scene_;
    WorldPicture picture_;
};

}  // namespace wh::app
