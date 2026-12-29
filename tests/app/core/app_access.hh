// SPDX-License-Identifier: GPL-3.0-or-later
// The tests' way into an App: what it shows, its notice, its match mark, what
// the Reset all settings button shows and what the game hears, and a match
// loaded at the tests' pace and what its loading screen showed and drew, none
// of which main.cc needs.
#pragma once

#include <colour/colour_picture.hh>
#include <colour/radiance_cascades.hh>
#include <colour/sky_grid.hh>
#include <colour/terrain_mask.hh>
#include <overlays/match_mark.hh>
#include <overlays/simultaneous_hud.hh>
#include <overlays/toast.hh>
#include <pages/reset_step.hh>
#include <running_app.hh>
#include <screens/loading_screen.hh>
#include <screens/match_exit.hh>
#include <screens/menu_screen.hh>
#include <screens/porthole.hh>
#include <screens/screen.hh>

#include <wh/app/app.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/game_input.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/gpu/presenter.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folder_dialog.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sound/match_sound.hh>

#include <support/gpu_support.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::gpu::testing {

// The tests' way to force the radiance cascades to fail without touching the
// presenter's other resources.
struct PresenterAccess {
    // The map terrain mask the presenter actually uploaded for its last
    // frame, as cached after the draw.
    struct TerrainUpload {
        bool uploaded = false;
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::int32_t stride = 0;
        std::uint64_t revision = 0;
        bool has_source = false;
    };

    [[nodiscard]] static TerrainUpload terrain(const Presenter& presenter) {
        return {.uploaded = presenter.colour_->cascades_.sky_.terrain_.state_->uploaded,
                .width = presenter.colour_->cascades_.sky_.terrain_.state_->width,
                .height = presenter.colour_->cascades_.sky_.terrain_.state_->height,
                .stride = presenter.colour_->cascades_.sky_.terrain_.state_->stride,
                .revision = presenter.colour_->cascades_.sky_.terrain_.state_->revision,
                .has_source = presenter.colour_->cascades_.sky_.terrain_.state_->source != nullptr};
    }

