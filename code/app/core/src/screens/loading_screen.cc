// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/loading_screen.hh>

#include <screens/menu_screen.hh>
#include <screens/world_picture.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/loading_scene.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view WORLD = "the loading screen";

}  // namespace

LoadingScreen::LoadingScreen(MenuScreen&& menu, game::MatchLoading&& loading, std::optional<Shown>&& shown, bool modern)
    : menu_(std::move(menu))
    , loading_(std::move(loading))
    , shown_(std::move(shown))
    , modern_(modern) {}

LoadingScreen LoadingScreen::create(MenuScreen&& menu, game::MatchLoading&& loading,
                                    const std::filesystem::path& game_folder, const sdl::GpuDevice& device,
                                    SDL_GPUTextureFormat format, const sdl::PixelSize& size, game::DrawBackend backend,
                                    rmlui::UI& ui, bool modern) {
    std::optional<Shown> shown;
    if (!modern) {
        auto scene = game::LoadingScene::load(filesystem::GameFolder(game_folder), size.width, size.height, backend);
        auto picture = scene ? WorldPicture::create(device, format, size, backend)
                             : std::expected<WorldPicture, std::string>(std::unexpected(scene.error()));
        if (picture) {
            shown.emplace(Shown{.scene = std::move(*scene), .picture = std::move(*picture)});
        } else {
            spdlog::warn("the loading screen is black: {}", picture.error());
        }
    }

    LoadingScreen screen{std::move(menu), std::move(loading), std::move(shown), modern};
    if (modern) {
        screen.loading_.drop_ticks();
    }

    screen.follow_set_up(ui);
    return screen;
}

void LoadingScreen::follow_set_up(rmlui::UI& ui) {
    if (!modern_ && !set_up_ && loading_.set_up()) {
        set_up_ = true;
        MenuScreen::hide(ui);
    }
}

void LoadingScreen::follow(bool in_front, std::uint64_t now_ms, rmlui::UI& ui) {
    follow_set_up(ui);
    if (modern_) {
        menu_.advance(now_ms);
    }

    const std::optional<std::int32_t> phase = loading_.follow(in_front, now_ms);
    if (phase && shown_) {
        shown_->scene.show_phase(*phase);
        phase_ = phase;
    }
}

MenuScreen LoadingScreen::take_menu(rmlui::UI& ui) {
    if (set_up_) {
        if (const auto shown = menu_.show_again(ui); !shown) {
            spdlog::warn("the menu's pages don't show again: {}", shown.error());
        }
    }

    return std::move(menu_);
}

bool LoadingScreen::set_backend(const sdl::GpuDevice& device, game::DrawBackend backend) {
    if (shown_ && !shown_->picture.use(device, backend, WORLD)) {
        return false;
    }

    if (!menu_.set_backend(device, backend)) {
        // Put back, so the two stay drawn by one backend.
        if (shown_) {
            static_cast<void>(shown_->picture.use(device, shown_->scene.backend(), WORLD));
        }

        return false;
    }

    if (shown_) {
        shown_->scene.set_backend(backend);
    }

    return true;
}

std::expected<void, std::string> LoadingScreen::draw(const sdl::GpuDevice& device, const sdl::CommandBuffer& commands,
                                                     const sdl::SwapchainTexture& screen) {
    if (!set_up_) {
        screen_drawn_ = false;
        return menu_.draw(device, commands, screen);
    }

    screen_drawn_ = true;

    if (!shown_ || screen.texture == nullptr) {
        return {};
    }

    const sdl::PixelSize size{.width = static_cast<std::int32_t>(screen.width),
                              .height = static_cast<std::int32_t>(screen.height)};
    if (shown_->picture.fit(device, size, WORLD)) {
        shown_->scene.resize(size.width, size.height);
    }

    const renderer::ClipRect place{.left = 0, .top = 0, .right = size.width, .bottom = size.height};
    const game::MenuFrame frame = shown_->scene.frame();
    auto drawn = shown_->picture.draw(commands, screen, place, frame.drawn, frame.palette);
    if (!drawn) {
        // The picture holds no texture now, so the next frame sends each again.
        shown_->scene.resize(shown_->picture.width(), shown_->picture.height());
    }

    return drawn;
}

}  // namespace wh::app
