// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/country.hh>

#include <country_platform.hh>

#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_stdinc.h>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace wh::sdl {

namespace {

constexpr std::size_t ISO2_LENGTH = 2;

struct FreeLocales {
    void operator()(SDL_Locale** locales) const { SDL_free(static_cast<void*>(locales)); }
};

bool is_ascii_letter(char letter) { return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z'); }

}  // namespace

std::string country_from_locales(const SDL_Locale* const* locales, int count) {
    if (locales == nullptr || count <= 0) {
        return {};
    }

    for (int index = 0; index < count && locales[index] != nullptr; ++index) {
        if (locales[index]->country == nullptr) {
            continue;
        }

        const std::string_view candidate(locales[index]->country);
        if (candidate.size() == ISO2_LENGTH && is_ascii_letter(candidate[0]) && is_ascii_letter(candidate[1])) {
            return std::string(candidate);
        }
    }

    return {};
}

std::string preferred_country() {
    if (std::string country = system_country(); !country.empty()) {
        return country;
    }

    int count = 0;
    const std::unique_ptr<SDL_Locale*, FreeLocales> locales(SDL_GetPreferredLocales(&count));
    return country_from_locales(locales.get(), count);
}

}  // namespace wh::sdl
