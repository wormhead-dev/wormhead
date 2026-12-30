// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the shelves. The numbers are their own shapes and the spread of their
// sizes, in pixels.
#include <styles/platforms_shelves.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

void PlatformsShelves::fill_levels() {
    constexpr std::int32_t LEVELS = 3;
    constexpr std::int32_t TRIES = 10;
    constexpr std::int32_t TRIES_PER_LENGTH = 3;
    const std::int32_t inner_right = MAP_WIDTH - land_.side();
    const std::int32_t first = random_.between(120, 160);
    const std::int32_t last = land_.floor() - random_.between(120, 150);

    for (std::int32_t level = 0; level < LEVELS; ++level) {
        const std::int32_t level_y = first + (last - first) * level / (LEVELS - 1);
        std::int32_t x = land_.side() + (random_.chance(50) ? 0 : random_.between(60, 220));

        while (x < inner_right - 80) {
            const Stretch lengths = random_.pick({Stretch{90, 170}, Stretch{200, 320}, Stretch{280, 460}});
            std::int32_t length = on_tiles(random_.between(lengths.from, lengths.to));

            if (x + length > inner_right - 70) {  // the last one joins the wall or stops short
                length = random_.chance(50) ? inner_right - x : inner_right - 80 - x;

                if (length < 70) {
                    break;
                }
            }

            bool added = false;

            for (std::int32_t attempt = 1; attempt <= TRIES && !added; ++attempt) {
                const std::int32_t y = on_tiles(level_y + random_.between(-44, 44));
                added = add(pick_weighted(random_, taste_.shelves), x, y, length);

                if (!added && attempt % TRIES_PER_LENGTH == 0) {
                    length = std::max(112, on_tiles(length * 3 / 4));
                }
            }

            x += added ? length + random_.between(80, 200) : 40;
        }
    }
}

bool PlatformsShelves::has_room(ShelfKind kind, const Shelf& shelf) const {
    // How far the kind reaches above the shelf and below it.
    std::int32_t above = 0;
    std::int32_t below = 0;
    bool wants_length = true;

    switch (kind) {
    case ShelfKind::STAIRS:
        above = 4 * TILE;
        break;
    case ShelfKind::SLOPE:
        above = 70;
        below = 70;
        break;
    case ShelfKind::ROOM:
        above = 76;
        break;
    case ShelfKind::BELT:
        below = 10;
        break;
    case ShelfKind::CLUMP:
        below = 3 * TILE;
        wants_length = false;
        break;
    case ShelfKind::TEETH:
        above = 14;
        wants_length = false;
        break;
    default:  // ShelfKind::FLAT
        wants_length = false;
        break;
    }

    const std::int32_t right = shelf.x + shelf.length;
    const std::int32_t clear_left = shelf.x == land_.side() ? shelf.x : shelf.x - 60;
    const std::int32_t clear_right = right == MAP_WIDTH - land_.side() ? right : right + 60;
    return (!wants_length || shelf.length >= 130) &&
           canvas_.is_free(std::max(clear_left, 0), shelf.y - 52 - above, std::min(clear_right, MAP_WIDTH),
                           shelf.y + taste_.thick + 52 + below);
}

bool PlatformsShelves::add(ShelfKind kind, std::int32_t x, std::int32_t y, std::int32_t length) {
    const std::int32_t right = x + length;
    Shelf shelf{.x = x, .y = y, .length = length, .top = {x, right}, .underside = {x, right}};

    if (!has_room(kind, shelf)) {
        return false;
    }

    // The wall must be there to hold a shelf that touches it.
    if (x == land_.side()) {
        canvas_.rect(0, y - 24, land_.side(), y + taste_.thick + 24);
    }

    if (right == MAP_WIDTH - land_.side()) {
        canvas_.rect(right, y - 24, MAP_WIDTH, y + taste_.thick + 24);
    }

    canvas_.rect(x, y, right, y + taste_.thick);
    shape(kind, shelf);

    if (taste_.capped && (kind == ShelfKind::FLAT || kind == ShelfKind::CLUMP || kind == ShelfKind::STAIRS)) {
        canvas_.rect(x, y - 4, x + 12, y + taste_.thick + 4);
        canvas_.rect(right - 12, y - 4, right, y + taste_.thick + 4);
    }

    land_.add_top(y, shelf.top.from, shelf.top.to);
    land_.add_underside(y + taste_.thick, shelf.underside.from, shelf.underside.to);
    return true;
}

