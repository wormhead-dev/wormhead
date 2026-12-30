// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a city's buildings: the eight plans, then the walls' texture, the
// rooms and windows cut into them and the pieces that grow from them. The
// numbers are the buildings' own shapes and the spread of their sizes, in
// pixels.
#include <drawing/canvas.hh>
#include <drawing/weighted.hh>
#include <styles/city_pieces.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// Buildings line up on a grid this wide, so that their edges stay clean.
constexpr std::int32_t GRID = 4;

constexpr std::int32_t THOUSAND = 1000;

std::int32_t on_grid(std::int32_t value) { return value / GRID * GRID; }

}  // namespace

void CityPieces::add_building(BuildingPlan plan, const BuildingSite& site) {
    Building building;
    building.left = site.leans_on == LeansOn::LEFT_WALL ? frame_.left - 2 : on_grid(site.left);
    building.right = site.leans_on == LeansOn::RIGHT_WALL ? frame_.right + 2 : on_grid(site.right);
    building.top = on_grid(frame_.floor - site.height);
    draw_plan(plan, building, site.leans_on);
    texture_walls(building);
    hollow_rooms(building);
    cut_windows(building);
    add_side_pieces(building);
    add_roof_pieces(building);
    buildings_.push_back(std::move(building));
}

void CityPieces::draw_plan(BuildingPlan plan, Building& building, LeansOn leans_on) {
    switch (plan) {
    case BuildingPlan::STEPPED:
        draw_stepped(building);
        break;
    case BuildingPlan::OVERHANG:
        draw_overhang(building, leans_on);
        break;
    case BuildingPlan::TOWER:
        draw_tower(building);
        break;
    case BuildingPlan::GATE:
        draw_gate(building, leans_on);
        break;
    case BuildingPlan::SPLIT:
        draw_split(building);
        break;
    case BuildingPlan::HOUSE:
        draw_house(building);
        break;
    case BuildingPlan::TERRACE:
        draw_terrace(building, leans_on);
        break;
    default:  // BuildingPlan::FACTORY
        draw_factory(building);
        break;
    }
}

void CityPieces::add_tier(Building& building, const Box& tier, Corners corners) {
    canvas_.rect(tier.left, tier.top, tier.right, tier.bottom);
    building.tiers.push_back(tier);
    const bool cut =
        corners == Corners::AS_THE_CITY && (corner_ == Corner::CUT || (corner_ == Corner::MIXED && random_.chance(40)));

    if (!cut || tier.right - tier.left <= 90 || tier.bottom - tier.top <= 50) {
        return;
    }

    const std::int32_t size = GRID * random_.between(4, 9);
    const std::int32_t above = tier.top - 1;

    if (random_.chance(60)) {
        canvas_.polygon({{tier.left - 1, above}, {tier.left + size, above}, {tier.left - 1, tier.top + size}},
                        Paint::AIR);
    }

    if (random_.chance(60)) {
        canvas_.polygon({{tier.right, above}, {tier.right - 1 - size, above}, {tier.right, tier.top + size}},
                        Paint::AIR);
    }
}

void CityPieces::draw_stepped(Building& building) {
    const std::int32_t steps = building.right - building.left > 200 ? random_.between(2, 3) : 2;
    const std::int32_t height = base() - building.top;
    std::vector<std::int32_t> parts(static_cast<std::size_t>(steps));

    for (std::int32_t& part : parts) {
        part = random_.between(700, 1400);
    }

    // Always far more than 1, which clang-tidy cannot tell.
    const std::int32_t all = std::max(1, std::accumulate(parts.begin(), parts.end(), 0));
    Box tier{building.left, building.top, building.right, base()};

    for (std::int32_t step = 0; step < steps; ++step) {
        // The last step reaches the building's top.
        tier.top =
            step == steps - 1 ? building.top : tier.bottom - height * parts[static_cast<std::size_t>(step)] / all;
        add_tier(building, tier);
        tier.bottom = tier.top + 1;
        const std::int32_t shrink = random_.between(40, std::max(44, (tier.right - tier.left) / 3));

        switch (random_.pick({LeansOn::RIGHT_WALL, LeansOn::LEFT_WALL, LeansOn::NOTHING})) {
        case LeansOn::RIGHT_WALL:
            tier.left += shrink;
            break;
        case LeansOn::LEFT_WALL:
            tier.right -= shrink;
            break;
        default:  // LeansOn::NOTHING
            tier.left += shrink / 2 + 10;
            tier.right -= shrink / 2 + 10;
            break;
        }

        if (tier.right - tier.left < 90) {
            const std::int32_t middle = (tier.left + tier.right) / 2;
            tier.left = middle - 45;
            tier.right = middle + 45;
        }
    }
}

