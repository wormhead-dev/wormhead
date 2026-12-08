// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/window/window.hh>

#include <screens/screen_names.hh>
#include <window/window_place.hh>
#include <window/window_queries.hh>

#include <wh/sdl/messages.hh>
#include <wh/sdl/screens/saved_screen.hh>

#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_properties.h>

#include <cstdint>
#include <tuple>

namespace wh::sdl {

std::expected<Window, std::string> create_window(const char* title, int width, int height, WindowState state,
                                                 WindowMode mode, const SavedScreen& screen) {
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    if (state == WindowState::MAXIMIZED) {
        flags |= SDL_WINDOW_MAXIMIZED;
    }

    if (mode == WindowMode::FULLSCREEN) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }

    const SDL_PropertiesID properties = SDL_CreateProperties();
    if (properties == 0) {
        return std::unexpected(last_error());
    }

    // SDL refuses a property only for want of memory, and then the window
    // isn't made either.
    SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, static_cast<std::int64_t>(flags));
    // Left out, the place is the system's. Made on its screen, the window has
    // that screen's pixel density from the start.
    const SDL_DisplayID on = screen_saved(screen);
    if (on != 0) {
        const auto centred = static_cast<std::int64_t>(SDL_WINDOWPOS_CENTERED_DISPLAY(on));
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, centred);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, centred);
    }

    Window window(SDL_CreateWindowWithProperties(properties));
    SDL_DestroyProperties(properties);
    if (!window) {
        return std::unexpected(last_error());
    }

    // SDL centres the inside alone, so a window nearly as tall as the screen
    // has its title bar above it, and keeps a size from a bigger screen. A
    // window system that can't place windows leaves it where SDL put it.
    if (on != 0) {
        std::ignore = place_on_screen(window.get(), on);
    }

    return window;
}

std::expected<void, std::string> show_window(const Window& window) {
    if (!SDL_ShowWindow(window.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::string> hide_window(const Window& window) {
    if (!SDL_HideWindow(window.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<PixelSize, std::string> window_pixel_size(SDL_Window* window) {
    PixelSize size;
    if (!SDL_GetWindowSizeInPixels(window, &size.width, &size.height)) {
        return std::unexpected(last_error());
    }

    return size;
}

std::expected<PixelSize, std::string> pixel_size(const Window& window) { return window_pixel_size(window.get()); }

std::expected<void, std::string> set_window_mode(const Window& window, WindowMode mode) {
    // With no fullscreen display mode chosen, SDL's fullscreen keeps the
    // display's own mode.
    if (!SDL_SetWindowFullscreen(window.get(), mode == WindowMode::FULLSCREEN)) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::string> minimize_window(const Window& window) {
    if (!SDL_MinimizeWindow(window.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

bool is_minimized(const Window& window) { return (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) != 0; }

bool has_keyboard_focus(const Window& window) {
    return (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

// SDL's relative mode is the window's own: SDL lets the mouse go as the
// window loses the keyboard, and holds it again as it comes back.
std::expected<void, std::string> hold_mouse(const Window& window, bool held) {
    if (!SDL_SetWindowRelativeMouseMode(window.get(), held)) {
        return std::unexpected(last_error());
    }

    return {};
}

std::optional<float> refresh_rate(const Window& window) {
    const SDL_DisplayID screen = SDL_GetDisplayForWindow(window.get());
    const SDL_DisplayMode* mode = screen == 0 ? nullptr : SDL_GetCurrentDisplayMode(screen);
    // SDL says 0 for a rate it doesn't know.
    if (mode == nullptr || !(mode->refresh_rate > 0.0F)) {
        return std::nullopt;
    }

    return mode->refresh_rate;
}

}  // namespace wh::sdl
