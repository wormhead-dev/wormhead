// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the big pieces. The numbers are the pieces' own shapes and the spread
// of their sizes, in pixels.
#include <styles/platforms_big_pieces.hh>

#include <drawing/canvas.hh>
#include <drawing/weighted.hh>
#include <measures/land_regions.hh>
#include <styles/platforms_crook.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

void PlatformsBigPieces::add_all() {
    constexpr std::int32_t TRIES = 60;
    std::int32_t wanted = random_.pick({4, 5, 5, 6});
    std::map<BigPiece, std::int32_t> added;

    for (std::int32_t attempt = 0; attempt < TRIES && wanted > 0; ++attempt) {
        const BigPiece piece = pick_weighted(random_, taste_.big_pieces);
        std::int32_t most = 2;

        if (piece == BigPiece::HULL) {
            most = 4;
        } else if (piece == BigPiece::CROOK) {
            most = 3;
        }

        if (added[piece] < most && add(piece)) {
            ++added[piece];
            --wanted;
        }
    }
}

bool PlatformsBigPieces::add(BigPiece piece) {
    switch (piece) {
    case BigPiece::CROOK:
        return PlatformsCrook(random_, land_).add();
    case BigPiece::SLAB:
        return add_slab();
    case BigPiece::PYRAMID:
        return add_pyramid();
    case BigPiece::HULL:
        return add_hull();
    case BigPiece::HILL:
        return add_hill();
    case BigPiece::TOWER:
        return add_tower();
    case BigPiece::TREE:
        return add_tree();
    case BigPiece::RAMP:
        return add_ramp();
    case BigPiece::MACHINE:
        return add_machine();
    default:  // BigPiece::KEEP
        break;
    }

    return add_keep();
}