void CityPieces::draw_overhang(Building& building, LeansOn leans_on) {
    const std::int32_t left = building.left;
    const std::int32_t right = building.right;
    const std::int32_t top = building.top;
    const std::int32_t trunk = std::max(80, (right - left) * random_.between(420, 600) / THOUSAND);
    std::int32_t trunk_left = left;

    if (leans_on == LeansOn::RIGHT_WALL) {
        trunk_left = right - trunk;
    } else if (leans_on == LeansOn::NOTHING) {
        trunk_left = left + random_.between(0, right - left - trunk);
    }

    const std::int32_t neck = top + (base() - top) * random_.between(380, 550) / THOUSAND;
    const std::int32_t foot = base() - random_.between(50, 90);
    const std::int32_t foot_left = left + (leans_on == LeansOn::LEFT_WALL ? 0 : random_.between(0, 30));
    const std::int32_t foot_right = right - (leans_on == LeansOn::RIGHT_WALL ? 0 : random_.between(0, 30));
    add_tier(building, {foot_left, foot, foot_right, base()});
    add_tier(building, {trunk_left, neck - 2, trunk_left + trunk, foot + 2}, Corners::SQUARE);
    add_tier(building, {left, top, right, neck});
}

void CityPieces::draw_tower(Building& building) {
    add_tier(building, {building.left, building.top, building.right, base()}, Corners::SQUARE);
    const std::int32_t wide = random_.between(60, 90);
    const std::int32_t left = random_.between(building.left + 10, building.right - 10 - wide);
    const std::int32_t top = building.top - random_.between(34, 60);
    add_tier(building, {left, top, left + wide, building.top + 2});
}

void CityPieces::draw_gate(Building& building, LeansOn leans_on) {
    add_tier(building, {building.left, building.top, building.right, base()});
    const std::int32_t deep = std::min((building.right - building.left) / 2, random_.between(84, 150));
    const std::int32_t top = frame_.floor - random_.between(78, 120);
    bool left = leans_on == LeansOn::RIGHT_WALL;

    if (leans_on == LeansOn::NOTHING) {
        left = random_.pick({true, false});
    }

    const std::int32_t gate = left ? building.left - 1 : building.right - deep + 1;
    canvas_.rect(gate, top, gate + deep, frame_.floor, Paint::AIR);

    if (random_.chance(60)) {  // a lip hanging at the open side
        const std::int32_t lip = left ? building.left : building.right - 10;
        canvas_.rect(lip, top - 2, lip + 10, top + 22);
    }
}

void CityPieces::draw_split(Building& building) {
    const std::int32_t lower = building.top + random_.between(50, 130);
    const std::int32_t at = building.left + (building.right - building.left) * random_.between(380, 620) / THOUSAND;
    const bool left_high = random_.chance(50);
    add_tier(building, {building.left, left_high ? building.top : lower, at, base()});
    add_tier(building, {at, left_high ? lower : building.top, building.right, base()});
    cut_alley(at, building);
}

void CityPieces::cut_alley(std::int32_t at, const Building& building) {
    const std::int32_t half = random_.between(26, 34) / 2;
    const std::int32_t slant = random_.pick({0, 0, 1, -1});
    const std::int32_t lean = slant * std::min((building.right - building.left) / 3, random_.between(60, 120));
    const std::int32_t above = building.top - 80;
    const std::int32_t below = frame_.floor - 1;
    canvas_.polygon(
        {{at - half + lean, above}, {at + half + lean, above}, {at + half - lean, below}, {at - half - lean, below}},
        Paint::AIR);
    canvas_.rect(frame_.left, frame_.floor, frame_.right, frame_.floor + 1);
}

