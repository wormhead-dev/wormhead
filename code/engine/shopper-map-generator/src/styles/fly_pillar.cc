// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the pillars. The numbers are their own shapes and the spread of
// their sizes, in pixels.
#include <styles/fly_pillar.hh>

#include <drawing/canvas.hh>
#include <drawing/floor_divide.hh>
#include <drawing/mask.hh>
#include <drawing/openings.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

constexpr std::int32_t THOUSAND = 1000;

class PillarPainter {
public:
    PillarPainter(math::RandomSource& random, Stretch height)
        : random_(random)
        , top_(height.from)
        , floor_(height.to)
        , tall_(height.to - height.from) {}

    void draw_skyscraper();
    void draw_plates();
    // Blocks on a neck, with two horns: the shape several of the best-known
    // maps share.
    void draw_machine();
    void draw_goblet();
    void draw_rocket();
    void draw_spire();
    void draw_totem();
    // Two towers with a slot between them that leads down to the floor.
    void draw_twins();
    void draw_robot();

    [[nodiscard]] const Mask& land() const { return canvas_.land(); }

private:
    enum class TotemPart : std::uint8_t {
        OCTAGON,
        BLOCK,
        HOURGLASS,
        DISC,
        WEDGE
    };

    void draw_totem_part(TotemPart part, std::int32_t half, std::int32_t neck, Stretch rows);
    void draw_octagon(std::int32_t half, Stretch rows);

    // A box across the middle, `half` wide to each side.
    void centred(std::int32_t half, std::int32_t top, std::int32_t bottom) {
        canvas_.rect(MIDDLE - half, top, MIDDLE + half, bottom);
    }

    // The same box on both sides. Its x is the distance from the middle.
    void both(const Box& box, Paint paint = Paint::LAND) {
        canvas_.rect(MIDDLE - box.right, box.top, MIDDLE - box.left, box.bottom, paint);
        canvas_.rect(MIDDLE + box.left, box.top, MIDDLE + box.right, box.bottom, paint);
    }

    // A shape with two equal sides, given by one of them. The points' x is
    // the distance from the middle.
    void shape(const std::vector<Point>& side, Paint paint = Paint::LAND);

    math::RandomSource& random_;
    Canvas canvas_;
    std::int32_t top_;
    std::int32_t floor_;
    std::int32_t tall_;
};

void PillarPainter::shape(const std::vector<Point>& side, Paint paint) {
    std::vector<Point> points;
    points.reserve(2 * side.size());

    for (const Point& point : side) {
        points.push_back({MIDDLE + point.x, point.y});
    }

    for (const Point& point : side | std::views::reverse) {
        points.push_back({MIDDLE - point.x, point.y});
    }

    canvas_.polygon(points, paint);
}

void PillarPainter::draw_skyscraper() {
    std::int32_t half = random_.between(100, 150);
    const std::int32_t spire = random_.between(50, 90);
    const std::int32_t body = tall_ - spire;
    // How far up each of the three parts ends, in thousandths of the body.
    const std::int32_t first = random_.between(180, 300);
    const std::int32_t second = random_.between(550, 720);
    std::int32_t low = floor_ + 2;

    for (const std::int32_t share : {first, second, THOUSAND}) {
        const std::int32_t high = floor_ - body * share / THOUSAND;
        centred(half, high, low);

        if (random_.chance(60)) {
            both({half - random_.between(12, 20), high - 14, half, high + 2});
        }

        half = std::max(40, half * random_.between(600, 800) / THOUSAND);
        low = high;
    }

    centred(24, top_ + spire - 22, top_ + spire + 2);
    centred(5, top_, top_ + spire);
}

void PillarPainter::draw_plates() {
    const std::int32_t stem = random_.between(24, 40);
    const std::int32_t count = random_.between(5, 7);
    centred(stem, top_ + 14, floor_ + 2);
    centred(stem / 2, top_, top_ + 20);
    std::int32_t lowest = random_.between(150, 210);
    std::int32_t highest = random_.between(58, 80);

    if (random_.chance(30)) {  // a tree that opens towards the top
        const std::int32_t wide = lowest;
        lowest = highest + 20;
        highest = wide - 40;
    }

    const std::int32_t thick = random_.between(22, 36);

    for (std::int32_t plate = 0; plate < count; ++plate) {
        const std::int32_t half =
            highest + static_cast<std::int32_t>(floor_divide(std::int64_t{lowest - highest} * plate, count - 1));
        const std::int32_t y = top_ + 40 + plate * (tall_ - 60) / count;
        centred(half, y, y + thick);

        if (random_.chance(50)) {
            both({half - 10, y - 12, half, y + 2});
        }
    }
}

