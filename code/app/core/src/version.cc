// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/version.hh>

#include <format>
#include <string>

namespace wh::app {

std::string version_text(const Version& version) {
    if (version.commit.empty()) {
        return std::string(version.number);
    }

    return std::format("{} ({})", version.number, version.commit);
}

}  // namespace wh::app
