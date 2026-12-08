// SPDX-License-Identifier: GPL-3.0-or-later
#include <system.hh>

#include <rml_names.hh>

#include <wh/sdl/input/clipboard.hh>
#include <wh/sdl/input/text_input.hh>

#include <spdlog/spdlog.h>

#include <utility>

namespace wh::rmlui {

namespace {

spdlog::level::level_enum level_of(Rml::Log::Type type) {
    switch (type) {
    case Rml::Log::LT_ERROR:
        return spdlog::level::err;
    case Rml::Log::LT_ASSERT:
        return spdlog::level::critical;
    case Rml::Log::LT_WARNING:
        return spdlog::level::warn;
    case Rml::Log::LT_DEBUG:
        return spdlog::level::debug;
    default:
        return spdlog::level::info;
    }
}

}  // namespace

System::System(SDL_Window* window) : window_(window) {}

bool System::LogMessage(Rml::Log::Type type, const Rml::String& message) {
    spdlog::log(level_of(type), "RmlUi: {}", message);
    // False would break into the debugger on an assert; the log is enough.
    return true;
}

// Without its cursor the pointer keeps the one it had.
void System::SetMouseCursor(const Rml::String& cursor_name) {
    const sdl::CursorShape shape = cursor_shape(cursor_name);
    sdl::Cursor& cursor = cursors_.at(std::to_underlying(shape));
    if (!cursor) {
        auto made = sdl::create_cursor(shape);
        if (!made) {
            spdlog::debug("no {} cursor: {}", cursor_name, made.error());
            return;
        }

        cursor = std::move(*made);
    }

    if (const auto set = sdl::set_cursor(cursor); !set) {
        spdlog::debug("the {} cursor doesn't show: {}", cursor_name, set.error());
    }
}

void System::SetClipboardText(const Rml::String& text) {
    if (const auto set = sdl::set_clipboard_text(text); !set) {
        spdlog::warn("nothing copied: {}", set.error());
    }
}

void System::GetClipboardText(Rml::String& text) { text = sdl::clipboard_text(); }

// Without text input the field still takes keys, but no typed text.
void System::ActivateKeyboard(Rml::Vector2f caret_position, float line_height) {
    const sdl::Caret caret{.x = caret_position.x, .y = caret_position.y, .height = line_height};
    if (const auto placed = sdl::set_text_input_caret(window_, caret); !placed) {
        spdlog::debug("the input method's window stays where it was: {}", placed.error());
    }

    if (sdl::text_input_active(window_)) {
        return;
    }

    if (const auto started = sdl::start_text_input(window_); !started) {
        spdlog::warn("no text input: {}", started.error());
    }
}

void System::DeactivateKeyboard() {
    if (const auto stopped = sdl::stop_text_input(window_); !stopped) {
        spdlog::warn("text input goes on: {}", stopped.error());
    }
}

}  // namespace wh::rmlui
