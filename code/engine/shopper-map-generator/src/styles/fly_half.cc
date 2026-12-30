// SPDX-License-Identifier: GPL-3.0-or-later
// Draws one half of a Fly map round its pillar. The numbers in the drawing
// functions are the pieces' own shapes and the spread of their sizes, in
// pixels.
#include <styles/fly_half.hh>

#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <styles/city_pieces.hh>
#include <styles/fly_pillar.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// Where the pieces that hang from a roof begin when the corner has none.
constexpr std::int32_t NO_ROOF = 14;

}  // namespace

FlyHalf::FlyHalf(math::RandomSource& random, const FlyPlan& plan, const Mask& pillar)
    : random_(random)
    , pillar_(pillar)
    , plan_(plan)
    , canvas_(pillar)
    , pieces_(random, canvas_) {
    constexpr std::int32_t FOOT_HEIGHT = 120;
    pieces_.set_frame({.left = plan_.side, .right = MIDDLE, .roof = NO_ROOF, .floor = plan_.floor});

    while (canvas_.is_free(foot_, plan_.floor - FOOT_HEIGHT, foot_ + 1, MAP_HEIGHT)) {
        ++foot_;
    }
}

const Mask& FlyHalf::draw() {
    draw_frame();
    draw_corner();
    add_long_shelf();
    draw_ground();
    add_stand();

    if (plan_.anchor) {
        add_anchor(*plan_.anchor);
    }

    add_pillar_ledges();
    pieces_.grow_from_wall(1, std::max(90, corner_low_), {60, 140});
    std::vector<Stretch> furnished;

    for (const Stretch& street : streets_) {
        if (random_.chance(75)) {
            furnished.push_back(street);
        }
    }

    if (furnished.empty()) {
        furnished.push_back(streets_.front());
    }

    pieces_.furnish_streets(furnished);
    return canvas_.land();
}

void FlyHalf::draw_frame() {
    canvas_.rect(0, plan_.floor, MAP_WIDTH, MAP_HEIGHT);
    canvas_.rect(0, 0, plan_.side, MAP_HEIGHT);
    const std::int32_t gaps = random_.pick({0, 0, 1, 2});

    for (const Stretch& gap : gaps_in(random_, {240, MAP_HEIGHT - 90}, {gaps, 40, 90, 50})) {
        canvas_.rect(0, gap.from, plan_.side, gap.to, Paint::AIR);
    }

    if (random_.chance(20)) {  // open water at the foot of the pillar
        canvas_.rect(foot_ - random_.between(50, 110), plan_.floor - 2, foot_ - 2, MAP_HEIGHT, Paint::AIR);
    }
}

void FlyHalf::draw_corner() {
    enum class Corner : std::uint8_t {
        ARM,
        BLOCK,
        HALL,
        FLOAT
    };

    switch (
        pick_weighted<Corner>(random_, {{Corner::ARM, 4}, {Corner::BLOCK, 4}, {Corner::HALL, 3}, {Corner::FLOAT, 3}})) {
    case Corner::ARM:
        draw_corner_arm();
        break;
    case Corner::BLOCK:
        draw_corner_block();
        break;
    case Corner::HALL:
        draw_corner_hall();
        break;
    default:  // Corner::FLOAT
        draw_corner_float();
        break;
    }
}

void FlyHalf::draw_corner_arm() {
    const std::int32_t reach = random_.between(250, 430);
    const std::int32_t thick = random_.between(14, 26);
    const std::int32_t drop = random_.between(90, 210);
    canvas_.rect(0, 0, reach, thick);
    canvas_.rect(reach - thick, 0, reach, drop);
    const std::int32_t foot = random_.between(56, 120);
    const std::int32_t side = random_.pick({-1, -1, 1});
    const std::int32_t heel = side > 0 ? reach - thick : reach;
    const std::int32_t tip = heel + side * foot;
    canvas_.rect(heel, drop - thick, tip, drop);
    canvas_.rect(tip, drop - thick - 14, tip - side * 9, drop);
    std::int32_t y = thick + 60;

    while (y < drop - 50) {
        const std::int32_t grip = random_.side();
        const std::int32_t wall = grip < 0 ? reach - thick : reach;
        canvas_.rect(wall, y, wall + grip * random_.between(30, 56), y + 10);
        y += random_.between(56, 80);
    }

    pieces_.set_frame({.left = plan_.side, .right = reach + 40, .roof = thick, .floor = plan_.floor});
    pieces_.hang_from_roof();
    pieces_.set_frame({.left = plan_.side, .right = MIDDLE, .roof = thick, .floor = plan_.floor});
    corner_low_ = 120;
}

