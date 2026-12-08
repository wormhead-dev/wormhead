// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/screen_ids.hh>

#include <wh/windows/monitors.hh>

#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>

#include <string>

namespace wh::sdl {

std::string screen_id(SDL_DisplayID screen) {
    const SDL_PropertiesID properties = SDL_GetDisplayProperties(screen);
    void* monitor = properties == 0
                        ? nullptr
                        : SDL_GetPointerProperty(properties, SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr);
    return windows::monitor_path(monitor).value_or(std::string{});
}

}  // namespace wh::sdl
