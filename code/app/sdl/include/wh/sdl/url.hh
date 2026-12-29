// SPDX-License-Identifier: GPL-3.0-or-later
// Opening a web address in the player's browser.
#pragma once

#include <expected>
#include <string>

namespace wh::sdl {

// Opens `url` in the system's browser, as SDL_OpenURL does; why when it
// doesn't.
[[nodiscard]] std::expected<void, std::string> open_url(const std::string& url);

}  // namespace wh::sdl
