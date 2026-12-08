// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/window/cursor.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_mouse.h>

namespace wh::sdl {

namespace {

SDL_SystemCursor system_cursor(CursorShape shape) {
    switch (shape) {
    case CursorShape::ARROW:
        return SDL_SYSTEM_CURSOR_DEFAULT;
    case CursorShape::POINTER:
        return SDL_SYSTEM_CURSOR_POINTER;
    case CursorShape::TEXT:
        return SDL_SYSTEM_CURSOR_TEXT;
    case CursorShape::MOVE:
        return SDL_SYSTEM_CURSOR_MOVE;
    case CursorShape::RESIZE:
        return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case CursorShape::CROSS:
        return SDL_SYSTEM_CURSOR_CROSSHAIR;
    case CursorShape::UNAVAILABLE:
        return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    case CursorShape::WAIT:
        return SDL_SYSTEM_CURSOR_WAIT;
    }

    return SDL_SYSTEM_CURSOR_DEFAULT;
}

}  // namespace

std::expected<Cursor, std::string> create_cursor(CursorShape shape) {
    Cursor cursor(SDL_CreateSystemCursor(system_cursor(shape)));
    if (!cursor) {
        return std::unexpected(last_error());
    }

    return cursor;
}

std::expected<void, std::string> set_cursor(const Cursor& cursor) {
    if (!SDL_SetCursor(cursor.get())) {
        return std::unexpected(last_error());
    }

    return {};
}

}  // namespace wh::sdl
