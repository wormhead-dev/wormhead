// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::sdl {

// What the SDL call that failed last reports.
[[nodiscard]] std::string last_error();
void show_error(const char* title, const std::string& text);

}  // namespace wh::sdl
