// SPDX-License-Identifier: GPL-3.0-or-later
// The game's terrain names and the image landscapes of its DATA\Image folder.
#include <wh/assets/maps/map.hh>

#include <array>

namespace wh::assets {

namespace {

// clang-format off
// The terrain names.
constexpr std::array<std::string_view, 29> TERRAIN_NAME_TABLE{{
    "-Beach",
    "-Desert",
    "-Farm",
    "-Forest",
    "-Hell",
    "Art",
    "Cheese",
    "Construction",
    "Desert",
    "Dungeon",
    "Easter",
    "Forest",
    "Fruit",
    "Gulf",
    "Hell",
    "Hospital",
    "Jungle",
    "Manhattan",
    "Medieval",
    "Music",
    "Pirate",
    "Snow",
    "Space",
    "Sports",
    "Tentacle",
    "Time",
    "Tools",
    "Tribal",
    "Urban",
}};

// The image landscapes of DATA\Image.
constexpr std::array<ImageLandscape, 52> IMAGE_LANDSCAPE_TABLE{{
    {"ArtClass", false},
    {"Beach", false},
    {"Birthday", false},
    {"Books", false},
    {"Canyons", false},
    {"Cars", false},
    {"Chateau", false},
    {"Chemist", false},
    {"City", false},
    {"Desert", false},
    {"Dino", false},
    {"Droids", false},
    {"EB", false},
    {"Farmyard", false},
    {"Fish", false},
    {"Flowers", false},
    {"Fruit", false},
    {"Fruity2", false},
    {"GunBox", false},
    {"Holland", false},
    {"Horny", true},
    {"Junk", true},
    {"Kermit", false},
    {"MadCows", false},
    {"Mars", false},
    {"MPSLogo", false},
    {"Mushroom", false},
    {"NewYork", false},
    {"Paris", false},
    {"Plumbing", false},
    {"Polar", false},
    {"Pumpkins", false},
    {"Rocky", false},
    {"Sci", false},
    {"Shoes", false},
    {"Snow", false},
    {"Space", false},
    {"Speccy", false},
    {"Squiggle", false},
    {"Stones", false},
    {"Sub", false},
    {"T17logo", false},
    {"T17Space", false},
    {"Tech", true},
    {"Toys", false},
    {"Train", false},
    {"Treasure", false},
    {"Village", false},
    {"Windmill", false},
    {"Witch", false},
    {"Woods", false},
    {"Wormore", false},
}};
// clang-format on

}  // namespace

std::span<const std::string_view, TERRAIN_COUNT> terrain_names() { return TERRAIN_NAME_TABLE; }

std::span<const ImageLandscape, IMAGE_LANDSCAPE_COUNT> image_landscapes() { return IMAGE_LANDSCAPE_TABLE; }

}  // namespace wh::assets
