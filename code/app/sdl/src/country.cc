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

// A country code is two ASCII letters. This is the app's one check of it:
// the platform's own answer goes through it too.
bool is_country_code(std::string_view text) {
    return text.size() == ISO2_LENGTH && is_ascii_letter(text[0]) && is_ascii_letter(text[1]);
}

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
        if (is_country_code(candidate)) {
            return std::string(candidate);
        }
    }

    return {};
}

std::string preferred_country() {
    if (std::string country = system_country(); is_country_code(country)) {
        return country;
    }

    int count = 0;
    const std::unique_ptr<SDL_Locale*, FreeLocales> locales(SDL_GetPreferredLocales(&count));
    return country_from_locales(locales.get(), count);
}

}  // namespace wh::sdl