bool PlatformsBigPieces::add_slab() {
    std::vector<BoxSize> parts(random_.pick({std::size_t{2}, std::size_t{3}, std::size_t{3}}));
    std::int32_t wide = 0;
    std::int32_t tall = 0;

    for (BoxSize& part : parts) {
        part.width = on_tiles(random_.between(64, 130));
        part.height = on_tiles(random_.between(60, 150));
        wide += part.width;
        tall = std::max(tall, part.height);
    }

    const bool grounded = random_.chance(60);
    const std::int32_t x = on_tiles(random_.between(land_.side() + 40, MAP_WIDTH - land_.side() - 40 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> base =
        grounded ? land_.ground_at(x, right) : std::optional(on_tiles(random_.between(230, 460)));

    if (!base || !canvas_.is_free(x - 56, *base - tall - 60, right + 56, grounded ? *base - 5 * TILE : *base + 60)) {
        return false;
    }

    std::int32_t left = x;

    for (const BoxSize& part : parts) {
        canvas_.rect(left, *base - part.height, left + part.width, grounded ? MAP_HEIGHT : *base);
        land_.add_top(*base - part.height, left, left + part.width);
        left += part.width;
    }

    if (!grounded) {
        land_.add_underside(*base, x, right);
    }

    for (const bool on_left : {true, false}) {  // a room in the foot of each side
        const std::int32_t height = on_left ? parts.front().height : parts.back().height;

        if (height < 76 || !random_.chance(75)) {
            continue;
        }

        const std::int32_t deep = random_.between(44, 84);
        const std::int32_t up = random_.between(34, 46);
        const std::int32_t floor = *base - random_.pick({12, 24});
        const std::int32_t room = on_left ? x - 1 : right - deep;
        canvas_.rect(room, floor - up, room + deep + 1, floor, Paint::AIR);

        if (random_.chance(50)) {
            const std::int32_t lip = on_left ? x : right - 9;
            canvas_.rect(lip, floor - 9, lip + 9, floor);
        }
    }

    return true;
}

bool PlatformsBigPieces::add_ramp() {
    const std::int32_t run = random_.between(120, 200);
    const std::int32_t left_flat = on_tiles(random_.between(64, 170));
    const std::int32_t right_flat = on_tiles(random_.between(64, 170));
    const std::int32_t wide = run + left_flat + right_flat;
    const std::int32_t x = on_tiles(random_.between(land_.side() + 50, MAP_WIDTH - land_.side() - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(130, land_.floor() - run - 100));

    if (!canvas_.is_free(x - 50, y - 60, x + wide + 50, y + run + taste_.thick + 56)) {
        return false;
    }

    const bool down = random_.chance(50);
    const std::int32_t left_y = down ? y : y + run;
    const std::int32_t right_y = down ? y + run : y;
    const std::int32_t from = x + left_flat;
    const std::int32_t to = from + run;
    const std::int32_t lean = taste_.thick / 2 + 2;
    canvas_.rect(x, left_y, from, left_y + taste_.thick);
    canvas_.rect(to, right_y, x + wide, right_y + taste_.thick);
    canvas_.polygon({{from - 2, left_y},
                     {to + 2, right_y},
                     {to + 2, right_y + taste_.thick + lean},
                     {from - 2, left_y + taste_.thick + lean}});
    land_.add_top(left_y, x, from);
    land_.add_top(right_y, to, x + wide);
    land_.add_underside(left_y + taste_.thick, x, from - lean);
    land_.add_underside(right_y + taste_.thick, to + lean, x + wide);
    return true;
}

bool PlatformsBigPieces::add_pyramid() {
    const std::int32_t steps = random_.between(3, 5);
    const std::int32_t tread = TILE * random_.pick({1, 2, 2});
    const std::int32_t rise = TILE * random_.pick({1, 2});
    const std::int32_t cap = on_tiles(random_.between(48, 110));
    const bool half = random_.chance(50);  // stairs on one side only
    const std::int32_t wide = cap + steps * tread * (half ? 1 : 2);
    const std::int32_t tall = (steps + 1) * rise;
    const std::int32_t x = on_tiles(random_.between(60, MAP_WIDTH - 60 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = land_.ground_at(x, right);

    if (!ground || !canvas_.is_free(x - 40, *ground - tall - WALK, right + 40, *ground - std::min(tall, 6 * TILE))) {
        return false;
    }

    const std::int32_t y = *ground;
    const bool stairs_left = random_.chance(50);
    const std::int32_t left_tread = !half || stairs_left ? tread : 0;
    const std::int32_t right_tread = !half || !stairs_left ? tread : 0;

    for (std::int32_t step = 0; step <= steps; ++step) {
        canvas_.rect(x + step * left_tread, y - (step + 1) * rise, right - step * right_tread,
                     step == 0 ? MAP_HEIGHT : y - step * rise + 1);
    }

    land_.add_top(y - tall, x + steps * left_tread, right - steps * right_tread);

    if (tall > 70) {  // a way in from the straight side
        const std::int32_t deep = random_.between(40, 64);

        if (half) {
            const std::int32_t room = stairs_left ? right - deep : x;
            canvas_.rect(room, y - 50, room + deep, y - 10, Paint::AIR);
        }
    }

    return true;
}

bool PlatformsBigPieces::add_hill() {
    const std::int32_t wide = on_tiles(random_.between(170, 320));
    const std::int32_t tall = on_tiles(random_.between(70, 150));
    const std::int32_t x = on_tiles(random_.between(30, MAP_WIDTH - 30 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = land_.ground_at(x, right);

    if (!ground || !canvas_.is_free(x - 50, *ground - tall - WALK, right + 50, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    canvas_.rect(x, y - tall, right, MAP_HEIGHT);
    land_.add_top(y - tall, x, right);

    if (random_.chance(60)) {  // a lower step beside it
        const bool left = random_.chance(50);
        const std::int32_t step = on_tiles(random_.between(50, 110));
        const std::int32_t step_left = left ? x - step : right;
        canvas_.rect(step_left, y - tall / 2, step_left + step, MAP_HEIGHT);
    }

    if (tall >= 96) {
        const std::int32_t deep = random_.between(50, 90);
        const std::int32_t high = random_.between(34, 44);
        const bool left = random_.chance(50);
        const std::int32_t top = y - tall + 26;
        const std::int32_t room = left ? x - 1 : right - deep;
        canvas_.rect(room, top, room + deep + 1, top + high, Paint::AIR);

        if (random_.chance(50)) {
            const std::int32_t lip = left ? x : right - 8;
            canvas_.rect(lip, top + high - 9, lip + 8, top + high);
        }
    }

    return true;
}

bool PlatformsBigPieces::add_tower() {
    const std::int32_t wide = on_tiles(random_.between(32, 80));
    const std::int32_t tall = on_tiles(random_.between(270, 430));
    const std::int32_t x = on_tiles(random_.between(230, MAP_WIDTH - 230 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = land_.ground_at(x - 10, right + 10);

    if (!ground || !canvas_.is_free(x - 130, *ground - tall - 60, right + 130, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    const std::int32_t top = y - tall;
    canvas_.rect(x, top, right, MAP_HEIGHT);

    if (wide >= 64 && random_.chance(50)) {  // a shaft down the middle, open at both ends
        const std::int32_t middle = x + wide / 2;
        canvas_.rect(middle - 9, top - 1, middle + 9, y - 2 * TILE, Paint::AIR);
        canvas_.rect(middle - 9, y - 2 * TILE - 40, right + 1, y - 2 * TILE, Paint::AIR);
    }

    std::int32_t side = random_.side();
    std::int32_t shelf = top + random_.pick({0, TILE});

    while (shelf < y - 100) {
        const std::int32_t sides = random_.chance(35) ? 2 : 1;

        for (std::int32_t count = 0; count < sides; ++count) {
            const std::int32_t length = on_tiles(random_.between(56, 120));
            const std::int32_t left = side < 0 ? x - length : right;
            canvas_.rect(left, shelf, left + length, shelf + taste_.thick);
            land_.add_top(shelf, left, left + length);
            land_.add_underside(shelf + taste_.thick, left, left + length);

            if (random_.chance(60)) {
                const std::int32_t tip = side < 0 ? left : left + length - 8;
                canvas_.rect(tip, shelf - random_.between(10, 18), tip + 8, shelf + 2);
            }

            side = -side;
        }

        // The next shelf starts on the other side than this one did.
        side = sides == 2 ? -side : side;
        shelf += on_tiles(random_.between(74, 112));
    }

    return true;
}

bool PlatformsBigPieces::add_tree() {
    const std::int32_t wide = on_tiles(random_.between(110, 170));
    const std::int32_t layers = random_.between(3, 4);
    const std::int32_t trunk = on_tiles(random_.between(90, 190));
    const std::int32_t x = on_tiles(random_.between(50, MAP_WIDTH - 50 - wide));
    const std::int32_t right = x + wide;
    const std::int32_t tall = trunk + layers * TILE;
    const std::optional<std::int32_t> ground = land_.ground_at(x, right);

    if (!ground || !canvas_.is_free(x - WALK, *ground - tall - WALK, right + WALK, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    const std::int32_t middle = x + wide / 2;
    canvas_.rect(middle - 8, y - trunk - 2, middle + 8, MAP_HEIGHT);

    for (std::int32_t layer = 0; layer < layers; ++layer) {
        const std::int32_t inset = layer * TILE * (layer > 1 ? 2 : 1);
        canvas_.rect(x + inset, y - trunk - (layer + 1) * TILE, right - inset, y - trunk - layer * TILE + 1);
    }

    if (trunk > 120) {
        const std::int32_t side = random_.side();
        const std::int32_t branch = y - trunk / 2;
        canvas_.rect(middle, branch, middle + side * 58, branch + 10);
        canvas_.rect(middle + side * 36, branch - 12, middle + side * 58, branch + 2);
    }

    return true;
}

bool PlatformsBigPieces::add_hull() {
    const std::int32_t wide = on_tiles(random_.between(210, 350));
    const std::int32_t rows = random_.between(3, 5);
    const std::int32_t x = on_tiles(random_.between(land_.side() + 50, MAP_WIDTH - land_.side() - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(170, land_.floor() - 190));
    const std::int32_t mast = on_tiles(random_.between(70, 110));
    const std::int32_t right = x + wide;

    if (!canvas_.is_free(x - 56, y - mast - 46, right + 56, y + rows * TILE + 52)) {
        return false;
    }

    // The bow is the side that rises. The hull narrows in steps below it.
    const std::int32_t bow = random_.side();
    std::int32_t inset = 0;

    for (std::int32_t row = 0; row < rows; ++row) {
        if (row > 0) {
            inset += 8 * random_.between(1, 1 + 2 * row);
        }

        canvas_.rect(x + inset, y + row * TILE, right - std::min(inset, 40 + 8 * row), y + (row + 1) * TILE + 1);
    }

    const std::int32_t front = bow < 0 ? x : right;
    canvas_.rect(front, y - TILE, front - bow * 56, y + 2);
    canvas_.rect(front + bow * 22, y - TILE, front - bow * 20, y - TILE + 9);

    // The cabin at the stern opens towards the bow.
    const std::int32_t stern = bow < 0 ? right : x;
    const std::int32_t cabin = random_.between(64, 92);
    const std::int32_t cabin_left = bow < 0 ? stern - cabin : stern;
    const std::int32_t room = bow < 0 ? cabin_left - 1 : cabin_left + 12;
    canvas_.rect(cabin_left, y - 54, cabin_left + cabin, y + 2);
    canvas_.rect(room, y - 44, room + cabin - 11, y, Paint::AIR);
    const std::int32_t eaves = bow < 0 ? cabin_left - 14 : cabin_left;
    canvas_.rect(eaves, y - 60, eaves + cabin + 14, y - 50);

    const std::int32_t mast_x = x + wide / 2 + random_.between(-16, 16);
    canvas_.rect(mast_x - 5, y - mast, mast_x + 5, y + 2);
    canvas_.rect(mast_x - 26, y - mast, mast_x + 26, y - mast + 9);

    // The propeller.
    canvas_.rect(stern + bow * 4, y + 6, stern - bow * 26, y + 12);
    canvas_.rect(stern - bow * 20, y - 8, stern - bow * 26, y + 26);
    land_.add_top(y, bow < 0 ? x + 60 : x + cabin, bow < 0 ? right - cabin : right - 60);
    land_.add_underside(y + rows * TILE, x + inset, right - inset);
    return true;
}

bool PlatformsBigPieces::add_keep() {
    const std::int32_t wide = on_tiles(random_.between(130, 230));
    const std::int32_t tall = on_tiles(random_.between(110, 170));
    const std::int32_t x = on_tiles(random_.between(land_.side() + 50, MAP_WIDTH - land_.side() - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(130, 400));
    const std::int32_t right = x + wide;
    const std::int32_t bottom = y + tall;

    if (!canvas_.is_free(x - 56, y - 64, right + 56, bottom + 60)) {
        return false;
    }

    canvas_.rect(x, y, right, bottom);

    for (std::int32_t tooth = x; tooth < right - 8; tooth += 2 * TILE) {
        canvas_.rect(tooth, y - 14, std::min(tooth + TILE, right), y + 2);
    }

    const bool left = random_.chance(50);
    const std::int32_t high = random_.between(44, 56);
    const std::int32_t floor = bottom - random_.pick({18, 24});
    const std::int32_t room = left ? x - 1 : x + 20;
    canvas_.rect(room, floor - high, room + wide - 19, floor, Paint::AIR);
    const std::int32_t lip = left ? x : right - 10;
    canvas_.rect(lip, floor - random_.pick({10, 10, high - 34}), lip + 10, floor + 1);

    if (wide > 150) {  // a post with a ledge inside
        const std::int32_t middle = x + wide / 2;
        canvas_.rect(middle - 22, floor - high + 12, middle + 22, floor - high + 20);
        canvas_.rect(middle - 4, floor - high - 1, middle + 4, floor - high + 14);
    }

    if (tall >= 140) {
        const std::int32_t loft = left ? right - 44 : x - 1;
        canvas_.rect(loft, y + 24, loft + 45, y + 56, Paint::AIR);
    }

    if (random_.chance(50)) {
        for (std::int32_t spike = x + 6; spike < right - 14; spike += 26) {
            canvas_.polygon(
                {{spike, bottom - 1}, {spike + 14, bottom - 1}, {spike + 7, bottom + random_.between(14, 26)}});
        }
    } else {
        land_.add_underside(bottom, x, right);
    }

    return true;
}

bool PlatformsBigPieces::add_machine() {
    const std::int32_t wide = on_tiles(random_.between(96, 180));
    const std::int32_t tall = on_tiles(random_.between(70, 130));
    const std::int32_t x = on_tiles(random_.between(land_.side() + 60, MAP_WIDTH - land_.side() - 60 - wide));
    const std::int32_t y = on_tiles(random_.between(110, 430));
    const std::int32_t arm = on_tiles(random_.between(70, 130));
    const std::int32_t side = random_.side();
    const std::int32_t right = x + wide;
    const std::int32_t bottom = y + tall;

    if (!canvas_.is_free(x - (side < 0 ? arm : 0) - WALK, y - 60, right + (side < 0 ? 0 : arm) + WALK, bottom + 56)) {
        return false;
    }

    canvas_.rect(x, y, right, bottom);
    const std::int32_t edge = side < 0 ? x : right;
    const std::int32_t tip = edge + side * arm;
    canvas_.rect(edge - side * 4, y + 14, tip, y + 26);
    canvas_.rect(tip, y + 14, tip - side * 12, y + random_.between(44, 60));
    const std::int32_t back = side < 0 ? right : x;
    canvas_.rect(back - side, bottom - 46, back + side * 44, bottom - 12, Paint::AIR);
    land_.add_top(y, x, right);

    // It hangs from the roof when that is near and nothing is in the way,
    // else it may stand on a leg.
    const std::int32_t middle = x + wide / 2;
    const std::optional<std::int32_t> below = canvas_.land_below(middle - 6, middle + 6, bottom + 1);

    if (y < 260 && canvas_.is_free(middle - 6, land_.roof() + 1, middle + 6, y - 1) &&
        canvas_.is_filled(middle - 6, 1, middle + 6, land_.roof() - 1)) {
        canvas_.rect(middle - 5, 0, middle + 5, y + 2);
    } else if (below && *below - bottom > 60 && random_.chance(60)) {
        canvas_.rect(middle - 7, bottom - 2, middle + 7, *below + 2);
    }

    if (random_.chance(40)) {
        canvas_.polygon({{x, bottom + 1}, {x, bottom - 26}, {x + 26, bottom + 1}}, Paint::AIR);
    }

    return true;
}

}  // namespace wh::shopper_map_generator
