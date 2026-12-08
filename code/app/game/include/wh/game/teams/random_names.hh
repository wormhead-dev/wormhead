// SPDX-License-Identifier: GPL-3.0-or-later
// The names the Team editor gives a worm at random, where WA.exe's editor has a
// "?" beside each worm's name and fills one, or all eight at once, from a list
// of its own. WORMHEAD's list is its own, written for it.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace wh::game {

// Every name of the list, each one a worm's name the team file can hold.
[[nodiscard]] std::span<const std::string_view> random_names();

// The name of the list `draw` picks, any draw picking one.
[[nodiscard]] std::string_view random_name(std::uint32_t draw);

}  // namespace wh::game
