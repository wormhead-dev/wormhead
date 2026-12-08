// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/random_names.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace wh::game {

namespace {

constexpr std::array<std::string_view, 64> NAMES{
    "Noodle",       "Pickles",        "Gumboot",       "Turnip",       "Mudlark",       "Bramble",      "Pebble",
    "Sprocket",     "Biscuit",        "Fudge",         "Wobble",       "Gristle",       "Nibbles",      "Kipper",
    "Sludge",       "Pudding",        "Crumpet",       "Parsnip",      "Bodger",        "Tinker",       "Puddle",
    "Digby",        "Mossy",          "Thistle",       "Nettle",       "Sorrel",        "Major Mud",    "Doctor Dig",
    "Lady Loam",    "Professor Silt", "Agent Earth",   "Baron Burrow", "Count Crumble", "Duke of Dirt", "Old Gravel",
    "Big Clod",     "Little Pip",     "Trowel",        "Compost",      "Peat Bog",      "Wiggles",      "Sir Squirm",
    "Captain Coil", "Slinky",         "Rumble",        "Kaboom Kate",  "Fizz",          "Dynamo",       "Flinch",
    "Dodger",       "Lucky Len",      "Butterfingers", "Sticky",       "Fuse",          "Crater",       "Splat",
    "Ricochet",     "Blinky",         "Gusty",         "Soggy Pete",   "Twitch",        "Clumsy Clem",  "Smudge",
    "Last Hope",
};

}  // namespace

std::span<const std::string_view> random_names() { return NAMES; }

std::string_view random_name(std::uint32_t draw) { return NAMES.at(draw % NAMES.size()); }

}  // namespace wh::game
