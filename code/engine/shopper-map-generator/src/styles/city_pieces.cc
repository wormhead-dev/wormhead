// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a city's streets and what grows from its walls, its roofs and the
// frame. The numbers in the drawing functions are the pieces' own shapes and
// the spread of their sizes, in pixels.
#include <styles/city_pieces.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::shopper_map_generator {

CityPieces::CityPieces(math::RandomSource& random, Canvas& canvas) : random_(random), canvas_(canvas) {
    edge_ = pick_weighted<Edge>(random_, {{Edge::PLAIN, 5}, {Edge::BRICK, 3}, {Edge::RIBS, 2}});
    corner_ = pick_weighted<Corner>(random_, {{Corner::SQUARE, 3}, {Corner::CUT, 3}, {Corner::MIXED, 2}});
    window_size_ = random_.pick({14, 18, 18, 20});
    side_pieces_ = varied<SidePiece>(random_,
                                     {{SidePiece::BALCONY, 5},
                                      {SidePiece::ALCOVE, 4},
                                      {SidePiece::BOX, 2},
                                      {SidePiece::SIGN, 2},
                                      {SidePiece::SHELF, 3},
                                      {SidePiece::AWNING, 3},
                                      {SidePiece::PIPES, 2},
                                      {SidePiece::NONE, 1}},
                                     SidePiece::NONE);
    roof_pieces_ = varied<RoofPiece>(random_,
                                     {{RoofPiece::MAST, 4},
                                      {RoofPiece::DISH, 3},
                                      {RoofPiece::TANK, 3},
                                      {RoofPiece::HUT, 3},
                                      {RoofPiece::BOARD, 3},
                                      {RoofPiece::CRANE, 2},
                                      {RoofPiece::VENTS, 3},
                                      {RoofPiece::NONE, 3}},
                                     RoofPiece::NONE);
    roof_hangings_ = varied<RoofHanging>(random_, {{RoofHanging::BLOCK, 5},
                                                   {RoofHanging::HANGER, 3},
                                                   {RoofHanging::HOOK, 3},
                                                   {RoofHanging::SWING, 3},
                                                   {RoofHanging::HOUSE, 3}});
    wall_pieces_ = varied<WallPiece>(
        random_, {{WallPiece::BLOCK, 5}, {WallPiece::CAVE, 4}, {WallPiece::SHELF, 4}, {WallPiece::STEPS, 2}});
}