void PillarPainter::draw_machine() {
    const std::int32_t neck = random_.between(22, 34);
    centred(neck, top_ + 60, floor_ + 2);
    const std::int32_t foot = random_.between(110, 160);
    const std::int32_t foot_top = floor_ - tall_ / 5;
    shape({{foot - 40, foot_top}, {foot, foot_top + 40}, {foot, floor_ + 2}});

    // The chest, with a room in each side.
    const std::int32_t chest = top_ + tall_ * random_.between(360, 440) / THOUSAND;
    const std::int32_t wide = random_.between(96, 140);
    const std::int32_t high = random_.between(90, 130);
    centred(wide, chest, chest + high);
    both({wide - 34, chest + 26, wide + 1, chest + high - 26}, Paint::AIR);
    both({wide - 9, chest + high - 44, wide, chest + high});
    const std::int32_t arms = chest + high + random_.between(34, 52);

    if (arms < foot_top - 60) {
        centred(wide + 24, arms, arms + 20);
        both({wide + 10, arms - 22, wide + 24, arms + 2});
    }

    const std::int32_t head = top_ + random_.between(56, 90);
    const std::int32_t horn = random_.between(66, 100);
    shape({{horn, head}, {horn, head + 26}, {neck, head + 60}});
    both({horn - 24, top_, horn, head + 4});

    if (random_.chance(50)) {
        centred(8, top_ + 20, head + 2);
    }
}

void PillarPainter::draw_goblet() {
    const std::int32_t cup = random_.between(200, 290);
    const std::int32_t half = random_.between(110, 165);
    const std::int32_t stem = random_.between(14, 24);
    shape({{half, top_}, {half, top_ + 34}, {half - 30, top_ + cup * 2 / 3}, {stem, top_ + cup}});
    // The bowl is hollow and open to the sky.
    const std::int32_t deep = random_.between(44, 80);
    shape({{half - 22, top_ - 1}, {half - 40, top_ + deep}}, Paint::AIR);
    centred(stem, top_ + cup - 4, floor_ + 2);
    const std::int32_t knot = top_ + cup + (tall_ - cup) / 3;
    centred(stem + 34, knot, knot + 22);

    for (std::int32_t step = 0; step < 3; ++step) {
        centred(60 + 32 * step, floor_ - (3 - step) * 20, floor_ + 2);
    }

    if (random_.chance(60)) {  // handles
        both({half - 10, top_ + 44, half + 40, top_ + 58});
        both({half + 26, top_ + 44, half + 40, top_ + 110});
    }
}

void PillarPainter::draw_rocket() {
    const std::int32_t half = random_.between(56, 80);
    const std::int32_t nose = random_.between(110, 160);
    const std::int32_t tail = floor_ - random_.between(56, 80);
    shape({{6, top_}, {half / 2 + 8, top_ + nose / 2}, {half, top_ + nose}, {half, tail - 50}, {half - 24, tail}});
    const std::int32_t fin = random_.between(70, 110);
    const std::int32_t rise = random_.between(110, 160);

    for (const std::int32_t side : {-1, 1}) {
        canvas_.polygon({{MIDDLE + side * (half - 4), tail - rise},
                         {MIDDLE + side * (half + fin), tail - rise / 3},
                         {MIDDLE + side * (half + fin), floor_ + 1},
                         {MIDDLE + side * (half + fin - 20), floor_ + 1},
                         {MIDDLE + side * (half - 4), tail - 30}});
    }

    centred(14, tail - 4, floor_ + 2);
    both({half - 2, top_ + nose, half + 12, top_ + nose + 14});

    // Portholes, barred so that nothing can end up inside.
    for (const std::int32_t y : {top_ + nose + 40, top_ + nose + 130}) {
        both({2, y, 17, y + 14}, Paint::AIR);
        both({2, y + 18, 17, y + 32}, Paint::AIR);
    }
}

void PillarPainter::draw_spire() {
    const std::int32_t base = random_.between(120, 185);
    const std::int32_t tip = random_.between(5, 14);
    const std::int32_t waist = base * random_.between(350, 650) / THOUSAND;
    const std::int32_t bend = top_ + tall_ * 3 / 5;
    shape({{tip, top_}, {waist, bend}, {base, floor_ + 2}});
    std::int32_t y = top_ + random_.between(110, 150);

    while (y < floor_ - 70) {  // walks round the slope
        const std::int32_t half = y < bend ? tip + (waist - tip) * (y - top_) / (bend - top_)
                                           : waist + (base - waist) * (y - bend) / (floor_ - bend);
        centred(half + random_.pick({12, 26, 40}), y, y + 14);
        y += random_.between(76, 110);
    }
}

