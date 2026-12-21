// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <screens/menu_screen.hh>
#include <screens/screen_request.hh>
#include <screens/world_picture.hh>

#include <wh/game/match/loading_scene.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::sound {
class MatchSound;
}  // namespace wh::sound

namespace wh::app {

namespace test {
struct AppAccess;
}  // namespace test

// The shortest time a match's loading screen fills in, WORMHEAD's own: its
// loading is done far sooner than WA.exe's, and unpaced the bar flashes by
// and its ticks run together. About 26 ticks, one every 4%, some 20 ms
// apart.
inline constexpr std::uint64_t LOADING_FILL_MS = 500;

// A match loading (game::MatchLoading): the menu it started from, frozen,
// while its land is made, as WA's front end keeps its screen then; once it
// is set up, WA.exe's loading screen over the whole screen
// (game::LoadingScene), the menu's pages hidden. The modern one shows
// nothing of WA's loading screen and plays none of its ticks: the menu goes
// on as it was, its world moving and its pages shown, until the match is
// taken and opens out of it (Porthole). Nothing the player presses
// reaches the menu or the match meanwhile.
class LoadingScreen {
public:
    // `loading` from `menu`, its loading screen from the game's files in
    // `game_folder`, for a screen of `size` pixels in `format`
    // (sdl::swapchain_format), drawn by `backend` on `device`. A loading
    // screen that doesn't load is black, with a warning. A loading set up
    // already, as an online round's, hides the menu's pages from `ui` at
    // once, so its first frame is the loading screen's. A `modern` one
    // loads no loading screen, keeps the pages, and drops the loading's
    // ticks (MatchLoading::drop_ticks).
    [[nodiscard]] static LoadingScreen create(MenuScreen&& menu, game::MatchLoading&& loading,
                                              const std::filesystem::path& game_folder, const sdl::GpuDevice& device,
                                              SDL_GPUTextureFormat format, const sdl::PixelSize& size,
                                              game::DrawBackend backend, rmlui::UI& ui, bool modern);

    // The steps the loading made since the last call (MatchLoading::follow,
    // at `now_ms`), the icon shown at the last published while `in_front`,
    // and the menu's pages hidden from `ui` once the match is set up. The
    // modern one keeps them, and steps its menu to `now_ms`.
    void follow(bool in_front, std::uint64_t now_ms, rmlui::UI& ui);

    // Whether it is the modern way into the match, the menu live under it.
    [[nodiscard]] bool modern() const { return modern_; }

    // Whether the match's land is being made still, the menu shown and the
    // Please wait box over it; never in the modern way.
    [[nodiscard]] bool shows_please_wait() const { return !modern_ && !loading_.set_up(); }

    // Whether the match is loaded and its loading screen has shown every
    // step of it, its pace kept: the 100% tick heard and its phase drawn.
    // Modern, once it is loaded, as none of its steps shows. But an online
    // round's peers are told every step before its match is taken, as on
    // WA's loading screen, so a modern round waits for them as WA's would:
    // its peers hear the same percents, and its round starts when it would.
    [[nodiscard]] bool done() const {
        return loading_.done() && ((modern_ && !loading_.tells_peers()) || loading_.followed());
    }

    // The loaded match, or why it isn't; waits for it when it isn't done.
    [[nodiscard]] std::expected<game::Match, std::string> take() { return loading_.take(); }

    // The menu it started from, its pages shown again on `ui` when they were
    // hidden, to go back to.
    [[nodiscard]] MenuScreen take_menu(rmlui::UI& ui);

    // The menu it started from, its pages left as they are: held while the
    // round of an online match it loaded plays, its pages hidden.
    [[nodiscard]] MenuScreen hold_menu() { return std::move(menu_); }

    // The match's sound once loaded, which the loading screen's ticks play
    // on.
    [[nodiscard]] std::shared_ptr<sound::MatchSound> sound() const { return loading_.sound(); }

    // The menu and the loading screen drawn by `backend` from the next frame
    // on, their pictures made again on `device` for it: whether both are.
    [[nodiscard]] bool set_backend(const sdl::GpuDevice& device, game::DrawBackend backend);

    // The menu until the match is set up; then the loading screen over the
    // whole of `screen`, at its size, recorded into `commands`. Modern, the
    // menu all along.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::GpuDevice& device,
                                                        const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen);

    // Every key and button is the loading's, which hears none.
    [[nodiscard]] static bool apply_input(const ui::Event& /*event*/, rmlui::UI& /*ui*/) { return true; }

    [[nodiscard]] static ScreenRequest apply_action(std::string_view /*action*/, rmlui::UI& /*ui*/) {
        return ScreenRequest::NONE;
    }

    [[nodiscard]] std::optional<std::string> fallback_reason() const {
        if (!set_up_) {
            return menu_.fallback_reason();
        }

        return shown_ ? shown_->picture.fallback_reason() : std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> global_illumination_fallback_reason() const {
        if (!set_up_) {
            return menu_.global_illumination_fallback_reason();
        }

        return shown_ ? shown_->picture.global_illumination_fallback_reason() : std::nullopt;
    }

private:
    // The tests' way to what was drawn.
    friend struct test::AppAccess;

    // The loading screen's scene and the picture it is shown through.
    struct Shown {
        game::LoadingScene scene;
        WorldPicture picture;
    };

    LoadingScreen(MenuScreen&& menu, game::MatchLoading&& loading, std::optional<Shown>&& shown, bool modern);

    // The menu's pages hidden from `ui` the first time the match is set up,
    // but in the modern way.
    void follow_set_up(rmlui::UI& ui);

    MenuScreen menu_;
    game::MatchLoading loading_;
    std::optional<Shown> shown_;
    // Whether it is the modern way in: the menu live, nothing of WA's
    // loading screen.
    bool modern_;
    // Whether the match is set up and the menu's pages hidden: never in the
    // modern way.
    bool set_up_ = false;
    // The icon's phase shown last, and whether the last frame drew the
    // loading screen rather than the menu.
    std::optional<std::int32_t> phase_;
    bool screen_drawn_ = false;
};

}  // namespace wh::app