bool CityPieces::add_side_piece(SidePiece piece, std::int32_t side, std::int32_t wall, std::int32_t y) {
    const auto out = [&](std::int32_t distance) { return wall + side * distance; };
    // Whether there is open air as far out and down as the piece reaches.
    const auto has_room = [&](std::int32_t above, std::int32_t reach, std::int32_t down) {
        return canvas_.is_free(out(7), y - above, out(reach + WALK), y + down);
    };

    if (!canvas_.is_filled(out(-14), y - 12, out(-7), y + 14) || !canvas_.is_free(out(7), y - 4, out(16), y + 10)) {
        return false;
    }

    switch (piece) {
    case SidePiece::NONE:
        return false;
    case SidePiece::ALCOVE: {
        const std::int32_t deep = random_.between(34, 56);
        const std::int32_t tall = random_.between(28, 40);

        if (!canvas_.is_filled(out(-7), y - tall - 8, out(-deep - 12), y + 10)) {
            return false;
        }

        canvas_.rect(out(7), y - tall, out(-deep), y, Paint::AIR);

        if (random_.chance(50)) {
            canvas_.rect(out(-9), y - 9, out(0), y);
        }

        return true;
    }
    case SidePiece::BALCONY: {
        const std::int32_t reach = random_.between(34, 62);
        const std::int32_t thick = random_.pick({6, 8, 8});

        if (!has_room(WALK, reach, thick + WALK)) {
            return false;
        }

        canvas_.rect(out(-6), y, out(reach), y + thick);
        canvas_.rect(out(reach - 5), y - random_.between(10, 16), out(reach), y);
        return true;
    }
    case SidePiece::SHELF: {  // an L that shelters what stands under it
        const std::int32_t reach = random_.between(38, 60);
        const std::int32_t drop = random_.between(18, 30);

        if (!has_room(WALK, reach, drop + WALK)) {
            return false;
        }

        canvas_.rect(out(-6), y, out(reach), y + 8);
        canvas_.rect(out(reach - 8), y, out(reach), y + drop);
        return true;
    }
    case SidePiece::AWNING: {  // a slanted roof over a door
        const std::int32_t reach = random_.between(36, 58);
        const std::int32_t drop = random_.between(22, 34);

        if (!has_room(WALK, reach, drop + WALK)) {
            return false;
        }

        canvas_.polygon(
            {{out(-6), y}, {out(0), y}, {out(reach), y + drop - 8}, {out(reach), y + drop}, {out(-6), y + 12}});
        return true;
    }
    case SidePiece::PIPES:
        if (!has_room(30, 24, 78)) {
            return false;
        }

        canvas_.rect(out(-6), y, out(22), y + 9);
        canvas_.rect(out(-6), y + 22, out(14), y + 31);
        canvas_.rect(out(-6), y + 44, out(22), y + 53);
        return true;
    case SidePiece::BOX: {
        const std::int32_t reach = random_.between(22, 36);
        const std::int32_t tall = random_.between(20, 40);

        if (!has_room(WALK, reach, tall + WALK)) {
            return false;
        }

        canvas_.rect(out(-6), y, out(reach), y + tall);
        return true;
    }
    default:  // SidePiece::SIGN
        break;
    }

    // An upright sign on one bracket, so that nothing is shut in behind it.
    const std::int32_t wide = random_.between(16, 24);
    const std::int32_t tall = random_.between(70, 110);

    if (!has_room(WALK, wide + 24, tall + WALK)) {
        return false;
    }

    canvas_.rect(out(24), y, out(24 + wide), y + tall);
    const std::int32_t bracket = y + random_.pick({10, tall / 2, tall - 18});
    canvas_.rect(out(-6), bracket, out(26), bracket + 7);
    return true;
}

bool CityPieces::has_roof_room(std::int32_t x, std::int32_t y, std::int32_t limit, BoxSize size) const {
    return x + size.width <= limit - 4 && canvas_.is_free(x - 8, y - size.height - WALK, x + size.width + 8, y - 1) &&
           canvas_.is_filled(x, y + 1, x + size.width, y + 8);
}

std::int32_t CityPieces::add_crane(std::int32_t x, std::int32_t y, std::int32_t limit) {
    const std::int32_t arm = random_.between(130, 230);

    if (!has_roof_room(x, y, limit, {30, 104})) {
        return 0;
    }

    // The arm points right when there is room for it, else left.
    std::int32_t side = 1;

    if (!canvas_.is_free(x, y - 120, std::min(frame_.right - 60, x + arm + WALK), y - 40)) {
        side = -1;

        if (!canvas_.is_free(std::max(frame_.left + 60, x + 24 - arm - WALK), y - 120, x + 24, y - 40)) {
            return 0;
        }
    }

    canvas_.rect(x, y - 60, x + 24, y + 2);
    canvas_.rect(x + 8, y - 96, x + 16, y - 58);
    const std::int32_t tip = x + 12 + side * arm;
    canvas_.rect(x + 12, y - 78, tip, y - 68);
    canvas_.polygon({{x + 12, y - 98}, {x + 12, y - 92}, {tip, y - 70}, {tip, y - 76}});
    const std::int32_t hook = tip - side * 14;
    canvas_.rect(hook - 1, y - 70, hook + 2, y - 34);
    canvas_.rect(hook - 10, y - 36, hook + 11, y - 22);
    return 40;
}

