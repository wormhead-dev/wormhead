// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/stage_view.hh>

#include <screens/world_picture.hh>

#include <wh/game/menu/menu_scene.hh>
#include <wh/game/menu/menu_stage.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>

#include <expected>
#include <string>
#include <utility>

namespace wh::app {

StageView::StageView(game::MenuStage&& stage, WorldPicture&& picture)
    : stage_(std::move(stage))
    , picture_(std::move(picture)) {}

std::expected<StageView, std::string> StageView::create(game::MenuStage&& stage, const sdl::GpuDevice& device,
                                                        SDL_GPUTextureFormat format) {
    auto picture =
        WorldPicture::create(device, format, {.width = game::MenuStage::WIDTH, .height = game::MenuStage::HEIGHT},
                             stage.backend(), game::MenuStage::CLEAR);
    if (!picture) {
        return std::unexpected(std::move(picture.error()));
    }

    return StageView(std::move(stage), std::move(*picture));
}

bool StageView::set_backend(const sdl::GpuDevice& device, game::DrawBackend backend) {
    if (!picture_.use(device, backend, "the menu's stage")) {
        return false;
    }

    stage_.set_backend(backend);
    return true;
}

std::expected<void, std::string> StageView::draw(const sdl::CommandBuffer& commands,
                                                 const sdl::SwapchainTexture& screen, const renderer::ClipRect& place) {
    if (screen.texture == nullptr) {
        return {};
    }

    const game::MenuFrame frame = stage_.frame();
    auto drawn = picture_.draw(commands, screen, place, frame.drawn, frame.palette);
    if (!drawn) {
        // The picture holds no texture now, so the next frame sends each again.
        stage_.forget_pictures();
    }

    return drawn;
}

}  // namespace wh::app
