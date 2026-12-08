// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/window/video.hh>

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_version.h>
#include <SDL3/SDL_video.h>

#include <format>

namespace wh::sdl {

Video::Video() : held_(SDL_InitSubSystem(SDL_INIT_VIDEO)) {}

Video::~Video() {
    if (held_) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
}

std::string version() {
    const int number = SDL_GetVersion();
    return std::format("{}.{}.{}", SDL_VERSIONNUM_MAJOR(number), SDL_VERSIONNUM_MINOR(number),
                       SDL_VERSIONNUM_MICRO(number));
}

std::string video_driver() {
    const char* driver = SDL_GetCurrentVideoDriver();
    return driver == nullptr ? std::string() : std::string(driver);
}

}  // namespace wh::sdl
