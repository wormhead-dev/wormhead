// SPDX-License-Identifier: GPL-3.0-or-later
#include <country_platform.hh>

#include <wh/windows/country.hh>

#include <string>

namespace wh::sdl {

std::string system_country() { return windows::user_country(); }

}  // namespace wh::sdl
