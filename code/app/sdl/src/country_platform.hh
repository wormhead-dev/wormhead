// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::sdl {

// The user's country from the platform's own region setting when it differs
// from the UI language; empty where SDL's preferred locales are used instead.
[[nodiscard]] std::string system_country();

}  // namespace wh::sdl