void PlatformsShelves::shape(ShelfKind kind, Shelf& shelf) {
    const std::int32_t right = shelf.x + shelf.length;

    switch (kind) {
    case ShelfKind::FLAT:
        break;
    case ShelfKind::STAIRS:
        shape_stairs(shelf);
        break;
    case ShelfKind::SLOPE:
        shape_slope(shelf);
        break;
    case ShelfKind::CLUMP:
        shape_clump(shelf);
        break;
    case ShelfKind::ROOM:
        shape_room(shelf);
        break;
    case ShelfKind::TEETH:
        for (std::int32_t tooth = shelf.x; tooth < right - 6; tooth += 2 * TILE) {
            canvas_.rect(tooth, shelf.y - 13, std::min(tooth + TILE, right), shelf.y + 2);
        }

        shelf.top = {};
        break;
    default:  // ShelfKind::BELT: rollers with gaps too small for a worm to matter
        for (std::int32_t roller = shelf.x + 10; roller < right - 26; roller += 48) {
            canvas_.rect(roller, shelf.y + taste_.thick - 1, roller + 16, shelf.y + taste_.thick + 9);
        }

        canvas_.disc(shelf.x, shelf.y + taste_.thick / 2 + 3, taste_.thick / 2 + 6);
        canvas_.disc(right, shelf.y + taste_.thick / 2 + 3, taste_.thick / 2 + 6);
        shelf.underside = {};
        break;
    }
}

void PlatformsShelves::shape_stairs(Shelf& shelf) {
    const std::int32_t steps = random_.between(2, 4);
    const bool on_left = random_.chance(50);

    for (std::int32_t step = 0; step < steps; ++step) {
        const std::int32_t wide = (steps - step) * 2 * TILE;
        const std::int32_t left = on_left ? shelf.x : shelf.x + shelf.length - wide;
        canvas_.rect(left, shelf.y - (step + 1) * TILE, left + wide, shelf.y + 2);
    }

    if (on_left) {
        shelf.top.from += steps * 2 * TILE;
    } else {
        shelf.top.to -= steps * 2 * TILE;
    }
}

void PlatformsShelves::shape_slope(Shelf& shelf) {
    const std::int32_t side = random_.side();
    const std::int32_t rise = random_.side();
    const std::int32_t run = on_tiles(random_.between(48, 70));
    const std::int32_t y = shelf.y;
    const std::int32_t edge = side < 0 ? shelf.x : shelf.x + shelf.length;
    const std::int32_t inner = edge - side * run;
    const std::int32_t end = y + rise * run;
    canvas_.rect(edge, y - 1, inner, y + taste_.thick + 1, Paint::AIR);
    canvas_.polygon({{inner, y}, {edge, end}, {edge, end + taste_.thick}, {inner, y + taste_.thick - 1}});
    canvas_.rect(edge, end, edge + side * 26, end + taste_.thick);

    if (side < 0) {
        shelf.top.from += run;
    } else {
        shelf.top.to -= run;
    }

    shelf.underside = shelf.top;
}

void PlatformsShelves::shape_clump(Shelf& shelf) {
    const std::int32_t rows = random_.between(1, 3);
    const std::int32_t right = shelf.x + shelf.length;
    const std::int32_t low = shelf.y + taste_.thick;
    std::int32_t inset = 0;

    for (std::int32_t row = 0; row < rows; ++row) {
        inset += TILE * random_.between(0, 2);

        if (shelf.length - 2 * inset < 40) {
            break;
        }

        canvas_.rect(shelf.x + inset, low - 1, right - inset, low + (row + 1) * TILE);
    }

    shelf.underside = {};
}

void PlatformsShelves::shape_room(Shelf& shelf) {
    const std::int32_t wide = std::min(shelf.length, on_tiles(random_.between(100, 170)));
    const std::int32_t left = random_.chance(50) ? shelf.x : shelf.x + shelf.length - wide;
    const bool back_left = random_.chance(50);
    const std::int32_t back = back_left ? left : left + wide - 12;
    const std::int32_t front = back_left ? left + wide - 12 : left;
    const std::int32_t y = shelf.y;
    canvas_.rect(left, y - 66, left + wide, y - 54);
    canvas_.rect(back, y - 66, back + 12, y + 2);
    canvas_.rect(front, y - 66, front + 12, y - 66 + random_.pick({12, 24}));
    canvas_.rect(front, y - 10, front + 12, y + 2);

    if (left == shelf.x) {
        shelf.top.from += wide;
    } else {
        shelf.top.to = left;
    }
}

