// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <screens/world_picture.hh>

#include <wh/game/menu/menu_stage.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>

#include <SDL3/SDL_gpu.h>

#include <expected>
#include <string>

namespace wh::app {

// The menu's stage (game::MenuStage) as the screen shows it: drawn on the
// GPU as a match is, and shown over what the screen holds, the menu's sky,
// which shows through wherever the stage has nothing.
class StageView {
public:
    // `stage` drawn on `device` for screens of `format`
    // (sdl::swapchain_format).
    [[nodiscard]] static std::expected<StageView, std::string> create(game::MenuStage&& stage,
                                                                      const sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format);

    [[nodiscard]] game::MenuStage& stage() { return stage_; }

    // The stage drawn by `backend` from the next frame on, its picture made
    // again on `device` for it: whether it is. When that picture can't be
    // made it stays drawn as it was, with a warning.
    [[nodiscard]] bool set_backend(const sdl::GpuDevice& device, game::DrawBackend backend);

    // The stage as it is now over `place` of `screen`, recorded into
    // `commands`: each of its pixels a square of the screen's when the place
    // is a whole number of times its size.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place);

private:
    StageView(game::MenuStage&& stage, WorldPicture&& picture);

    game::MenuStage stage_;
    WorldPicture picture_;
};

}  // namespace wh::app
