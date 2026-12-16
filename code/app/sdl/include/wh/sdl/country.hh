// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::sdl {

// The user's two-letter ISO 3166-1 country code (as "PL" or "GB"): Windows'
// nation setting where available, else the first country SDL's preferred
// locales name. Empty when none is known.
[[nodiscard]] std::string preferred_country();

}  // namespace wh::sdl
