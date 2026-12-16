// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

// Windows only: wh-app-windows is built on Windows alone.
namespace wh::windows {

// The user's two-letter ISO 3166-1 country code from Windows' nation setting
// (as "PL" or "GB"), or empty when Windows gives none.
[[nodiscard]] std::string user_country();

}  // namespace wh::windows