void FlyHalf::draw_corner_block() {
    const std::int32_t away = random_.between(50, 90);
    const std::int32_t gap = random_.pick({0, 0, away});
    const std::int32_t x = plan_.side + gap;
    const std::int32_t wide = random_.between(150, 270);
    const std::int32_t tall = random_.between(140, 270);
    const std::int32_t top = gap == 0 || random_.chance(50) ? 0 : random_.between(6, 30);
    const std::int32_t cut = random_.between(40, 80);
    const std::int32_t right = x + wide;
    const std::int32_t bottom = top + tall;
    canvas_.rect(x, top, right, bottom);
    canvas_.polygon({{right + 1, bottom - cut}, {right + 1, bottom + 1}, {right - cut, bottom + 1}}, Paint::AIR);

    if (gap != 0 && random_.chance(60)) {
        const std::int32_t size = random_.between(30, 60);
        canvas_.polygon({{x - 1, bottom - size}, {x - 1, bottom + 1}, {x + size, bottom + 1}}, Paint::AIR);
    }

    // A room that looks at the pillar.
    const std::int32_t deep = random_.between(50, 100);
    const std::int32_t up = random_.between(36, 52);
    const std::int32_t y = top + random_.between(40, std::max(41, tall - cut - up - 10));
    canvas_.rect(right + 1, y, right - deep, y + up, Paint::AIR);

    if (random_.chance(60)) {
        canvas_.rect(right - 9, y + up - random_.pick({10, 20}), right, y + up);
    }

    // And one entered from below.
    const std::int32_t under = random_.between(48, 90);
    const std::int32_t at = x + random_.between(26, std::max(27, wide - cut - under - 20));

    if (tall > 190) {
        canvas_.rect(at, bottom - 44, at + under, bottom + 1, Paint::AIR);
        canvas_.rect(at, bottom - 9, at + under - 34, bottom);
    }

    corner_low_ = bottom + 60;
}

void FlyHalf::draw_corner_hall() {
    const std::int32_t reach = random_.between(270, 420);
    const std::int32_t roof = random_.between(18, 90);
    canvas_.rect(0, 0, reach, roof);

    if (roof > 60) {
        const std::int32_t hole = random_.between(60, 110);
        const std::int32_t at = random_.between(plan_.side + 40, reach - hole - 30);
        canvas_.rect(at, roof - 36, at + hole, roof + 1, Paint::AIR);
    }

    const std::int32_t y = roof + random_.between(80, 130);
    const std::int32_t thick = random_.between(14, 24);
    const std::int32_t end = reach + random_.between(-70, 30);
    canvas_.rect(0, y, end, y + thick);
    const std::int32_t bend = random_.between(70, 130);
    const std::int32_t low = y + bend;
    canvas_.rect(end - thick, y, end, low);
    canvas_.rect(end - random_.between(90, 180), low - thick, end, low);
    pieces_.furnish_shelf(y, plan_.side + 20, end - 10);
    pieces_.furnish_shelf(low - thick, end - 90, end - thick);
    corner_low_ = low + 60;
}

void FlyHalf::draw_corner_float() {
    enum class Shape : std::uint8_t {
        SCREEN,
        OCTAGON,
        CRATE
    };
    const std::int32_t x = plan_.side + random_.between(70, 150);
    const std::int32_t y = random_.between(16, 60);
    const std::int32_t wide = random_.between(120, 190);
    const std::int32_t tall = random_.between(90, 170);
    const Shape shape = random_.pick({Shape::SCREEN, Shape::OCTAGON, Shape::CRATE});
    const std::int32_t right = x + wide;
    const std::int32_t bottom = y + tall;

    if (shape == Shape::OCTAGON) {
        const std::int32_t cut = std::min(wide, tall) / 3;
        canvas_.polygon({{x + cut, y},
                         {right - cut, y},
                         {right, y + cut},
                         {right, bottom - cut},
                         {right - cut, bottom},
                         {x + cut, bottom},
                         {x, bottom - cut},
                         {x, y + cut}});
    } else {
        canvas_.rect(x, y, right, bottom);
    }

    const std::int32_t side = random_.side();
    const std::int32_t edge = side < 0 ? x : right;
    const std::int32_t middle = y + tall / 2;
    canvas_.rect(edge + side, middle - 20, edge - side * random_.between(40, 70), middle + 20, Paint::AIR);

    if (shape == Shape::SCREEN) {
        canvas_.rect(x - 14, bottom - 10, right + 14, bottom);
        canvas_.rect(x - 14, bottom - 26, x - 5, bottom);
        canvas_.rect(right + 5, bottom - 26, right + 14, bottom);
    } else if (shape == Shape::CRATE) {
        canvas_.rect(x + 14, bottom - 2, x + 32, bottom + 24);
        canvas_.rect(right - 32, bottom - 2, right - 14, bottom + 24);
    }

    corner_low_ = 100;
}

