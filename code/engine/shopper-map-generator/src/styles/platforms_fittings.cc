// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the fittings. The numbers are the pieces' own shapes and the spread of
// their sizes, in pixels.
#include <styles/platforms_fittings.hh>

#include <drawing/canvas.hh>
#include <drawing/weighted.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

void PlatformsFittings::furnish() {
    for (const Surface& top : land_.tops()) {
        std::int32_t x = top.left + random_.between(6, 40);

        while (x < top.right - 18) {
            const std::int32_t wide = stand(pick_weighted(random_, taste_.tops), x, top.y, top.right);
            x += wide != 0 ? wide + random_.between(30, 100) : 16;
        }
    }

    for (const Surface& underside : land_.undersides()) {
        std::int32_t x = underside.left + random_.between(14, 60);

        while (x < underside.right - 24) {
            const std::int32_t wide = hang(pick_weighted(random_, taste_.unders), x, underside.y, underside.right);
            x += wide != 0 ? wide + random_.between(50, 160) : 26;
        }
    }
}

std::int32_t PlatformsFittings::stand(TopPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit) {
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return x + wide <= limit - 2 && canvas_.is_free(x - 12, y - tall - 38, x + wide + 12, y - 1) &&
               canvas_.is_filled(x, y + 1, x + wide, y + 8);
    };

    switch (piece) {
    case TopPiece::PIPE: {
        constexpr std::int32_t WIDE = 40;
        const std::int32_t tall = on_tiles(random_.between(30, 66));

        if (!has_room(WIDE, tall)) {
            return 0;
        }

        canvas_.rect(x + 5, y - tall, x + WIDE - 5, y + 2);
        canvas_.rect(x, y - tall, x + WIDE, y - tall + 14);
        return WIDE;
    }
    case TopPiece::BLOCK: {
        const std::int32_t wide = random_.pick({16, 32, 32, 48});
        const std::int32_t tall = random_.pick({16, 16, 32});

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);
        return wide;
    }
    case TopPiece::BUSH: {
        const std::int32_t wide = on_tiles(random_.between(48, 96));

        if (!has_room(wide, 36)) {
            return 0;
        }

        canvas_.rect(x, y - 12, x + wide, y + 2);
        canvas_.rect(x + 8, y - 24, x + wide - 8, y);
        canvas_.rect(x + 22, y - 33, x + wide - 22, y);
        return wide;
    }
    case TopPiece::POST: {
        constexpr std::int32_t WIDE = 28;
        const std::int32_t tall = random_.between(40, 72);

        if (!has_room(WIDE, tall)) {
            return 0;
        }

        canvas_.rect(x + 9, y - tall, x + 19, y + 2);
        canvas_.rect(x, y - tall, x + WIDE, y - tall + 10);
        return WIDE;
    }
    case TopPiece::STACK: {  // crates, two or three wide and stepped
        const std::int32_t crates = random_.between(2, 3);
        const std::int32_t size = random_.pick({20, 24});

        if (!has_room(crates * size, crates * size)) {
            return 0;
        }

        const bool up = random_.chance(50);

        for (std::int32_t crate = 0; crate < crates; ++crate) {
            const std::int32_t tall = (up ? crate + 1 : crates - crate) * size;
            canvas_.rect(x + crate * size, y - tall, x + (crate + 1) * size, y + 2);
        }

        return crates * size;
    }
    case TopPiece::HUT: {  // a small room with one door
        const std::int32_t wide = random_.between(64, 100);
        const std::int32_t tall = random_.between(46, 58);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);
        const bool left = random_.chance(50);
        const std::int32_t room = left ? x - 1 : x + 12;
        canvas_.rect(room, y - tall + 12, room + wide - 11, y, Paint::AIR);
        const std::int32_t front = left ? x : x + wide - 10;
        canvas_.rect(front, y - tall, front + 10, y - tall + random_.pick({12, 24}));
        return wide;
    }
    default:  // TopPiece::TABLE
        break;
    }

    // A table: shelter underneath.
    const std::int32_t wide = random_.between(56, 92);
    const std::int32_t tall = random_.between(36, 46);

    if (!has_room(wide, tall)) {
        return 0;
    }

    canvas_.rect(x, y - tall, x + wide, y - tall + 9);
    canvas_.rect(x + wide / 2 - 5, y - tall, x + wide / 2 + 5, y + 2);
    return wide;
}