void PillarPainter::draw_totem() {
    std::vector<TotemPart> kinds{TotemPart::OCTAGON, TotemPart::BLOCK, TotemPart::HOURGLASS, TotemPart::DISC,
                                 TotemPart::WEDGE};
    random_.shuffle(kinds);
    const std::int32_t parts = random_.pick({3, 3, 4});
    const std::int32_t neck = random_.between(16, 28);
    centred(neck, top_ + 30, floor_ + 2);
    const std::int32_t step = tall_ / parts;

    for (std::int32_t part = 0; part < parts; ++part) {
        const std::int32_t half = random_.between(64, 128);
        const std::int32_t y = top_ + part * step;
        const std::int32_t high = step - random_.between(24, 44);
        // The lowest one stands on the floor.
        const std::int32_t bottom = part == parts - 1 ? floor_ + 2 : y + high;
        draw_totem_part(kinds[static_cast<std::size_t>(part)], half, neck, {y, bottom});
    }
}

void PillarPainter::draw_totem_part(TotemPart part, std::int32_t half, std::int32_t neck, Stretch rows) {
    const auto [y, bottom] = rows;
    const std::int32_t high = bottom - y;
    const std::int32_t middle = y + high / 2;

    switch (part) {
    case TotemPart::OCTAGON:
        draw_octagon(half, rows);
        break;
    case TotemPart::BLOCK:
        centred(half, y, bottom);
        both({half - 30, middle - 20, half + 1, middle + 20}, Paint::AIR);
        break;
    case TotemPart::HOURGLASS:
        shape({{half, y}, {half, y + 18}, {neck, middle}, {half, bottom - 18}, {half, bottom}});
        break;
    case TotemPart::DISC:
        canvas_.disc(MIDDLE, middle, std::min(half, high / 2));
        centred(neck, middle, bottom + 40);
        break;
    default:  // TotemPart::WEDGE
        shape({{half / 3, y}, {half, bottom - 24}, {half, bottom}});
        break;
    }
}

void PillarPainter::draw_octagon(std::int32_t half, Stretch rows) {
    const std::int32_t cut = std::min(half, rows.to - rows.from) / 3;
    shape({{half - cut, rows.from}, {half, rows.from + cut}, {half, rows.to - cut}, {half - cut, rows.to}});
}

void PillarPainter::draw_twins() {
    const std::int32_t slot = random_.between(9, 12);
    const std::int32_t body = random_.between(56, 86);
    const std::int32_t flare = random_.between(110, 170);
    const std::int32_t bend = top_ + random_.between(150, 240);
    shape({{flare, top_}, {flare + 6, top_ + 50}, {body, bend}, {body, floor_ + 2}});
    // The V between the two tips.
    const std::int32_t gap = flare - random_.between(38, 60);
    shape({{gap, top_ - 1}, {slot, bend - 24}}, Paint::AIR);
    canvas_.rect(MIDDLE - slot, bend - 26, MIDDLE + slot, floor_ - 18, Paint::AIR);
    const std::int32_t foot = random_.between(100, 150);
    centred(foot, floor_ - 18, floor_ + 2);
    both({body - 4, floor_ - 54, foot - 24, floor_});
}

void PillarPainter::draw_robot() {
    const std::int32_t head = random_.between(44, 64);
    const std::int32_t chest = random_.between(84, 120);
    const std::int32_t leg = random_.between(30, 44);
    const std::int32_t chin = top_ + 36 + tall_ * 15 / 100;
    centred(4, top_, top_ + 40);
    centred(14, top_, top_ + 10);
    centred(head, top_ + 36, chin);
    centred(18, chin - 2, chin + 26);
    const std::int32_t shoulders = chin + 24;
    const std::int32_t waist = shoulders + tall_ * 32 / 100;
    centred(chest, shoulders, waist);
    both({chest - 2, shoulders + 8, chest + random_.between(36, 60), shoulders + 34});
    const std::int32_t hand = chest + 36;
    both({hand - 14, shoulders + 8, hand + 4, shoulders + random_.between(90, 140)});
    both({12, waist - 2, 12 + leg * 2, floor_ + 2});
    both({12, floor_ - 26, 44 + leg * 2, floor_ + 2});
    centred(14, waist - 1, waist + 30);
}

}  // namespace

Mask draw_fly_pillar(math::RandomSource& random, FlyPillar pillar, Stretch height) {
    PillarPainter painter(random, height);

    switch (pillar) {
    case FlyPillar::SKYSCRAPER:
        painter.draw_skyscraper();
        break;
    case FlyPillar::PLATES:
        painter.draw_plates();
        break;
    case FlyPillar::MACHINE:
        painter.draw_machine();
        break;
    case FlyPillar::GOBLET:
        painter.draw_goblet();
        break;
    case FlyPillar::ROCKET:
        painter.draw_rocket();
        break;
    case FlyPillar::SPIRE:
        painter.draw_spire();
        break;
    case FlyPillar::TOTEM:
        painter.draw_totem();
        break;
    case FlyPillar::TWINS:
        painter.draw_twins();
        break;
    default:  // FlyPillar::ROBOT
        painter.draw_robot();
        break;
    }

    return painter.land();
}

}  // namespace wh::shopper_map_generator