void FlyHalf::add_long_shelf() {
    constexpr std::int32_t TRIES = 12;
    const std::int32_t tries = random_.chance(60) ? TRIES : 0;

    for (std::int32_t attempt = 0; attempt < tries; ++attempt) {
        const std::int32_t reach = random_.between(190, 360);
        const std::int32_t y = random_.between(std::max(230, corner_low_), 450);
        const std::int32_t thick = random_.between(12, 22);
        const std::int32_t end = plan_.side + reach;

        if (!canvas_.is_free(plan_.side + 1, y - 80, end + 60, y + 70) ||
            !canvas_.is_filled(1, y - 10, plan_.side - 2, y + thick + 10)) {
            continue;
        }

        canvas_.rect(2, y, end, y + thick);
        const std::int32_t lip_top = y - random_.pick({0, 16, 30});
        const std::int32_t lip_bottom = y + random_.pick({thick, thick, thick + 30});
        canvas_.rect(end - 10, lip_top, end, lip_bottom);
        pieces_.furnish_shelf(y, plan_.side + 20, end - 20);
        return;
    }
}

void FlyHalf::draw_ground() {
    enum class Ground : std::uint8_t {
        FLAT,
        STAIRS,
        TOWN,
        HILL,
        GROVE
    };
    const std::int32_t end = foot_ - 120;
    std::int32_t open = plan_.side;

    switch (pick_weighted<Ground>(
        random_, {{Ground::FLAT, 1}, {Ground::STAIRS, 3}, {Ground::TOWN, 5}, {Ground::HILL, 3}, {Ground::GROVE, 3}})) {
    case Ground::FLAT:
        break;
    case Ground::STAIRS:
        open = draw_stairs();
        break;
    case Ground::TOWN:
        open = draw_town(end);
        break;
    case Ground::HILL:
        open = draw_hill(end);
        break;
    default:  // Ground::GROVE
        open = draw_grove();
        break;
    }

    streets_.push_back({open, foot_ - 20});
}

// Steps that climb to the side wall.
std::int32_t FlyHalf::draw_stairs() {
    const std::int32_t steps = random_.between(3, 6);
    const std::int32_t tread = random_.between(30, 56);
    const std::int32_t rise = random_.between(18, 32);

    for (std::int32_t step = 0; step < steps; ++step) {
        canvas_.rect(0, plan_.floor - (step + 1) * rise, plan_.side + (steps - step) * tread, plan_.floor + 2);
    }

    return plan_.side + steps * tread;
}

std::int32_t FlyHalf::draw_town(std::int32_t end) {
    std::int32_t x = plan_.side + random_.between(20, 110);
    const std::int32_t count = random_.pick({1, 2, 2});

    for (std::int32_t number = 0; number < count; ++number) {
        const std::int32_t wide = random_.between(140, 240);
        const std::int32_t tall = random_.between(130, 250);

        if (x + wide > end - 60 || !canvas_.is_free(x - 20, plan_.floor - tall - 70, x + wide + 20, plan_.floor - 1)) {
            break;
        }

        streets_.push_back({x - 60, x});
        const BuildingPlan plan = random_.pick(
            {BuildingPlan::HOUSE, BuildingPlan::STEPPED, BuildingPlan::TOWER, BuildingPlan::SPLIT, BuildingPlan::GATE});
        pieces_.add_building(plan, {.left = x, .right = x + wide, .height = tall});
        x += wide + random_.between(80, 150);
    }

    return pieces_.buildings().empty() ? plan_.side : pieces_.buildings().back().right;
}

