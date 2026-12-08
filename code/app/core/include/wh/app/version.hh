// SPDX-License-Identifier: GPL-3.0-or-later
// Which WORMHEAD a build is: the version its release tag names and the
// commit the build was made from (cmake/Version.cmake).
#pragma once

#include <string>
#include <string_view>

namespace wh::app {

struct Version {
    // MAJOR.MINOR.PATCH, WH_VERSION as the configure step read it.
    std::string_view number;
    // The commit's first 12 hex digits, and "-modified" after them when the
    // build had changes not committed. Empty for a build outside a git
    // checkout.
    std::string_view commit;
};

// This build's, written as it was built.
[[nodiscard]] Version build_version();

// "1.2.3 (1a2b3c4d5e6f)", or "1.2.3" without a commit.
[[nodiscard]] std::string version_text(const Version& version);

}  // namespace wh::app