// Every floor sticks out as a walk with its own cover.
void CityPieces::draw_terrace(Building& building, LeansOn leans_on) {
    const std::int32_t height = base() - building.top;
    const std::int32_t floors = std::max(2, height / random_.between(92, 120));
    const std::int32_t deep = random_.between(26, 44);
    const bool left_open = leans_on != LeansOn::LEFT_WALL;
    const bool right_open = leans_on != LeansOn::RIGHT_WALL;
    add_tier(building,
             {building.left + (left_open ? deep : 0), building.top, building.right - (right_open ? deep : 0), base()},
             Corners::SQUARE);

    for (std::int32_t floor = 0; floor < floors; ++floor) {
        const std::int32_t y = building.top + floor * (height / floors);
        canvas_.rect(building.left, y, building.right, y + 12);
        // The top floor's cover hangs down, the others' stands up.
        const std::int32_t top = floor == 0 ? y : y - 14;
        const std::int32_t bottom = floor == 0 ? y + 28 : y + 12;

        if (left_open && random_.chance(60)) {
            canvas_.rect(building.left, top, building.left + 8, bottom);
        }

        if (right_open && random_.chance(60)) {
            canvas_.rect(building.right - 8, top, building.right, bottom);
        }
    }
}

// A low hall with a saw-tooth roof and a chimney.
void CityPieces::draw_factory(Building& building) {
    building.top = std::max(building.top, base() - random_.between(200, 260));
    const std::int32_t top = building.top;
    add_tier(building, {building.left, top, building.right, base()}, Corners::SQUARE);
    const std::int32_t wide = building.right - building.left;
    const std::int32_t teeth = std::max(2, wide / 90);
    const std::int32_t size = (wide - 70) / teeth;
    const bool stack_left = random_.chance(50);
    std::int32_t tooth = stack_left ? building.left + 70 : building.left;

    for (std::int32_t count = 0; count < teeth; ++count) {
        canvas_.polygon({{tooth, top + 1}, {tooth, top - 40}, {tooth + size - 1, top + 1}});
        tooth += size;
    }

    const std::int32_t stack = stack_left ? building.left + 12 : building.right - 50;
    const std::int32_t tall = random_.between(110, 190);
    canvas_.rect(stack, top - tall, stack + 38, top + 2);
    canvas_.rect(stack - 7, top - tall - 10, stack + 45, top - tall + 6);
}

// A gable roof with a flat ridge.
void CityPieces::draw_house(Building& building) {
    const std::int32_t wide = building.right - building.left;
    const std::int32_t top = building.top;
    const std::int32_t eaves = top + std::clamp(wide * 28 / 100, 50, 110);
    add_tier(building, {building.left, eaves, building.right, base()}, Corners::SQUARE);
    const std::int32_t peak = (building.left + building.right) / 2;
    const std::int32_t half = std::max(20, wide / 10);
    canvas_.polygon(
        {{building.left + 18, eaves}, {peak - half, top}, {peak + half, top}, {building.right - 18, eaves}});
    building.tiers.push_back({peak - half, top, peak + half, eaves});
}

void CityPieces::texture_walls(const Building& building) {
    if (edge_ == Edge::PLAIN) {
        return;
    }

    for (const Box& tier : building.tiers) {
        const std::int32_t bottom = std::min(tier.bottom, frame_.floor) - 24;

        for (std::int32_t y = tier.top + 40; y < bottom; y += edge_ == Edge::BRICK ? 16 : 28) {
            add_ribs_or_bricks(tier, y);
        }
    }
}

void CityPieces::add_ribs_or_bricks(const Box& tier, std::int32_t y) {
    const bool brick = edge_ == Edge::BRICK;
    const std::int32_t deep = brick ? 4 : 5;
    const std::int32_t tall = brick ? 8 : 6;

    for (const bool left : {true, false}) {
        const std::int32_t inside = left ? tier.left : tier.right - deep;
        const std::int32_t outside = left ? tier.left - 6 : tier.right + 1;

        if (!canvas_.is_free(outside, y, outside + 5, y + tall) ||
            !canvas_.is_filled(inside, y - 4, inside + deep, y + tall + 4)) {
            continue;
        }

        if (brick) {
            canvas_.rect(inside, y, inside + deep, y + tall, Paint::AIR);
        } else {
            const std::int32_t rib = left ? tier.left - deep : tier.right;
            canvas_.rect(rib, y, rib + deep, y + tall);
        }
    }
}

