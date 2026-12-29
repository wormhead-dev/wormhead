// SPDX-License-Identifier: GPL-3.0-or-later
// Where WORMHEAD's releases are on GitHub: the one place that names the
// repository.
#pragma once

#include <string_view>

namespace wh::update {

// GitHub's answer here names the latest release's tag; the release check
// asks it.
inline constexpr std::string_view LATEST_RELEASE_URL =
    "https://api.github.com/repos/wormhead-dev/wormhead/releases/latest";

// The page a player downloads a release from.
inline constexpr std::string_view RELEASES_PAGE_URL = "https://github.com/wormhead-dev/wormhead/releases";

}  // namespace wh::update
