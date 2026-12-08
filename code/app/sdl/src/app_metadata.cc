// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/app_metadata.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_init.h>

#include <expected>
#include <string>

namespace wh::sdl {

std::expected<void, std::string> set_app_metadata(const std::string& name, const std::string& version) {
    // No identifier: SDL then names the program by its executable.
    if (!SDL_SetAppMetadata(name.c_str(), version.c_str(), nullptr)) {
        return std::unexpected(last_error());
    }

    return {};
}

}  // namespace wh::sdl