std::int32_t FlyHalf::draw_grove() {
    std::int32_t x = plan_.side;
    const std::int32_t trees = random_.between(2, 3);

    for (std::int32_t tree = 0; tree < trees; ++tree) {
        const std::int32_t half = random_.between(44, 76);
        const std::int32_t layers = random_.between(3, 5);
        const std::int32_t trunk = random_.between(60, 190);
        const std::int32_t at = x + random_.between(20, 70) + half;
        const std::int32_t top = plan_.floor - trunk - layers * 22;

        if (!canvas_.is_free(at - half - 14, top - 60, at + half + 14, plan_.floor - 1)) {
            break;
        }

        draw_tree(at, half, layers, trunk);
        x = at + half;
    }

    return x;
}

void FlyHalf::draw_tree(std::int32_t at, std::int32_t half, std::int32_t layers, std::int32_t trunk) {
    constexpr std::int32_t LAYER = 22;
    const std::int32_t crown = plan_.floor - trunk;
    canvas_.rect(at - 9, crown - 2, at + 9, plan_.floor + 2);

    for (std::int32_t layer = 0; layer < layers; ++layer) {
        const std::int32_t reach = half - std::abs(layer - 1) * random_.between(8, 16);
        canvas_.rect(at - reach, crown - (layer + 1) * LAYER, at + reach, crown - layer * LAYER + 1);
    }

    if (trunk > 110) {
        const std::int32_t side = random_.side();
        const std::int32_t branch = plan_.floor - trunk / 2;
        canvas_.rect(at, branch, at + side * 46, branch + 10);
        canvas_.rect(at + side * 36, branch - 14, at + side * 46, branch + 2);
    }
}

std::int32_t FlyHalf::draw_hill(std::int32_t end) {
    const std::int32_t wide = random_.between(150, 280);
    const std::int32_t tall = random_.between(50, 120);
    const std::int32_t start = plan_.side;
    const std::int32_t left = random_.between(start + 60, std::max(start + 61, end - wide - 60));
    const std::int32_t right = left + wide;
    const std::int32_t slope = random_.between(30, 70);
    const std::int32_t top = plan_.floor - tall;
    canvas_.polygon({{left, plan_.floor + 1}, {left + slope, top}, {right - slope, top}, {right, plan_.floor + 1}});

    if (tall > 74) {
        const bool from_left = random_.chance(50);
        const std::int32_t deep = random_.between(60, 100);
        const std::int32_t room = from_left ? left - 1 : right - deep;
        canvas_.rect(room, plan_.floor - 52, room + deep + 1, plan_.floor - 12, Paint::AIR);
    }

    pieces_.furnish_shelf(top, left + slope + 4, right - slope - 4);
    streets_.push_back({start, left});
    return right;
}

void FlyHalf::add_stand() {
    enum class Head : std::uint8_t {
        PLATE,
        BLOCK,
        CUP
    };
    constexpr std::int32_t TRIES = 16;
    const std::int32_t tries = random_.chance(45) ? TRIES : 0;
    const std::int32_t floor = plan_.floor;

    for (std::int32_t attempt = 0; attempt < tries; ++attempt) {
        const std::int32_t half = random_.between(8, 24);
        const std::int32_t top = floor - random_.between(150, 330);
        const std::int32_t x = random_.between(300, std::max(301, foot_ - 210));

        if (!canvas_.is_free(x - 90, top - 70, x + 90, floor - 1)) {
            continue;
        }

        canvas_.rect(x - half, top, x + half, floor + 2);
        const std::int32_t reach = random_.between(half + 14, half + 44);
        const Head head = random_.pick({Head::PLATE, Head::BLOCK, Head::CUP});
        canvas_.rect(x - reach, top, x + reach, top + (head == Head::BLOCK ? random_.between(30, 60) : 14));

        if (head == Head::CUP) {
            canvas_.rect(x - reach, top - 26, x - reach + 10, top + 4);
            canvas_.rect(x + reach - 10, top - 26, x + reach, top + 4);
        }

        std::int32_t y = top + random_.between(70, 90);
        std::int32_t side = random_.side();

        while (y < floor - 70) {
            canvas_.rect(x, y, x + side * (half + random_.between(30, 54)), y + 11);
            side = -side;
            y += random_.between(70, 100);
        }

        canvas_.rect(x - half - 12, floor - 16, x + half + 12, floor + 2);
        return;
    }
}

