// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_mouse.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace wh::sdl {

// The system's own cursors.
enum class CursorShape : std::uint8_t {
    ARROW,
    POINTER,
    TEXT,
    MOVE,
    RESIZE,
    CROSS,
    UNAVAILABLE,
    // Busy: the app is getting something ready.
    WAIT,
};

struct DestroyCursor {
    void operator()(SDL_Cursor* cursor) const { SDL_DestroyCursor(cursor); }
};

using Cursor = std::unique_ptr<SDL_Cursor, DestroyCursor>;

[[nodiscard]] std::expected<Cursor, std::string> create_cursor(CursorShape shape);
// The pointer shows it over the app's windows until another is set.
[[nodiscard]] std::expected<void, std::string> set_cursor(const Cursor& cursor);

}  // namespace wh::sdl
