// SPDX-License-Identifier: GPL-3.0-or-later
// Lays a crook leg by leg where there is room, then draws it. The numbers are
// the spread of its sizes, in pixels.
#include <styles/platforms_crook.hh>

#include <drawing/canvas.hh>
#include <drawing/weighted.hh>
#include <styles/platforms_land.hh>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

std::optional<Point> PlatformsCrook::start_from(Start start, std::int32_t thick, Point& heading) {
    if (start == Start::WALL) {
        const std::int32_t side = random_.side();
        const std::int32_t x = side > 0 ? land_.side() : MAP_WIDTH - land_.side();
        const std::int32_t y = on_tiles(random_.between(130, land_.floor() - 170));
        heading = {side, 0};

        if (!canvas_.is_filled(x - side * 2, y - thick, x - side * 8, y + thick)) {
            return std::nullopt;
        }

        return Point{x, y};
    }

    const std::int32_t x = on_tiles(random_.between(230, MAP_WIDTH - 230));

    if (start == Start::ROOF) {
        heading = {0, 1};

        if (!canvas_.is_filled(x - thick, 1, x + thick, land_.roof() - 1)) {
            return std::nullopt;
        }

        return Point{x, land_.roof()};
    }

    heading = {0, -1};
    return land_.ground_at(x - thick, x + thick).transform([&](std::int32_t y) { return Point{x, y}; });
}

std::vector<PlatformsCrook::Leg> PlatformsCrook::lay_legs(Start start, std::int32_t thick, Point at, Point heading) {
    constexpr std::int32_t GAP = 56;
    std::vector<Leg> legs;
    const std::int32_t turn = random_.side();
    const std::int32_t most = random_.pick({2, 2, 3});

    for (std::int32_t number = 0; number < most; ++number) {
        const std::int32_t length = on_tiles(heading.x != 0 ? random_.between(140, 330) : random_.between(110, 210));
        const Point end{at.x + heading.x * length, at.y + heading.y * length};
        Box box{std::min(at.x, end.x) - thick / 2, std::min(at.y, end.y) - thick / 2, std::max(at.x, end.x) + thick / 2,
                std::max(at.y, end.y) + thick / 2};
        Box near{box.left - GAP, box.top - GAP, box.right + GAP, box.bottom + GAP};

        if (number == 0) {  // the first leg touches what it grows from
            if (start == Start::ROOF) {
                box.top = at.y;
                near.top = at.y + 1;
            } else if (start == Start::GROUND) {
                box.bottom = at.y;
                near.bottom = at.y - 1;
            } else if (heading.x > 0) {
                box.left = at.x;
                near.left = at.x;
            } else {
                box.right = at.x;
                near.right = at.x;
            }
        }

        if (!canvas_.is_free(near.left, near.top, near.right, near.bottom)) {
            break;
        }

        legs.push_back({box, heading});
        at = end;
        const std::int32_t next_turn = random_.chance(65) ? turn : -turn;
        heading = {heading.y * next_turn, heading.x * next_turn};
    }

    return legs;
}

bool PlatformsCrook::add() {
    const std::int32_t thick = random_.pick({24, 32, 32, 48});
    const Start start = pick_weighted<Start>(random_, {{Start::WALL, 5}, {Start::ROOF, 3}, {Start::GROUND, 3}});
    Point heading;
    const std::optional<Point> from = start_from(start, thick, heading);

    if (!from) {
        return false;
    }

    const std::vector<Leg> legs = lay_legs(start, thick, *from, heading);

    if (legs.size() < 2) {
        return false;
    }

    for (const auto& [box, along] : legs) {
        canvas_.rect(box.left, box.top - (start == Start::ROOF ? 4 : 0), box.right,
                     box.bottom + (start == Start::GROUND ? 4 : 0));

        if (along.x != 0) {
            land_.add_top(box.top, box.left + thick, box.right - thick);
            land_.add_underside(box.bottom, box.left + thick, box.right - thick);
        } else {
            add_grips(box);
        }
    }

    const auto& [box, along] = legs.back();

    if (along.x != 0) {  // a lip at the free end
        const std::int32_t tip = along.x > 0 ? box.right : box.left;
        const std::int32_t top = box.top - random_.pick({0, 16, 32});
        const std::int32_t bottom = box.bottom + random_.pick({0, 0, 24});
        canvas_.rect(tip, top, tip - along.x * TILE, bottom);
    }

    return true;
}

void PlatformsCrook::add_grips(const Box& leg) {
    for (const std::int32_t side : {-1, 1}) {
        const std::int32_t edge = side < 0 ? leg.left : leg.right;
        std::int32_t y = leg.top + random_.between(30, 60);

        while (y < leg.bottom - 50) {
            const std::int32_t length = random_.pick({18, 28, 44});

            if (canvas_.is_free(edge + side, y - 40, edge + side * (length + WALK), y + 50) && random_.chance(70)) {
                canvas_.rect(edge - side * 3, y, edge + side * length, y + 12);
            }

            y += random_.between(60, 90);
        }
    }
}

}  // namespace wh::shopper_map_generator