void FlyHalf::add_anchor(FlyAnchor anchor) {
    constexpr std::int32_t TRIES = 20;
    std::int32_t half = 28;

    if (anchor == FlyAnchor::BOWL) {
        half = 62;
    } else if (anchor == FlyAnchor::CUP) {
        half = 36;
    }

    for (std::int32_t attempt = 0; attempt < TRIES; ++attempt) {
        Point at = plan_.anchor_at;

        if (attempt > 0) {  // both halves have it in the same place when they can
            at.x += random_.between(-70, 70);
            at.y += random_.between(-80, 60);
        }

        if (canvas_.is_free(at.x - half - 60, at.y - 80, at.x + half + 60, at.y + 80)) {
            draw_anchor(anchor, at);
            return;
        }
    }
}

void FlyHalf::draw_anchor(FlyAnchor anchor, Point at) {
    const auto [x, y] = at;

    switch (anchor) {
    case FlyAnchor::BALL:
        canvas_.disc(x, y, random_.between(17, 28));
        break;
    case FlyAnchor::TILE:
        draw_tile(at);
        break;
    case FlyAnchor::DIAMOND:
        draw_diamond(at);
        break;
    case FlyAnchor::CROSS:
        draw_cross(at);
        break;
    case FlyAnchor::CUP:
        canvas_.rect(x - 34, y + 16, x + 34, y + 27);
        canvas_.rect(x - 34, y - 24, x - 24, y + 20);
        canvas_.rect(x + 24, y - 24, x + 34, y + 20);
        break;
    default:  // FlyAnchor::BOWL
        draw_bowl(at);
        break;
    }
}

void FlyHalf::draw_tile(Point at) {
    const std::int32_t size = random_.between(14, 22);
    canvas_.rect(at.x - size, at.y - size, at.x + size, at.y + size);
}

void FlyHalf::draw_diamond(Point at) {
    const std::int32_t size = random_.between(20, 30);
    canvas_.polygon({{at.x, at.y - size}, {at.x + size, at.y}, {at.x, at.y + size}, {at.x - size, at.y}});
}

void FlyHalf::draw_cross(Point at) {
    const std::int32_t size = random_.between(22, 32);
    canvas_.rect(at.x - size, at.y - 7, at.x + size, at.y + 7);
    canvas_.rect(at.x - 7, at.y - size, at.x + 7, at.y + size);
}

void FlyHalf::draw_bowl(Point at) {
    const auto [x, y] = at;
    canvas_.rect(x - 60, y, x + 60, y + 14);
    canvas_.polygon({{x - 36, y + 12}, {x + 36, y + 12}, {x + 18, y + 40}, {x - 18, y + 40}});
    const std::int32_t side = random_.side();
    canvas_.rect(x + side * 60, y - random_.between(20, 60), x + side * 48, y + 2);
}

std::int32_t FlyHalf::pillar_edge(std::int32_t y) const {
    // A slot down the middle of the pillar does not count.
    constexpr std::int32_t SLOT = 30;
    std::int32_t distance = SLOT;

    while (pillar_.at(MIDDLE - distance, y)) {
        ++distance;
    }

    return MIDDLE - distance + 1;
}

void FlyHalf::add_pillar_ledges() {
    // A room cut into less than this would cut the pillar in two.
    constexpr std::int32_t ROOM_DEPTH = 84;
    constexpr std::int32_t UPRIGHT = 3;  // how far the side may lean
    WeightedTable<SidePiece> table{{SidePiece::ALCOVE, 5}};
    table.insert(table.end(), pieces_.side_pieces().begin(), pieces_.side_pieces().end());
    std::int32_t y = plan_.top + random_.between(70, 130);

    while (y < plan_.floor - 60) {
        const std::int32_t wall = pillar_edge(y);
        const auto [nearest, furthest] = std::minmax({wall, pillar_edge(y - 40), pillar_edge(y + 14)});
        SidePiece piece = pick_weighted(random_, table);

        if (piece == SidePiece::ALCOVE && MIDDLE - wall < ROOM_DEPTH) {
            piece = SidePiece::BALCONY;
        }

        const bool added = furthest - nearest <= UPRIGHT && pieces_.add_side_piece(piece, -1, wall, y);
        y += added ? random_.between(56, 96) : 14;
    }
}

}  // namespace wh::shopper_map_generator
