// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the fittings. The numbers are the pieces' own shapes and the spread of
// their sizes, in pixels.
#include <styles/rooms_fittings.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <styles/rooms_grid.hh>
#include <styles/rooms_taste.hh>
#include <styles/rooms_walls.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

namespace {

// How large a piece may be. It has a width, then a height.
struct SizeRange {
    Stretch wide;
    Stretch tall;
};

SizeRange size_of(FloorPiece piece) {
    switch (piece) {
    case FloorPiece::BLOCK:
        return {{16, 40}, {12, 30}};
    case FloorPiece::STEP:
        return {{48, 76}, {32, 32}};
    case FloorPiece::TABLE:
        return {{60, 104}, {38, 50}};
    case FloorPiece::POST:
        return {{10, 10}, {28, 50}};
    case FloorPiece::RAMP:
        return {{50, 90}, {24, 40}};
    case FloorPiece::CABIN:
        return {{70, 100}, {44, 54}};
    default:  // FloorPiece::NONE
        return {{30, 30}, {0, 0}};
    }
}

constexpr std::int32_t TOOTH = 24;

SizeRange size_of(CeilingPiece piece) {
    switch (piece) {
    case CeilingPiece::HANGER:
        return {{50, 110}, {24, 34}};
    case CeilingPiece::HOOK:
        return {{34, 54}, {40, 70}};
    case CeilingPiece::TEETH:  // the width is in teeth
        return {{3, 5}, {16, 30}};
    case CeilingPiece::BLOCK:
        return {{40, 90}, {20, 40}};
    default:  // CeilingPiece::NONE
        return {{40, 40}, {0, 0}};
    }
}

}  // namespace

void RoomsFittings::furnish() {
    cut_floor_holes();
    const std::int32_t frame = taste_.thick;
    const std::int32_t lip = taste_.look == WallLook::ROUGH ? 3 : 0;
    const std::int32_t first = grid_.x_of(0);
    const std::int32_t last = grid_.x_of(RoomsGrid::COLUMNS);
    furnish_floor(grid_.y_of(RoomsGrid::ROWS) - frame / 2, first + frame, last - frame);
    furnish_ceiling(grid_.y_of(0) + frame / 2, first + frame, last - frame);

    for (const Bar& bar : walls_.bars()) {
        if (!bar.upright) {
            furnish_floor(bar.at - bar.thick / 2, bar.from + bar.thick, bar.to - bar.thick);
            furnish_ceiling(bar.at + bar.thick / 2 + lip, bar.from + bar.thick, bar.to - bar.thick);
        }
    }

    furnish_wall(frame, 1, frame + 30, MAP_HEIGHT - frame - 40);
    furnish_wall(MAP_WIDTH - frame, -1, frame + 30, MAP_HEIGHT - frame - 40);

    for (const Bar& bar : walls_.bars()) {
        if (bar.upright) {
            furnish_wall(bar.at + bar.thick / 2 + lip, 1, bar.from + 30, bar.to - 20);
            furnish_wall(bar.at - bar.thick / 2 - lip, -1, bar.from + 30, bar.to - 20);
        }
    }
}