std::int32_t PlatformsFittings::hang(UnderPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit) {
    const auto has_room = [&](std::int32_t wide, std::int32_t drop) {
        return x + wide <= limit - 2 && canvas_.is_free(x - 20, y + 1, x + wide + 20, y + drop + 50) &&
               canvas_.is_filled(x, y - 7, x + wide, y - 3);
    };

    switch (piece) {
    case UnderPiece::NONE:
        break;
    case UnderPiece::LAMP: {
        constexpr std::int32_t WIDE = 24;
        const std::int32_t drop = random_.between(30, 74);

        if (!has_room(WIDE, drop + 20)) {
            return 0;
        }

        canvas_.rect(x + 10, y - 3, x + 14, y + drop);
        canvas_.rect(x, y + drop - 2, x + WIDE, y + drop + 18);
        return WIDE;
    }
    case UnderPiece::BAR: {
        const std::int32_t wide = random_.between(50, 100);
        const std::int32_t drop = random_.between(28, 52);

        if (!has_room(wide, drop + 9)) {
            return 0;
        }

        canvas_.rect(x + wide / 2 - 5, y - 3, x + wide / 2 + 5, y + drop);
        canvas_.rect(x, y + drop, x + wide, y + drop + 9);
        canvas_.rect(x, y + drop - 10, x + 7, y + drop + 2);

        if (random_.chance(50)) {
            canvas_.rect(x + wide - 7, y + drop - 10, x + wide, y + drop + 2);
        }

        return wide;
    }
    case UnderPiece::SPIKES: {
        constexpr std::int32_t WIDE = 24;
        const std::int32_t spikes = random_.between(2, 4);

        if (!has_room(spikes * WIDE, 28)) {
            return 0;
        }

        for (std::int32_t left = x; left < x + spikes * WIDE; left += WIDE) {
            canvas_.polygon({{left, y - 3}, {left + 16, y - 3}, {left + 8, y + random_.between(16, 28)}});
        }

        return spikes * WIDE;
    }
    default: {  // UnderPiece::LUMP
        const std::int32_t wide = random_.pick({32, 48, 64});
        const std::int32_t drop = random_.pick({16, 32});

        if (!has_room(wide, drop)) {
            return 0;
        }

        canvas_.rect(x, y - 3, x + wide, y + TILE);

        if (drop > TILE) {
            canvas_.rect(x + TILE / 2, y, x + wide - TILE / 2, y + drop);
        }

        return wide;
    }
    }

    return 0;
}

void PlatformsFittings::add_tile_rows() {
    constexpr std::int32_t TRIES = 40;
    std::int32_t wanted = taste_.tile_rows;

    for (std::int32_t attempt = 0; attempt < TRIES && wanted > 0; ++attempt) {
        const std::int32_t tiles = random_.between(2, 5);
        const std::int32_t step = random_.pick({2 * TILE, 3 * TILE});
        const std::int32_t size = random_.pick({TILE, TILE, 24});
        const std::int32_t wide = (tiles - 1) * step + size;
        const std::int32_t x = on_tiles(random_.between(land_.side() + 60, MAP_WIDTH - land_.side() - 60 - wide));
        const std::int32_t y = on_tiles(random_.between(90, 420));

        if (!canvas_.is_free(x - 52, y - 50, x + wide + 52, y + size + 50)) {
            continue;
        }

        --wanted;

        if (random_.chance(40)) {  // all in one piece
            canvas_.rect(x, y, x + wide, y + size);
            continue;
        }

        for (std::int32_t left = x; left < x + wide; left += step) {
            canvas_.rect(left, y, left + size, y + size);
        }
    }
}

}  // namespace wh::shopper_map_generator