std::int32_t CityPieces::add_roof_piece(RoofPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit) {
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return has_roof_room(x, y, limit, {wide, tall});
    };

    switch (piece) {
    case RoofPiece::MAST: {
        const std::int32_t tall = random_.between(44, 84);

        if (!has_room(24, tall)) {
            return 0;
        }

        canvas_.rect(x + 10, y - tall, x + 14, y + 2);
        const std::int32_t bars = random_.between(1, 3);

        for (std::int32_t bar = 0; bar < bars; ++bar) {
            canvas_.rect(x + 2, y - tall + 8 + 12 * bar, x + 22, y - tall + 12 + 12 * bar);
        }

        return 24;
    }
    case RoofPiece::DISH: {
        if (!has_room(36, 52)) {
            return 0;
        }

        canvas_.rect(x + 14, y - 26, x + 20, y + 2);
        const std::int32_t lean = random_.side();
        canvas_.polygon({{x + 17 - 16 * lean, y - 48},
                         {x + 17 + 16 * lean, y - 18},
                         {x + 17 - 8 * lean, y - 22},
                         {x + 17 - 18 * lean, y - 34}});
        return 36;
    }
    case RoofPiece::TANK: {
        const std::int32_t wide = random_.between(44, 66);
        const std::int32_t tall = random_.between(30, 44);

        if (!has_room(wide, tall + 26)) {
            return 0;
        }

        canvas_.rect(x, y - tall - 24, x + wide, y - 24);
        canvas_.polygon({{x, y - tall - 24}, {x + wide / 2, y - tall - 38}, {x + wide, y - tall - 24}});
        canvas_.rect(x + 4, y - 26, x + 10, y + 2);
        canvas_.rect(x + wide - 10, y - 26, x + wide - 4, y + 2);
        return wide;
    }
    case RoofPiece::HUT: {
        const std::int32_t wide = random_.between(38, 70);
        const std::int32_t tall = random_.between(26, 50);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);

        if (random_.chance(50)) {
            canvas_.rect(x - 8, y - tall - 6, x + wide + 8, y - tall);
        }

        return wide;
    }
    case RoofPiece::BOARD: {
        const std::int32_t wide = random_.between(80, 150);

        if (!has_room(wide, 78)) {
            return 0;
        }

        canvas_.rect(x, y - 72, x + wide, y - 38);
        canvas_.rect(x + wide / 2 - 4, y - 40, x + wide / 2 + 4, y + 2);
        return wide;
    }
    case RoofPiece::VENTS: {
        const std::int32_t vents = random_.between(2, 4);

        if (!has_room(vents * 26, 34)) {
            return 0;
        }

        for (std::int32_t vent = 0; vent < vents; ++vent) {
            canvas_.rect(x + vent * 26, y - random_.between(14, 32), x + vent * 26 + 14, y + 2);
        }

        return vents * 26;
    }
    case RoofPiece::CRANE:
        return add_crane(x, y, limit);
    default:  // RoofPiece::NONE
        break;
    }

    return 0;
}

void CityPieces::furnish_shelf(std::int32_t y, std::int32_t left, std::int32_t right) {
    std::int32_t x = left + random_.between(0, 40);

    while (x < right - 30) {
        const RoofPiece piece = pick_weighted(random_, roof_pieces_);
        // A crane is too large for a shelf.
        const std::int32_t wide = piece == RoofPiece::CRANE ? 0 : add_roof_piece(piece, x, y, right);
        x += wide != 0 ? wide + random_.between(40, 90) : 20;
    }
}

void CityPieces::furnish_streets(std::vector<Stretch> streets) {
    std::int32_t holes = random_.pick({1, 2, 2, 3});
    std::erase_if(streets, [](const Stretch& street) { return street.to - street.from <= 90; });
    random_.shuffle(streets);

    for (const Stretch& street : streets) {
        std::vector<StreetPiece> pieces{StreetPiece::STATUE, StreetPiece::CRATES, StreetPiece::KIOSK, StreetPiece::LAMP,
                                        StreetPiece::TRUCK,  StreetPiece::MOUND,  StreetPiece::STAIR};
        random_.shuffle(pieces);

        if (holes > 0 && street.to - street.from > 170) {
            --holes;
            const std::int32_t size = floor_hole_width(random_);
            const std::int32_t at = random_.between(street.from + 66, street.to - 66 - size);
            canvas_.rect(at, frame_.floor, at + size, MAP_HEIGHT, Paint::AIR);

            if (random_.chance(50)) {  // posts on both sides, as real maps mark their holes
                const std::int32_t tall = random_.between(22, 44);
                canvas_.rect(at - 8, frame_.floor - tall, at, frame_.floor + 2);
                canvas_.rect(at + size, frame_.floor - tall, at + size + 8, frame_.floor + 2);
            }
        }

        std::int32_t x = street.from + random_.between(26, 50);

        while (!pieces.empty() && x < street.to - 60) {
            const std::int32_t wide = add_street_piece(pieces.front(), x, street.to - 24);

            if (wide != 0) {
                pieces.erase(pieces.begin());
                x += wide + random_.between(56, 110);
            } else {
                std::ranges::rotate(pieces, pieces.begin() + 1);
                x += 22;
            }
        }
    }
}

