// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/country.hh>

#include <country_platform.hh>

#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_stdinc.h>

#include <string>
#include <string_view>

namespace wh::sdl {

std::string preferred_country() {
    if (std::string country = system_country(); !country.empty()) {
        return country;
    }

    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (locales == nullptr) {
        return {};
    }

    std::string found;
    for (int index = 0; index < count && locales[index] != nullptr; ++index) {
        if (locales[index]->country != nullptr) {
            const std::string_view candidate(locales[index]->country);
            if (candidate.size() == 2) {
                found = std::string(candidate);
                break;
            }
        }
    }

    SDL_free(static_cast<void*>(locales));
    return found;
}

}  // namespace wh::sdl
