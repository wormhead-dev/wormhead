// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/clipboard.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_stdinc.h>

#include <memory>

namespace wh::sdl {

namespace {

struct FreeSdlString {
    void operator()(char* text) const { SDL_free(text); }
};

}  // namespace

std::string clipboard_text() {
    const std::unique_ptr<char, FreeSdlString> text(SDL_GetClipboardText());
    if (!text) {
        return {};
    }

    return text.get();
}

std::expected<void, std::string> set_clipboard_text(const std::string& text) {
    if (!SDL_SetClipboardText(text.c_str())) {
        return std::unexpected(last_error());
    }

    return {};
}

}  // namespace wh::sdl