std::int32_t CityPieces::add_street_piece(StreetPiece piece, std::int32_t x, std::int32_t limit) {
    const std::int32_t y = frame_.floor;
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return x + wide <= limit && canvas_.is_free(x - 14, y - tall - WALK, x + wide + 14, y - 1) &&
               canvas_.is_filled(x, y + 1, x + wide, MAP_HEIGHT);
    };

    switch (piece) {
    case StreetPiece::STATUE: {
        const std::int32_t wide = random_.between(60, 92);

        if (!has_room(wide, 104)) {
            return 0;
        }

        canvas_.rect(x, y - 10, x + wide, y + 2);
        canvas_.rect(x + 12, y - 22, x + wide - 12, y);
        const std::int32_t middle = x + wide / 2;
        canvas_.rect(middle - 10, y - 74, middle + 10, y);
        canvas_.rect(middle - 16, y - 84, middle + 16, y - 74);
        return wide;
    }
    case StreetPiece::CRATES: {
        constexpr std::int32_t SIZE = 24;
        const std::int32_t columns = random_.between(2, 4);

        if (!has_room(columns * (SIZE + 2), columns * SIZE)) {
            return 0;
        }

        const bool up = random_.chance(50);

        for (std::int32_t column = 0; column < columns; ++column) {
            const std::int32_t tall = (up ? column + 1 : columns - column) * SIZE;
            canvas_.rect(x + column * SIZE, y - tall, x + (column + 1) * SIZE, y + 2);
        }

        return columns * SIZE;
    }
    case StreetPiece::KIOSK: {
        const std::int32_t wide = random_.between(80, 120);
        const std::int32_t tall = random_.between(50, 64);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);
        canvas_.rect(x + 10, y - tall + 12, x + wide - 10, y, Paint::AIR);
        const std::int32_t door = random_.chance(50) ? x : x + wide - 10;
        canvas_.rect(door, y - 34, door + 10, y, Paint::AIR);
        canvas_.rect(x - 8, y - tall - 6, x + wide + 8, y - tall + 2);
        return wide;
    }
    case StreetPiece::LAMP: {
        const std::int32_t tall = random_.between(80, 130);

        if (!has_room(56, tall)) {
            return 0;
        }

        canvas_.rect(x + 25, y - tall, x + 31, y + 2);
        canvas_.rect(x + 4, y - tall, x + 52, y - tall + 6);
        canvas_.rect(x + 18, y - 10, x + 38, y + 2);
        return 56;
    }
    case StreetPiece::TRUCK: {
        const std::int32_t wide = random_.between(110, 150);

        if (!has_room(wide, 62)) {
            return 0;
        }

        const std::int32_t cab = x + wide - 40;
        canvas_.rect(x, y - 58, cab, y - 12);
        canvas_.polygon({{cab, y - 44}, {cab + 22, y - 44}, {x + wide, y - 26}, {x + wide, y - 12}, {cab, y - 12}});
        canvas_.disc(x + 22, y - 9, 10);
        canvas_.disc(x + wide - 24, y - 9, 10);
        return wide;
    }
    case StreetPiece::MOUND: {
        const std::int32_t steps = random_.between(3, 5);
        const std::int32_t wide = steps * 32 + 30;

        if (!has_room(wide, steps * 12 + 20)) {
            return 0;
        }

        for (std::int32_t step = 0; step < steps; ++step) {
            canvas_.rect(x + step * 16, y - (step + 1) * 12, x + wide - step * 16, y - step * 12 + 2);
        }

        return wide;
    }
    default:  // StreetPiece::STAIR
        break;
    }

    // A raised walk on legs, open underneath.
    const std::int32_t wide = random_.between(90, 130);

    if (!has_room(wide, 60)) {
        return 0;
    }

    canvas_.rect(x, y - 52, x + wide, y - 42);
    const std::int32_t leg = random_.chance(50) ? x + wide - 14 : x;
    canvas_.rect(leg, y - 44, leg + 14, y + 2);
    canvas_.rect(x + wide / 2 - 5, y - 44, x + wide / 2 + 5, y + 2);
    return wide;
}

