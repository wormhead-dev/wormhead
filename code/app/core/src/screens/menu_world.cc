// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/menu_world.hh>

#include <screens/world_picture.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/scene_picture.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <utility>

namespace wh::app {

MenuWorld::MenuWorld(game::MenuScene&& scene, WorldPicture&& picture)
    : scene_(std::move(scene))
    , picture_(std::move(picture)) {}

std::expected<MenuWorld, std::string> MenuWorld::create(const std::filesystem::path& game_folder,
                                                        const sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                        const sdl::PixelSize& size, game::DrawBackend backend) {
    const game::ScenePicture fitted = game::scene_picture(size.width, size.height);
    auto scene = game::MenuScene::load(filesystem::GameFolder(game_folder), fitted.width, fitted.height);
    if (!scene) {
        return std::unexpected(std::move(scene.error()));
    }

    scene->set_backend(backend);
    auto picture =
        WorldPicture::create(device, format, {.width = fitted.width, .height = fitted.height}, scene->backend());
    if (!picture) {
        return std::unexpected(std::move(picture.error()));
    }

    return MenuWorld(std::move(*scene), std::move(*picture));
}

void MenuWorld::advance(std::uint64_t now_ms) { scene_.advance(now_ms); }

bool MenuWorld::set_backend(const sdl::GpuDevice& device, game::DrawBackend backend) {
    if (!picture_.use(device, backend, "the menu's sky")) {
        return false;
    }

    scene_.set_backend(backend);
    return true;
}

std::expected<void, std::string> MenuWorld::draw(const sdl::GpuDevice& device, const sdl::CommandBuffer& commands,
                                                 const sdl::SwapchainTexture& screen) {
    if (screen.texture == nullptr) {
        return {};
    }

    const auto width = static_cast<std::int32_t>(screen.width);
    const auto height = static_cast<std::int32_t>(screen.height);
    const game::ScenePicture fitted = game::scene_picture(width, height);
    if (picture_.fit(device, {.width = fitted.width, .height = fitted.height}, "the menu's sky")) {
        scene_.resize(fitted.width, fitted.height);
    }

    // Each of the picture's pixels a square of the screen's; a picture of
    // another size, one that couldn't be made, stretched over the screen.
    renderer::ClipRect place{.left = 0, .top = 0, .right = width, .bottom = height};
    if (picture_.width() == fitted.width && picture_.height() == fitted.height) {
        place.right = fitted.width * fitted.scale;
        place.bottom = fitted.height * fitted.scale;
    }

    const game::MenuFrame frame = scene_.frame();
    auto drawn = picture_.draw(commands, screen, place, frame.drawn, frame.palette);
    if (!drawn) {
        // The picture holds no texture now, so the next frame sends each again.
        scene_.resize(picture_.width(), picture_.height());
    }

    return drawn;
}

}  // namespace wh::app
