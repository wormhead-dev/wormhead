// SPDX-License-Identifier: GPL-3.0-or-later
// A name for what tests make in a place other tests and runs share, such as
// a folder: `prefix` and a random number.
#pragma once

#include <format>
#include <random>
#include <string>
#include <string_view>

namespace wh::testing {

// `prefix` and a random number: a name no other test, or run of the tests
// beside this one, is likely to give its folder too.
inline std::string unique_name(std::string_view prefix) {
    std::random_device random;
    return std::format("{}-{:08x}{:08x}", prefix, random(), random());
}

}  // namespace wh::testing
