// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <string>

namespace wh::sdl {

// The program's name and version as SDL gives them to its log and to the
// system (SDL_SetAppMetadata). Set before SDL starts.
[[nodiscard]] std::expected<void, std::string> set_app_metadata(const std::string& name, const std::string& version);

}  // namespace wh::sdl