void CityPieces::hollow_rooms(const Building& building) {
    constexpr std::int32_t WALL = 12;

    for (const Box& tier : building.tiers) {
        const std::int32_t bottom = std::min(tier.bottom, frame_.floor);
        const std::int32_t inside = tier.right - tier.left;

        if (inside < 130 || bottom - tier.top < 110 || !random_.chance(60)) {
            continue;
        }

        const std::int32_t wide = random_.between(80, std::min(170, inside - 44));
        const std::int32_t tall = random_.between(46, std::min(72, bottom - tier.top - 54));
        const std::int32_t top = random_.between(tier.top + 26, bottom - tall - 24);
        const bool door_left = random_.side() < 0;
        const std::int32_t left = door_left ? tier.left + WALL : tier.right - WALL - wide;
        const std::int32_t right = left + wide;
        const std::int32_t outside = door_left ? tier.left - 70 : tier.right + 6;

        if (!canvas_.is_filled(left - (door_left ? WALL - 6 : 16), top - 14, right + (door_left ? 16 : WALL - 6),
                               top + tall + 14) ||
            !canvas_.is_free(outside, top - 10, outside + 64, top + tall + 10)) {
            continue;
        }

        canvas_.rect(left, top, right, top + tall, Paint::AIR);
        const std::int32_t door = random_.between(30, 38);
        const std::int32_t sill = random_.pick({0, 0, 10, tall - door});
        const std::int32_t step = top + tall - std::clamp(sill, 0, tall - door);
        const std::int32_t passage = door_left ? left - WALL - 6 : right;
        canvas_.rect(passage, step - door, passage + WALL + 6, step, Paint::AIR);

        if (wide > 120 && random_.chance(60)) {  // a shelf at the back
            const std::int32_t shelf = door_left ? right - 34 : left;
            canvas_.rect(shelf, top + tall / 2, shelf + 34, top + tall / 2 + 6);
        }
    }
}

void CityPieces::cut_windows(const Building& building) {
    constexpr std::int32_t BAR = 4;
    const std::int32_t size = window_size_;
    const std::int32_t pane = (size - BAR) / 2;
    const std::int32_t across = size + random_.between(24, 40);
    const std::int32_t down = size + random_.between(28, 44);

    for (const Box& tier : building.tiers) {
        const std::int32_t wide = tier.right - tier.left;
        const std::int32_t columns = std::max(0, (wide - 36) / across);
        const std::int32_t rows = std::max(0, (std::min(tier.bottom, frame_.floor) - tier.top - 40) / down);
        const std::int32_t start = tier.left + (wide - (columns * across - (across - size))) / 2;

        for (std::int32_t column = 0; column < columns; ++column) {
            for (std::int32_t row = 0; row < rows; ++row) {
                const std::int32_t x = start + column * across;
                const std::int32_t y = tier.top + 26 + row * down;

                if (!random_.chance(45) || !canvas_.is_filled(x - 10, y - 10, x + size + 10, y + size + 10)) {
                    continue;
                }

                for (const std::int32_t pane_x : {x, x + pane + BAR}) {
                    for (const std::int32_t pane_y : {y, y + pane + BAR}) {
                        canvas_.rect(pane_x, pane_y, pane_x + pane, pane_y + pane, Paint::AIR);
                    }
                }
            }
        }
    }
}

void CityPieces::add_side_pieces(const Building& building) {
    for (const Box& tier : building.tiers) {
        const std::int32_t bottom = std::min(tier.bottom, frame_.floor) - 46;

        for (const std::int32_t side : {-1, 1}) {
            const std::int32_t wall = side < 0 ? tier.left : tier.right;
            std::int32_t y = tier.top + random_.between(34, 70);

            while (y < bottom) {
                const SidePiece piece = pick_weighted(random_, side_pieces_);
                y += add_side_piece(piece, side, wall, y) ? random_.between(52, 82) : 18;
            }
        }
    }
}

void CityPieces::add_roof_pieces(const Building& building) {
    for (const Box& tier : building.tiers) {
        const std::int32_t y = tier.top;
        std::int32_t x = tier.left + random_.between(8, 24);

        // A low wall on the edge.
        if (tier.right - tier.left > 130 && random_.chance(45) &&
            canvas_.is_free(tier.left, y - 60, tier.left + 9, y - 1) &&
            canvas_.is_filled(tier.left, y + 1, tier.left + 8, y + 8)) {
            canvas_.rect(tier.left, y - random_.between(10, 18), tier.left + 8, y + 2);
        }

        while (x < tier.right - 20) {
            const std::int32_t wide = add_roof_piece(pick_weighted(random_, roof_pieces_), x, y, tier.right);
            x += wide != 0 ? wide + random_.between(26, 56) : 16;
        }
    }
}

}  // namespace wh::shopper_map_generator