    static SDL_GPUTexture* refuse_picture_texture(SDL_GPUDevice* device, const SDL_GPUTextureCreateInfo* info) {
        if (info->format == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT) {
            in_radiance_cascades = true;
            return SDL_CreateGPUTexture(device, info);
        }

        if (info->format == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT && in_radiance_cascades) {
            SDL_SetError("radiance cascade allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        }

        return SDL_CreateGPUTexture(device, info);
    }

    static SDL_GPUBuffer* refuse_effect_buffer(SDL_GPUDevice*, const SDL_GPUBufferCreateInfo*) {
        SDL_SetError("effect buffer allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
        return nullptr;
    }

    static void refuse_resolve(Presenter& presenter) { presenter.colour_->error_ = "unsupported game image"; }

    static void refuse_global_illumination_picture(Presenter& presenter) {
        in_radiance_cascades = false;
        presenter.colour_->make_texture_ = &PresenterAccess::refuse_picture_texture;
    }

    static void refuse_effect_buffers(Presenter& presenter) {
        presenter.colour_->make_buffer_ = &PresenterAccess::refuse_effect_buffer;
    }

    static void allow_textures(Presenter& presenter) { presenter.colour_->make_texture_ = SDL_CreateGPUTexture; }

    static inline bool in_radiance_cascades = false;
};

}  // namespace wh::gpu::testing

struct wh::app::test::AppAccess {
    // The size draw_world draws the world at, and the bytes of a pixel.
    static constexpr std::int32_t WORLD_WIDTH = 640;
    static constexpr std::int32_t WORLD_HEIGHT = 480;
    static constexpr std::int32_t WORLD_CHANNELS = 4;

    [[nodiscard]] static const Screen& screen(const App& app) { return app.running_->screen(); }

    [[nodiscard]] static const Toast& toast(const App& app) { return app.running_->toast(); }

    // The map terrain mask the match's presenter uploaded for its last
    // rendered frame.
    [[nodiscard]] static wh::gpu::testing::PresenterAccess::TerrainUpload uploaded_terrain(MatchScreen& screen) {
        return wh::gpu::testing::PresenterAccess::terrain(screen.picture_.presenter_);
    }

    static void refuse_global_illumination(WorldPicture& picture) {
        wh::gpu::testing::PresenterAccess::refuse_global_illumination_picture(picture.presenter_);
    }

    static bool refuse_global_illumination(App& app) {
        auto* screen = std::get_if<MatchScreen>(&app.running_->screen_);
        if (screen == nullptr) {
            return false;
        }

        refuse_global_illumination(screen->picture_);
        return true;
    }

    static void allow_global_illumination(WorldPicture& picture) {
        wh::gpu::testing::PresenterAccess::allow_textures(picture.presenter_);
    }

    static bool refuse_effect_buffers(App& app) {
        auto* screen = std::get_if<MatchScreen>(&app.running_->screen_);
        if (screen == nullptr) {
            return false;
        }

        wh::gpu::testing::PresenterAccess::refuse_effect_buffers(screen->picture_.presenter_);
        return true;
    }

    static bool refuse_palette_rendering(App& app) {
        auto* screen = std::get_if<MatchScreen>(&app.running_->screen_);
        if (screen == nullptr) {
            return false;
        }

        wh::gpu::testing::PresenterAccess::refuse_resolve(screen->picture_.presenter_);
        return true;
    }

    static bool replace_match(App& app, game::Match&& match, const game::MatchLook& look) {
        const auto size = sdl::pixel_size(app.running_->window_);
        if (!size) {
            return false;
        }

        auto screen = MatchScreen::create(std::move(match), app.running_->device_,
                                          sdl::swapchain_format(app.running_->swapchain_), *size, look);
        if (!screen) {
            return false;
        }

        app.running_->screen_ = std::move(*screen);
        return true;
    }

    static void queue_fallback_behind_notice(App& app) {
        auto& running = *app.running_;
        running.toast_.show(running.ui_, {.heading = "Another notice", .name = {}, .reason = {}});
        running.fallback_notices_.drawn({.palette = "a test's fallback", .global_illumination = std::nullopt});
    }

    [[nodiscard]] static const MatchMark& match_mark(const App& app) { return app.running_->match_mark_; }

    [[nodiscard]] static const SimultaneousHud& simultaneous_hud(const App& app) {
        return app.running_->simultaneous_hud_;
    }

    static void follow_simultaneous_hud(App& app, MatchScreen* match) { app.running_->follow_simultaneous_hud(match); }

    [[nodiscard]] static ResetStep reset_step(const App& app) { return app.running_->reset_step(); }

    [[nodiscard]] static const rmlui::UI& ui(const App& app) { return app.running_->ui_; }

    [[nodiscard]] static const game::GameInput& game_input(const App& app) { return app.running_->game_input(); }

    // Whether the app holds the game folder's teams as it read them, which
    // it reads again when it doesn't.
    [[nodiscard]] static bool holds_team_store(const App& app) { return app.running_->team_store_.has_value(); }

    // Match setup's map and scheme, as its Map library and scheme stepper
    // would choose them, without opening their pages: the quicker way to a
    // match the offline cases play. Match setup isn't drawn again, so its
    // rows show the map and scheme from before until something redraws it.
    static void choose_map_and_scheme(App& app, game::MatchMapSource&& map, game::MatchScheme&& scheme) {
        auto& menu = std::get<MenuScreen>(app.running_->screen_);
        menu.choices_.map = std::move(map);
        menu.choices_.scheme = std::move(scheme);
    }

    // Whether the app's sound plays a sample of the Team editor's, which
    // stops as the editor closes.
    [[nodiscard]] static bool sample_playing(const App& app) { return app.running_->sound_.sample_playing(); }

    // `set_up` loads on the loading screen from the menu shown, for
    // `loading_for`, as START and PLAY REPLAY load theirs.
    static void load_match(App& app, game::MatchLoading::SetUp&& set_up, const LoadingFor& loading_for) {
        app.running_->load_match(std::move(set_up), loading_for);
    }

    // The match loading on the loading screen loaded, and on its screen, or
    // the menu back when it doesn't load: at once, as a frame would once
    // its loading is done and the screen has shown it at its pace.
    static void finish_loading(App& app) {
        app.running_->follow_loading(true);
        app.running_->follow_screen();
    }

    // The match sound the app mixes, if any.
    [[nodiscard]] static const sound::MatchSound* heard_match(const App& app) {
        return app.running_->sound_.match_.get();
    }

    // The icon's phase the loading screen shows last, and whether its last
    // frame was the loading screen's rather than the menu's.
    [[nodiscard]] static std::optional<std::int32_t> loading_phase(const LoadingScreen& loading) {
        return loading.phase_;
    }

    [[nodiscard]] static bool loading_screen_drawn(const LoadingScreen& loading) { return loading.screen_drawn_; }

    // Whether the menu's music plays, as it does while the menu shows.
    [[nodiscard]] static bool menu_music_on(const App& app) { return app.running_->sound_.menu_shown_; }

    // Whether the lens of the modern ways into a match and out of it is
    // made.
    [[nodiscard]] static bool lens_made(const App& app) {
        return app.running_->lens_.has_value() && app.running_->lens_->has_value();
    }

    // The ways into a match and out of it in the modern way, while they
    // show.
    [[nodiscard]] static const std::optional<Porthole>& entrance(const App& app) { return app.running_->entrance_; }

    [[nodiscard]] static const std::optional<MatchExit>& exit(const App& app) { return app.running_->exit_; }

    // Whether the loading behind the loading screen has ended, shown to its
    // end or not.
    [[nodiscard]] static bool loading_ended(const LoadingScreen& loading) { return loading.loading_.done(); }

    // The screen's world drawn on a texture of its own, as on a window that
    // shows: the tests' hidden windows may give none to draw on.
    [[nodiscard]] static std::expected<void, std::string> draw_world(App& app) {
        const sdl::GPUTexture texture = world_texture(app);
        return draw_world_on(app, texture);
    }

    // The same, read back: four bytes a pixel in the swapchain's format, a
    // row after another.
    [[nodiscard]] static std::expected<std::vector<std::uint8_t>, std::string> drawn_world(App& app) {
        const sdl::GPUTexture texture = world_texture(app);
        if (auto drawn = draw_world_on(app, texture); !drawn) {
            return std::unexpected(std::move(drawn.error()));
        }

        return gpu::testing::read_back(app.running_->device_, texture.get(), WORLD_WIDTH, WORLD_HEIGHT, WORLD_CHANNELS);
    }

    // The picture of the match left that the menu closes in over, and of
    // the menu that opens over a match come in, read back: four bytes a
    // pixel in the swapchain's format.
    [[nodiscard]] static std::vector<std::uint8_t> exit_picture(const App& app) {
        return read_back(app, app.running_->exit_.value().match_picture());
    }

    [[nodiscard]] static std::vector<std::uint8_t> entrance_picture(const App& app) {
        return read_back(app, app.running_->entrance_.value().picture());
    }

    [[nodiscard]] static bool wakes_minimized(const App& app) { return app.running_->wakes_minimized(); }

    // Whether the window hands out a picture to draw a frame on. A hidden
    // window gets none from SDL's offscreen video driver, and draw() then
    // draws nothing: a test of what a drawn frame does is skipped there.
    [[nodiscard]] static bool window_draws(const App& app) {
        auto buffer = sdl::CommandBuffer::acquire(app.running_->device_);
        if (!buffer) {
            return false;
        }

        const auto picture = buffer->acquire_swapchain_texture(app.running_->swapchain_);
        const bool draws = picture.has_value() && picture->texture != nullptr;
        return buffer->submit().has_value() && draws;
    }

    // `folder` chosen in the folder dialog, which the tests can't open.
    static void choose_folder(App& app, const std::filesystem::path& folder) {
        app.running_->handle(sdl::FolderChosen{.folder = folder});
    }

private:
    // A texture for draw_world, in the swapchain's format.
    [[nodiscard]] static sdl::GPUTexture world_texture(const App& app) {
        const RunningApp& running = *app.running_;
        return gpu::testing::target_texture(running.device_, sdl::swapchain_format(running.swapchain_), WORLD_WIDTH,
                                            WORLD_HEIGHT);
    }

    // A picture on the app's device, read back: four bytes a pixel.
    [[nodiscard]] static std::vector<std::uint8_t> read_back(const App& app, const sdl::SwapchainTexture& picture) {
        return gpu::testing::read_back(app.running_->device_, picture.texture, static_cast<std::int32_t>(picture.width),
                                       static_cast<std::int32_t>(picture.height), WORLD_CHANNELS);
    }

    // The screen's world drawn on `texture`.
    [[nodiscard]] static std::expected<void, std::string> draw_world_on(App& app, const sdl::GPUTexture& texture) {
        RunningApp& running = *app.running_;
        auto commands = sdl::CommandBuffer::acquire(running.device_);
        if (!commands) {
            return std::unexpected(commands.error());
        }

        const sdl::SwapchainTexture screen{.texture = texture.get(),
                                           .width = static_cast<std::uint32_t>(WORLD_WIDTH),
                                           .height = static_cast<std::uint32_t>(WORLD_HEIGHT)};
        const auto draw = [&running, &commands, &screen](auto& shown) {
            return shown.draw(running.device_, *commands, screen);
        };
        if (auto drawn = std::visit(draw, running.screen_); !drawn) {
            return drawn;
        }

        return commands->submit();
    }
};
