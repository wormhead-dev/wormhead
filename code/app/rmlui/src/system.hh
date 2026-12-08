// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/cursor.hh>

#include <RmlUi/Core/SystemInterface.h>
#include <RmlUi/Core/Types.h>

#include <SDL3/SDL_video.h>

#include <array>
#include <cstddef>

namespace wh::rmlui {

// What RmlUi asks of the platform: its log goes into spdlog, and the cursor,
// the clipboard and text input go through wh-app-sdl. RmlUi's own clock stays,
// since it already reads std::chrono::steady_clock.
class System final : public Rml::SystemInterface {
public:
    // SDL's window outlives the system: the UI that owns the system goes
    // before it.
    explicit System(SDL_Window* window);

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    void SetMouseCursor(const Rml::String& cursor_name) override;
    void SetClipboardText(const Rml::String& text) override;
    void GetClipboardText(Rml::String& text) override;
    // A text field took the focus, or its caret moved.
    void ActivateKeyboard(Rml::Vector2f caret_position, float line_height) override;
    void DeactivateKeyboard() override;

private:
    static constexpr std::size_t CURSOR_COUNT = 8;

    SDL_Window* window_;
    // One for each sdl::CursorShape, made the first time it shows.
    std::array<sdl::Cursor, CURSOR_COUNT> cursors_;
};

}  // namespace wh::rmlui