void RoomsFittings::cut_floor_holes() {
    enum class Mark : std::uint8_t {
        POSTS,
        RAMPS,
        NOTHING
    };
    constexpr std::int32_t TRIES_PER_HOLE = 4;
    constexpr std::int32_t MOST = 3;
    const std::int32_t top = MAP_HEIGHT - taste_.thick;
    const std::int32_t tries = random_.pick({1, 1, 2, 3}) * TRIES_PER_HOLE;
    std::int32_t cut = 0;

    for (std::int32_t attempt = 0; attempt < tries && cut < MOST; ++attempt) {
        const std::int32_t size = floor_hole_width(random_);
        const std::int32_t left = random_.between(60, MAP_WIDTH - 60 - size);
        const std::int32_t right = left + size;

        if (!canvas_.is_free(left - 50, top - 90, right + 50, top - 1) ||
            !canvas_.is_filled(left - 30, top + 1, right + 30, MAP_HEIGHT)) {
            continue;
        }

        canvas_.rect(left, top, right, MAP_HEIGHT, Paint::AIR);
        ++cut;

        switch (random_.pick({Mark::POSTS, Mark::RAMPS, Mark::NOTHING})) {
        case Mark::POSTS:
            canvas_.rect(left - 7, top - 30, left, top + 2);
            canvas_.rect(right, top - 30, right + 7, top + 2);
            break;
        case Mark::RAMPS:
            canvas_.polygon({{left - 60, top + 1}, {left - 1, top - 26}, {left - 1, top + 1}});
            canvas_.polygon({{right + 60, top + 1}, {right, top - 26}, {right, top + 1}});
            break;
        default:  // Mark::NOTHING
            break;
        }
    }
}

void RoomsFittings::furnish_floor(std::int32_t y, std::int32_t from, std::int32_t to) {
    std::int32_t x = from + random_.between(8, 50);

    while (x < to - 30) {
        const FloorPiece piece = pick_weighted(random_, taste_.floor_pieces);
        const SizeRange size = size_of(piece);
        const std::int32_t wide = random_.between(size.wide.from, size.wide.to);
        const std::int32_t tall = random_.between(size.tall.from, size.tall.to);

        if (piece != FloorPiece::NONE && x + wide < to &&
            canvas_.is_free(x - 24, y - tall - 40, x + wide + 24, y - 1) &&
            canvas_.is_filled(x, y + 1, x + wide, y + 6)) {
            draw_floor_piece(piece, {x, y - tall, x + wide, y});
        }

        x += wide + gap(44, 120);
    }
}

void RoomsFittings::draw_floor_piece(FloorPiece piece, const Box& box) {
    const auto [x, top, right, y] = box;
    const std::int32_t middle = (right - x) / 2 + x;

    switch (piece) {
    case FloorPiece::STEP:
        draw_step(box);
        break;
    case FloorPiece::TABLE:  // shelter for a worm underneath
        canvas_.rect(x, top, right, top + 8);
        canvas_.rect(middle - 4, top, middle + 4, y + 2);

        if (random_.chance(50)) {
            canvas_.rect(x, top, x + 7, top + 16);
        }

        break;
    case FloorPiece::RAMP:
        canvas_.polygon({{x, y + 1}, {random_.chance(50) ? x : right, top}, {right, y + 1}});
        break;
    case FloorPiece::CABIN:
        draw_cabin(box);
        break;
    default:  // a block or a post
        canvas_.rect(x, top, right, y + 2);
        break;
    }
}

void RoomsFittings::draw_step(const Box& box) {
    canvas_.rect(box.left, box.bottom - 14, box.right, box.bottom + 2);
    const std::int32_t middle = (box.right - box.left) / 2 + box.left;
    const bool left = random_.chance(50);
    canvas_.rect(left ? box.left : middle, box.bottom - 30, left ? middle : box.right, box.bottom);
}

void RoomsFittings::draw_cabin(const Box& box) {
    canvas_.rect(box.left, box.top, box.right, box.bottom + 2);
    const std::int32_t room = random_.chance(50) ? box.left - 1 : box.left + 9;
    canvas_.rect(room, box.top + 10, room + box.right - box.left - 8, box.bottom, Paint::AIR);
}

void RoomsFittings::furnish_ceiling(std::int32_t y, std::int32_t from, std::int32_t to) {
    std::int32_t x = from + random_.between(20, 90);

    while (x < to - 50) {
        const CeilingPiece piece = pick_weighted(random_, taste_.ceiling_pieces);
        const SizeRange size = size_of(piece);
        const std::int32_t wide =
            random_.between(size.wide.from, size.wide.to) * (piece == CeilingPiece::TEETH ? TOOTH : 1);
        const std::int32_t drop = random_.between(size.tall.from, size.tall.to);

        if (piece != CeilingPiece::NONE && x + wide < to &&
            canvas_.is_free(x - 30, y + 1, x + wide + 30, y + drop + 56) &&
            canvas_.is_filled(x, y - 8, x + wide, y - 4)) {
            draw_ceiling_piece(piece, {x, y, x + wide, y + drop});
        }

        x += wide + gap(60, 170);
    }
}

