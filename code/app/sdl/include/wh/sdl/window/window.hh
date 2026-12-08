// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/screens/saved_screen.hh>

#include <SDL3/SDL_video.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace wh::sdl {

enum class WindowState : std::uint8_t {
    NORMAL,
    MAXIMIZED,
};

// Fullscreen is borderless, over the whole of the window's display at the
// display's own resolution.
enum class WindowMode : std::uint8_t {
    WINDOWED,
    FULLSCREEN,
};

enum class Visibility : std::uint8_t {
    SHOWN,
    HIDDEN,
};

struct DestroyWindow {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
};

using Window = std::unique_ptr<SDL_Window, DestroyWindow>;

struct PixelSize {
    int width = 0;
    int height = 0;
};

// The window is made hidden, so nothing of it shows before show_window; its
// maximize and fullscreen wait for then. A maximized or fullscreen window
// keeps `width` by `height` as the size it returns to. It goes in the middle
// of the screen `screen` is, by its id or else its name, title bar and all;
// where the system puts it when `screen` is empty or no screen connected now
// is it.
[[nodiscard]] std::expected<Window, std::string> create_window(const char* title, int width, int height,
                                                               WindowState state, WindowMode mode,
                                                               const SavedScreen& screen = {});
// The window shows, maximized or fullscreen as it was made or set while
// hidden.
[[nodiscard]] std::expected<void, std::string> show_window(const Window& window);
// The window goes from the screen, and stays made.
[[nodiscard]] std::expected<void, std::string> hide_window(const Window& window);
// More than the window's size on a high-density display.
[[nodiscard]] std::expected<PixelSize, std::string> pixel_size(const Window& window);
// The window goes fullscreen, or back to the size and the maximize it had
// before. A hidden window does it when it shows.
[[nodiscard]] std::expected<void, std::string> set_window_mode(const Window& window, WindowMode mode);
// The window is minimized, as its system menu's Minimize does.
[[nodiscard]] std::expected<void, std::string> minimize_window(const Window& window);
// Whether the window is minimized, with nothing of it on the screen.
[[nodiscard]] bool is_minimized(const Window& window);
// Whether the window has the keyboard: it is the one in front. A hidden
// window never has.
[[nodiscard]] bool has_keyboard_focus(const Window& window);
// The window holds the mouse, or lets it go: while it has the keyboard the
// cursor is hidden and kept in it, and the mouse's moves go on past the
// screen's edges. Without the keyboard the mouse is free until it comes back.
[[nodiscard]] std::expected<void, std::string> hold_mouse(const Window& window, bool held);
// How many times a second the screen the window is on shows a new picture;
// none when SDL doesn't know.
[[nodiscard]] std::optional<float> refresh_rate(const Window& window);

}  // namespace wh::sdl
