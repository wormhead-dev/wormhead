// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/url.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_misc.h>

namespace wh::sdl {

std::expected<void, std::string> open_url(const std::string& url) {
    if (!SDL_OpenURL(url.c_str())) {
        return std::unexpected(last_error());
    }
    return {};
}

}  // namespace wh::sdl