void CityPieces::hang_from_roof() {
    std::int32_t x = frame_.left + random_.between(30, 170);

    while (x < frame_.right - 120) {
        const std::int32_t wide = add_roof_hanging(pick_weighted(random_, roof_hangings_), x);
        x += wide != 0 ? wide + random_.between(70, 180) : 30;
    }
}

std::int32_t CityPieces::add_roof_hanging(RoofHanging piece, std::int32_t x) {
    const std::int32_t y = frame_.roof;
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return x + wide < frame_.right - 60 && canvas_.is_free(x - 30, y + 1, x + wide + 30, y + tall + 70) &&
               canvas_.is_filled(x, 1, x + wide, y - 1);
    };

    switch (piece) {
    case RoofHanging::BLOCK: {
        const std::int32_t wide = random_.between(130, 260);
        const std::int32_t tall = random_.between(40, 84);

        if (!has_room(wide, tall)) {
            return 0;
        }

        const std::int32_t left_cut = random_.pick({0, 0, 22, 34});
        const std::int32_t right_cut = random_.pick({0, 0, 22, 34});
        canvas_.polygon({{x, y - 2},
                         {x + wide, y - 2},
                         {x + wide, y + tall / 2},
                         {x + wide - right_cut, y + tall},
                         {x + left_cut, y + tall},
                         {x, y + tall / 2}});

        if (tall > 52) {  // a pocket on the underside, entered from below
            const std::int32_t hole = random_.between(44, 80);
            const std::int32_t at =
                wide > 80 + hole ? random_.between(x + 40, x + wide - 40 - hole) : x + (wide - hole) / 2;
            canvas_.rect(at, y + tall - 34, at + hole, y + tall + 1, Paint::AIR);

            if (random_.chance(60)) {
                canvas_.rect(at, y + tall - 7, at + hole - 26, y + tall);
            }
        }

        return wide;
    }
    case RoofHanging::HOUSE: {  // a whole room, open on one side
        const std::int32_t wide = random_.between(110, 180);
        const std::int32_t tall = random_.between(96, 140);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - 2, x + wide, y + tall);
        const bool left = random_.chance(50);
        const std::int32_t room = left ? x - 1 : x + 40;
        canvas_.rect(room, y + tall - 62, room + wide - 39, y + tall - 12, Paint::AIR);
        const std::int32_t lip = left ? x : x + wide - 9;
        canvas_.rect(lip, y + tall - 26, lip + 9, y + tall);

        for (std::int32_t window = x + 18; window < x + 18 + (wide - 30) / 34 * 34; window += 34) {
            canvas_.rect(window, y + 12, window + 5, y + 26, Paint::AIR);
            canvas_.rect(window + 9, y + 12, window + 14, y + 26, Paint::AIR);
        }

        return wide;
    }
    case RoofHanging::HANGER: {
        const std::int32_t wide = random_.between(70, 130);
        const std::int32_t drop = random_.between(30, 60);

        if (!has_room(wide, drop + 10)) {
            return 0;
        }

        canvas_.rect(x + wide / 2 - 5, y - 2, x + wide / 2 + 5, y + drop + 2);
        canvas_.rect(x, y + drop, x + wide, y + drop + 9);

        for (const std::int32_t end : {x, x + wide - 7}) {
            if (random_.chance(60)) {
                canvas_.rect(end, y + drop - 10, end + 7, y + drop + 2);
            }
        }

        return wide;
    }
    case RoofHanging::HOOK: {
        const std::int32_t drop = random_.between(50, 100);
        const std::int32_t foot = random_.between(36, 60);

        if (!has_room(foot, drop)) {
            return 0;
        }

        const bool left = random_.chance(50);
        const std::int32_t stem = left ? x : x + foot - 9;
        const std::int32_t tip = left ? x + foot - 9 : x;
        canvas_.rect(stem, y - 2, stem + 9, y + drop);
        canvas_.rect(x, y + drop - 9, x + foot, y + drop);
        canvas_.rect(tip, y + drop - 24, tip + 9, y + drop);
        return foot;
    }
    default:  // RoofHanging::SWING
        break;
    }

    const std::int32_t wide = random_.between(80, 140);
    const std::int32_t drop = random_.between(50, 110);
    const std::int32_t tall = random_.between(26, 46);

    if (!has_room(wide, drop + tall)) {
        return 0;
    }

    // One chain only: two would shut the space between them in.
    canvas_.rect(x + wide / 2 - 2, y - 2, x + wide / 2 + 3, y + drop + 2);
    canvas_.rect(x, y + drop, x + wide, y + drop + tall);
    return wide;
}