void PlatformsShelves::grow_from_walls() {
    for (const std::int32_t side : {1, -1}) {
        const std::int32_t wall = side > 0 ? land_.side() : MAP_WIDTH - land_.side();
        std::int32_t y = random_.between(land_.roof() + 50, 170);

        while (y < land_.floor() - 110) {
            const WallPiece piece = pick_weighted<WallPiece>(
                random_, {{WallPiece::SHELF, 4}, {WallPiece::BLOCK, 3}, {WallPiece::BOX, 3}, {WallPiece::NONE, 2}});
            Stretch lengths;
            Stretch heights;

            if (piece == WallPiece::SHELF) {
                lengths = {50, 130};
                heights = {14, 14};
            } else if (piece == WallPiece::BLOCK) {
                lengths = {32, 90};
                heights = {40, 100};
            } else if (piece == WallPiece::BOX) {
                lengths = {70, 130};
                heights = {62, 84};
            }

            std::int32_t length = random_.between(lengths.from, lengths.to);
            std::int32_t tall = random_.between(heights.from, heights.to);

            if (piece == WallPiece::BLOCK) {
                length = on_tiles(length);
                tall = on_tiles(tall);
            }

            if (piece == WallPiece::NONE || y + tall >= land_.floor() - 60 ||
                !canvas_.is_free(wall, y - 48, wall + side * (length + WALK), y + tall + 48) ||
                !canvas_.is_filled(wall - side * 2, y, wall - side * 8, y + tall)) {
                y += 30;
                continue;
            }

            const std::int32_t tip = wall + side * length;
            draw_wall_piece(piece, side, wall, {y, std::min(wall, tip), std::max(wall, tip)}, tall);
            land_.add_top(y, std::min(wall, tip - side * 10), std::max(wall, tip - side * 10));
            y += tall + random_.between(80, 190);
        }
    }
}

void PlatformsShelves::draw_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, const Surface& at,
                                       std::int32_t tall) {
    const auto [y, left, right] = at;
    const std::int32_t foot = wall - side * 4;
    const std::int32_t tip = side > 0 ? right : left;
    const std::int32_t bottom = y + tall;

    if (piece == WallPiece::SHELF) {
        canvas_.rect(foot, y, tip, bottom);
        const std::int32_t lip_top = y - random_.pick({0, 12, 20});
        const std::int32_t lip_bottom = y + random_.pick({14, 14, 34});
        canvas_.rect(tip, lip_top, tip - side * 9, lip_bottom);
    } else if (piece == WallPiece::BLOCK) {
        canvas_.rect(foot, y, tip, bottom);

        if (random_.chance(50) && right - left > 40) {
            canvas_.rect(tip, y, tip - side * TILE, y + TILE, Paint::AIR);
        }

        land_.add_underside(bottom, left, right);
    } else {  // a room open to the middle of the map
        canvas_.rect(foot, y, tip, y + 14);
        canvas_.rect(foot, bottom - 14, tip, bottom);
        canvas_.rect(tip, bottom - random_.pick({14, 26}), tip - side * 10, bottom);
    }
}

void PlatformsShelves::hold_up() {
    std::int32_t wanted = random_.pick({1, 2, 3, 4});
    std::vector<Surface> shelves = land_.undersides();
    std::erase_if(shelves, [](const Surface& shelf) { return shelf.right - shelf.left <= 60 || shelf.y <= 90; });
    random_.shuffle(shelves);

    for (const Surface& shelf : shelves) {
        if (wanted == 0) {
            break;
        }

        const std::int32_t x = random_.between(shelf.left + 20, shelf.right - 20);
        const std::int32_t half = random_.pick({8, 12, 16}) / 2;
        const std::int32_t from = shelf.y + 2;
        const std::int32_t fall = canvas_.land_below(x - half, x + half, from).value_or(MAP_HEIGHT) - from;
        const std::int32_t foot = shelf.y + fall + 4;

        if (fall <= 60 || fall >= 330 || !canvas_.is_free(x - 40, shelf.y + 3, x + 40, shelf.y + fall - 30) ||
            !canvas_.is_filled(x - 8, foot, x + 8, foot + 5)) {
            continue;
        }

        canvas_.rect(x - half, shelf.y - 2, x + half, foot);
        --wanted;

        if (fall > 130 && random_.chance(60)) {
            const std::int32_t side = random_.side();
            const std::int32_t y = shelf.y + random_.between(50, fall - 60);

            if (canvas_.is_free(x + side * (half + 1), y - 36, x + side * 90, y + 48)) {
                canvas_.rect(x, y, x + side * 50, y + 9);
                canvas_.rect(x + side * 42, y - 12, x + side * 50, y + 2);
            }
        }
    }
}

}  // namespace wh::shopper_map_generator
