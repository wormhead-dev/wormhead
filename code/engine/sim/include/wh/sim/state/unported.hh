// SPDX-License-Identifier: GPL-3.0-or-later
// The cases of the game a step reached that wh-sim does not handle yet.
// The comparisons with WA.exe report them next to the differences they
// cause. It goes away when the simulation is complete.
#pragma once

#include <algorithm>
#include <string_view>
#include <vector>

namespace wh::sim {

struct Unported {
    // Each part once, in the order first reached; the names are literals.
    std::vector<std::string_view> parts;

    void note(std::string_view part) {
        if (std::ranges::find(parts, part) == parts.end()) {
            parts.push_back(part);
        }
    }

    friend bool operator==(const Unported&, const Unported&) = default;
};

}  // namespace wh::sim
