// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the island. The numbers are the pieces' own shapes and the spread of
// their sizes, in pixels.
#include <styles/rooms_island.hh>

#include <drawing/canvas.hh>
#include <drawing/weighted.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

void RoomsIsland::add() {
    const Kind kind = pick_weighted<Kind>(random_, {{Kind::ROOM, 3},
                                                    {Kind::CROSS, 3},
                                                    {Kind::PAIR, 3},
                                                    {Kind::RING, 2},
                                                    {Kind::STAIRS, 3},
                                                    {Kind::BAR, 3},
                                                    {Kind::NONE, 2}});

    if (kind == Kind::NONE) {
        return;
    }

    const std::int32_t wide = random_.between(150, 210);
    const std::int32_t tall = random_.between(104, 140);
    const Box& room = grid_.open_room();
    const std::int32_t x = (grid_.x_of(room.left) + grid_.x_of(room.right) - wide) / 2 + random_.between(-24, 24);
    const std::int32_t y = (grid_.y_of(room.top) + grid_.y_of(room.bottom) - tall) / 2 + random_.between(-14, 14);

    if (canvas_.is_free(x - 80, y - 60, x + wide + 80, y + tall + 60)) {
        draw(kind, {x, y, x + wide, y + tall});
    }
}

void RoomsIsland::draw(Kind kind, const Box& box) {
    const auto [x, y, right, bottom] = box;
    const std::int32_t wide = right - x;
    const std::int32_t tall = bottom - y;
    const std::int32_t middle_x = x + wide / 2;
    const std::int32_t middle_y = y + tall / 2;

    switch (kind) {
    case Kind::ROOM:
    case Kind::RING:
        draw_room(box, kind == Kind::RING);
        return;
    case Kind::CROSS:
        canvas_.rect(x, middle_y - thick_ / 2, right, middle_y + thick_ / 2);
        canvas_.rect(middle_x - thick_ / 2, y, middle_x + thick_ / 2, bottom);
        canvas_.rect(x, middle_y - 22, x + 9, middle_y);
        canvas_.rect(right - 9, middle_y - 22, right, middle_y);
        return;
    case Kind::STAIRS: {
        constexpr std::int32_t STEPS = 4;
        const bool up = random_.chance(50);

        for (std::int32_t step = 0; step < STEPS; ++step) {
            const std::int32_t left = x + step * wide / STEPS;
            const std::int32_t top = y + (up ? STEPS - 1 - step : step) * tall / STEPS;
            canvas_.rect(left, top, left + wide / STEPS + 1, top + tall / STEPS + thick_);
        }

        return;
    }
    case Kind::BAR:
        canvas_.rect(x - 40, middle_y, right + 40, middle_y + thick_);
        canvas_.rect(x - 40, middle_y - 20, x - 31, middle_y + 2);
        canvas_.rect(right + 31, middle_y - 20, right + 40, middle_y + 2);

        for (const std::int32_t left : {x + 20, right - 70}) {
            canvas_.rect(left + 20, middle_y + thick_ - 2, left + 28, middle_y + thick_ + 28);
            canvas_.rect(left - 6, middle_y + thick_ + 26, left + 54, middle_y + thick_ + 34);
        }

        return;
    default:  // Kind::PAIR
        break;
    }

    // A pair of shelves, each with its back to the other.
    canvas_.rect(x, y, x + wide * 2 / 3, y + thick_);
    canvas_.rect(x + wide / 3, bottom - thick_, right, bottom);
    canvas_.rect(x, y, x + thick_, y + 30);
    canvas_.rect(right - thick_, bottom - 30, right, bottom);
}

void RoomsIsland::draw_room(const Box& box, bool ring) {
    const auto [x, y, right, bottom] = box;
    canvas_.rect(x, y, right, y + thick_);
    canvas_.rect(x, bottom - thick_, right, bottom);
    const bool open_left = random_.chance(50);
    const std::int32_t back = open_left ? right - thick_ : x;
    const std::int32_t front = open_left ? x : right - thick_;
    canvas_.rect(back, y, back + thick_, bottom);

    if (ring) {
        canvas_.rect(front, y, front + thick_, bottom);
        const std::int32_t door = random_.between(40, 54);
        const std::int32_t tall = bottom - y;
        canvas_.rect(front - 1, y + (tall - door) / 2, front + thick_ + 1, y + (tall + door) / 2, Paint::AIR);
    } else {
        canvas_.rect(front, bottom - thick_ - 16, front + thick_, bottom);
    }

    const std::int32_t middle = (x + right) / 2;
    const std::int32_t under = y + thick_;
    canvas_.rect(middle - 4, under, middle + 4, under + 20);
    canvas_.rect(middle - 28, under + 18, middle + 28, under + 26);
    const std::int32_t grip = open_left ? back - 12 : back + thick_;
    canvas_.rect(grip, under + 16, grip + 12, under + 30);
    canvas_.rect(grip, under + 46, grip + 12, under + 60);
}

}  // namespace wh::shopper_map_generator
