// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_locale.h>

#include <string>

namespace wh::sdl {

// The user's country from the platform's own region setting when it differs
// from the UI language; empty where SDL's preferred locales are used instead.
// preferred_country() checks that it is a country code.
[[nodiscard]] std::string system_country();

// The first valid two-letter ASCII ISO 3166-1 country code in `locales` (up to
// `count` entries, stopping at a null entry); empty when none is present.
[[nodiscard]] std::string country_from_locales(const SDL_Locale* const* locales, int count);

}  // namespace wh::sdl