void RoomsFittings::draw_ceiling_piece(CeilingPiece piece, const Box& box) {
    const auto [x, y, right, low] = box;

    switch (piece) {
    case CeilingPiece::HANGER:
        draw_hanger(box);
        break;
    case CeilingPiece::HOOK:
        draw_hook(box);
        break;
    case CeilingPiece::TEETH:
        for (std::int32_t tooth = x; tooth < right; tooth += TOOTH) {
            canvas_.polygon({{tooth, y - 3}, {tooth + 16, y - 3}, {tooth + 8, low}});
        }

        break;
    default:  // a block
        canvas_.rect(x, y - 5, right, low);
        break;
    }
}

void RoomsFittings::draw_hanger(const Box& box) {
    const auto [x, y, right, low] = box;
    const std::int32_t middle = x + (right - x) / 2;
    canvas_.rect(middle - 5, y - 5, middle + 5, low + 2);
    canvas_.rect(x, low, right, low + 8);

    for (const std::int32_t end : {x, right - 7}) {
        if (random_.chance(60)) {
            canvas_.rect(end, low - 10, end + 7, low + 2);
        }
    }
}

void RoomsFittings::draw_hook(const Box& box) {
    const auto [x, y, right, low] = box;
    const bool left = random_.chance(50);
    const std::int32_t stem = left ? x : right - 9;
    const std::int32_t tip = left ? right - 7 : x;
    canvas_.rect(stem, y - 5, stem + 9, low);
    canvas_.rect(x, low - 8, right, low);
    canvas_.rect(tip, low - 20, tip + 7, low);
}

void RoomsFittings::furnish_wall(std::int32_t x, std::int32_t side, std::int32_t from, std::int32_t to) {
    const auto out = [&](std::int32_t distance) { return x + side * distance; };
    std::int32_t y = from + random_.between(0, 40);

    while (y < to - 20) {
        const WallPiece piece = pick_weighted(random_, taste_.wall_pieces);
        const std::int32_t step = random_.between(26, 34);
        const std::int32_t grips = random_.between(2, 4);
        const std::int32_t wide = piece == WallPiece::GRIPS ? random_.between(12, 18) : random_.between(34, 60);
        std::int32_t tall = 24;

        if (piece == WallPiece::GRIPS) {
            tall = step * (grips - 1) + 14;
        } else if (piece == WallPiece::POCKET) {
            tall = random_.between(50, 64);
        }

        if (piece == WallPiece::NONE || y + tall >= to ||
            !canvas_.is_free(out(1), y - 30, out(wide + 44), y + tall + 36) ||
            !canvas_.is_filled(out(-5), y, out(-2), y + tall)) {
            y += 24;
            continue;
        }

        if (piece == WallPiece::GRIPS) {
            for (std::int32_t grip = y; grip < y + tall; grip += step) {
                canvas_.rect(out(-5), grip, out(wide), grip + 14);
            }
        } else if (piece == WallPiece::POCKET) {  // a small shelter, open to the middle
            canvas_.rect(out(-5), y, out(wide), y + 9);
            canvas_.rect(out(-5), y + tall - 9, out(wide), y + tall);
            canvas_.rect(out(wide - 8), y + tall - 22, out(wide), y + tall);
        } else {
            canvas_.rect(out(-5), y + 14, out(wide), y + 22);
            canvas_.rect(out(wide - 7), y + (random_.chance(60) ? 0 : 14), out(wide), y + 24);
        }

        y += tall + gap(50, 110);
    }
}

}  // namespace wh::shopper_map_generator