void CityPieces::grow_from_wall(std::int32_t side, std::int32_t from, Stretch gap) {
    const std::int32_t wall = side > 0 ? frame_.left : frame_.right;
    std::int32_t y = from;

    while (y < frame_.floor - 90) {
        const std::int32_t tall = add_wall_piece(pick_weighted(random_, wall_pieces_), side, wall, y);
        y += tall != 0 ? tall + random_.between(gap.from, gap.to) : 24;
    }
}

std::int32_t CityPieces::add_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, std::int32_t y) {
    const auto out = [&](std::int32_t distance) { return wall + side * distance; };
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return y + tall < frame_.floor - 40 && canvas_.is_free(out(1), y - 40, out(wide + 60), y + tall + 40) &&
               canvas_.is_filled(out(-1), y, out(-6), y + tall);
    };

    switch (piece) {
    case WallPiece::BLOCK: {
        const std::int32_t wide = random_.between(36, 96);
        const std::int32_t tall = random_.between(50, 104);

        if (!has_room(wide, tall)) {
            return 0;
        }

        const std::int32_t cut = random_.pick({0, 18, 30});
        canvas_.polygon({{out(-3), y},
                         {out(wide - cut), y},
                         {out(wide), y + cut},
                         {out(wide), y + tall - cut / 2},
                         {out(wide - cut), y + tall},
                         {out(-3), y + tall}});

        if (wide > 60 && tall > 76) {
            canvas_.rect(out(wide + 1), y + tall - 44, out(wide - 38), y + tall - 12, Paint::AIR);
        }

        return tall;
    }
    case WallPiece::CAVE: {  // a box open to the middle of the map
        const std::int32_t wide = random_.between(56, 92);
        const std::int32_t tall = random_.between(62, 84);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(out(-3), y, out(wide), y + 11);
        canvas_.rect(out(-3), y + tall - 11, out(wide), y + tall);
        canvas_.rect(out(wide - 11), y + tall - 24, out(wide), y + tall);
        return tall;
    }
    case WallPiece::SHELF: {
        const std::int32_t wide = random_.between(44, 90);

        if (!has_room(wide, 30)) {
            return 0;
        }

        canvas_.rect(out(-3), y + 14, out(wide), y + 24);
        canvas_.rect(out(wide - 8), y, out(wide), y + 20);
        return 30;
    }
    default:  // WallPiece::STEPS
        break;
    }

    constexpr std::int32_t STEP = 21;
    constexpr std::int32_t TALL = 64;

    if (!has_room(54, TALL)) {
        return 0;
    }

    for (std::int32_t step = 0; step < 3; ++step) {
        canvas_.rect(out(-3), y + step * STEP, out(18 + 18 * step), y + (step + 1) * STEP + 1);
    }

    return TALL;
}

}  // namespace wh::shopper_map_generator
