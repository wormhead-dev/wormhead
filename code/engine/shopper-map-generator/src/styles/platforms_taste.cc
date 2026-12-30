// SPDX-License-Identifier: GPL-3.0-or-later
// The five themes and how often each piece comes up in them.
#include <styles/platforms_taste.hh>

#include <drawing/openings.hh>
#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>

namespace wh::shopper_map_generator {

namespace {

enum class Theme : std::uint8_t {
    ARCADE,
    CASTLE,
    FACTORY,
    FLEET,
    WAREHOUSE
};

struct Favourites {
    WeightedTable<BigPiece> big_pieces;
    WeightedTable<ShelfKind> shelves;
    WeightedTable<TopPiece> tops;
    WeightedTable<UnderPiece> unders;
    Stretch tile_rows;  // the fewest and the most
};

Favourites favourites_of(Theme theme) {
    switch (theme) {
    case Theme::ARCADE:
        return {.big_pieces = {{BigPiece::CROOK, 7},
                               {BigPiece::SLAB, 4},
                               {BigPiece::PYRAMID, 2},
                               {BigPiece::HULL, 2},
                               {BigPiece::HILL, 3},
                               {BigPiece::TOWER, 1},
                               {BigPiece::TREE, 2}},
                .shelves = {{ShelfKind::FLAT, 4},
                            {ShelfKind::STAIRS, 4},
                            {ShelfKind::CLUMP, 4},
                            {ShelfKind::ROOM, 2},
                            {ShelfKind::TEETH, 1}},
                .tops = {{TopPiece::PIPE, 5},
                         {TopPiece::BLOCK, 4},
                         {TopPiece::BUSH, 3},
                         {TopPiece::POST, 1},
                         {TopPiece::STACK, 3},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LUMP, 4},
                           {UnderPiece::LAMP, 2},
                           {UnderPiece::SPIKES, 1},
                           {UnderPiece::BAR, 2},
                           {UnderPiece::NONE, 2}},
                .tile_rows = {1, 3}};
    case Theme::CASTLE:
        return {.big_pieces = {{BigPiece::KEEP, 5},
                               {BigPiece::CROOK, 5},
                               {BigPiece::SLAB, 3},
                               {BigPiece::TOWER, 2},
                               {BigPiece::PYRAMID, 1}},
                .shelves = {{ShelfKind::TEETH, 5},
                            {ShelfKind::FLAT, 3},
                            {ShelfKind::STAIRS, 3},
                            {ShelfKind::ROOM, 3},
                            {ShelfKind::CLUMP, 1}},
                .tops = {{TopPiece::BLOCK, 4},
                         {TopPiece::POST, 2},
                         {TopPiece::STACK, 3},
                         {TopPiece::HUT, 3},
                         {TopPiece::BUSH, 1}},
                .unders = {{UnderPiece::SPIKES, 5},
                           {UnderPiece::LUMP, 3},
                           {UnderPiece::LAMP, 3},
                           {UnderPiece::BAR, 1},
                           {UnderPiece::NONE, 1}},
                .tile_rows = {0, 1}};
    case Theme::FACTORY:
        return {.big_pieces = {{BigPiece::CROOK, 4},
                               {BigPiece::RAMP, 5},
                               {BigPiece::TOWER, 4},
                               {BigPiece::MACHINE, 4},
                               {BigPiece::SLAB, 2}},
                .shelves = {{ShelfKind::BELT, 5}, {ShelfKind::SLOPE, 5}, {ShelfKind::FLAT, 3}, {ShelfKind::ROOM, 1}},
                .tops = {{TopPiece::BLOCK, 5},
                         {TopPiece::STACK, 4},
                         {TopPiece::POST, 2},
                         {TopPiece::PIPE, 3},
                         {TopPiece::HUT, 2},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LAMP, 4}, {UnderPiece::BAR, 4}, {UnderPiece::LUMP, 1}, {UnderPiece::NONE, 2}},
                .tile_rows = {0, 1}};
    case Theme::FLEET:
        return {.big_pieces = {{BigPiece::HULL, 9}, {BigPiece::CROOK, 3}, {BigPiece::TOWER, 1}},
                .shelves = {{ShelfKind::CLUMP, 5}, {ShelfKind::FLAT, 3}, {ShelfKind::STAIRS, 2}, {ShelfKind::ROOM, 1}},
                .tops = {{TopPiece::POST, 2},
                         {TopPiece::BLOCK, 5},
                         {TopPiece::STACK, 4},
                         {TopPiece::BUSH, 1},
                         {TopPiece::HUT, 3},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LAMP, 3}, {UnderPiece::LUMP, 4}, {UnderPiece::BAR, 2}, {UnderPiece::NONE, 2}},
                .tile_rows = {0, 2}};
    default:  // Theme::WAREHOUSE
        break;
    }

    return {.big_pieces = {{BigPiece::SLAB, 6}, {BigPiece::CROOK, 6}, {BigPiece::MACHINE, 2}, {BigPiece::PYRAMID, 2}},
            .shelves = {{ShelfKind::FLAT, 7}, {ShelfKind::ROOM, 4}, {ShelfKind::SLOPE, 2}, {ShelfKind::STAIRS, 1}},
            .tops = {{TopPiece::STACK, 6},
                     {TopPiece::BLOCK, 5},
                     {TopPiece::HUT, 3},
                     {TopPiece::TABLE, 1},
                     {TopPiece::POST, 1}},
            .unders = {{UnderPiece::BAR, 4}, {UnderPiece::LAMP, 3}, {UnderPiece::LUMP, 2}, {UnderPiece::NONE, 2}},
            .tile_rows = {0, 0}};
}

}  // namespace

PlatformsTaste pick_platforms_taste(math::RandomSource& random) {
    const Favourites favourites =
        favourites_of(random.pick({Theme::ARCADE, Theme::CASTLE, Theme::FACTORY, Theme::FLEET, Theme::WAREHOUSE}));
    PlatformsTaste taste;
    taste.big_pieces = varied(random, favourites.big_pieces);
    taste.shelves = varied(random, favourites.shelves);
    taste.tops = varied(random, favourites.tops);
    taste.unders = varied(random, favourites.unders, std::optional(UnderPiece::NONE));
    taste.tile_rows = random.between(favourites.tile_rows.from, favourites.tile_rows.to);
    taste.thick = random.pick({16, 20, 24, 28});
    taste.capped = random.chance(40);
    return taste;
}

}  // namespace wh::shopper_map_generator
