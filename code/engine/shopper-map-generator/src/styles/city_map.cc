// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a City map's frame, spreads its buildings over the ground and ties
// them together with bridges, annexes and things in the air.
#include <styles/city_map.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <measures/land_regions.hh>
#include <styles/city_pieces.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

enum class Skyline : std::uint8_t {
    DOWNTOWN,  // one tall building among lower ones
    TOWERS,    // tall ones, with at most one low
    VILLAGE,   // many low ones
    CANYON,    // a tall one on each side wall, a low one between
};

enum class SkyPiece : std::uint8_t {
    BLIMP,
    SAUCER,
    BANNER,
    LIFT,
};

constexpr std::int32_t THOUSAND = 1000;
// A building lower than this has no room for the plans with rooms to walk in.
constexpr std::int32_t LOW_BUILDING = 230;

bool suits_low_building(BuildingPlan plan) {
    return plan == BuildingPlan::HOUSE || plan == BuildingPlan::STEPPED || plan == BuildingPlan::TOWER ||
           plan == BuildingPlan::FACTORY;
}

class CityMap {
public:
    explicit CityMap(math::RandomSource random) : random_(random), pieces_(random_, canvas_) {}

    CityMap(const CityMap&) = delete;
    CityMap& operator=(const CityMap&) = delete;

    Mask draw() {
        draw_frame();
        place_buildings();
        pieces_.furnish_streets(streets_);
        pieces_.hang_from_roof();
        pieces_.grow_from_wall(1, random_.between(70, 150), WALL_GAP);
        pieces_.grow_from_wall(-1, random_.between(70, 150), WALL_GAP);
        build_bridges();
        build_annexes();
        fill_sky();
        return canvas_.land();
    }

private:
    static constexpr Stretch WALL_GAP{46, 90};

    void draw_frame();
    void place_buildings();
    [[nodiscard]] std::int32_t building_count();
    [[nodiscard]] std::int32_t building_height(std::int32_t number, std::int32_t count, std::int32_t tallest);
    [[nodiscard]] BuildingPlan take_plan(std::vector<BuildingPlan>& plans, bool low);
    // Shares of a length, none much larger than another.
    [[nodiscard]] std::vector<std::int32_t> split(std::int32_t length, std::int32_t parts);

    // Walks that reach out of one building towards the next and never close
    // the street between them.
    void build_bridges();
    // Blocks beside a building, a worm's squeeze away from it.
    void build_annexes();
    void fill_sky();
    void draw_sky_piece(SkyPiece piece, std::int32_t x, std::int32_t y);

    math::RandomSource random_;
    Canvas canvas_;
    CityPieces pieces_;
    CityFrame frame_;
    Skyline skyline_ = Skyline::DOWNTOWN;
    std::vector<Stretch> streets_;
};

void CityMap::draw_frame() {
    frame_.roof = random_.between(8, 14);
    frame_.floor = MAP_HEIGHT - random_.between(10, 16);
    frame_.left = random_.between(8, 14);
    frame_.right = MAP_WIDTH - random_.between(8, 14);
    pieces_.set_frame(frame_);
    canvas_.rect(0, 0, MAP_WIDTH, frame_.roof);
    canvas_.rect(0, frame_.floor, MAP_WIDTH, MAP_HEIGHT);
    canvas_.rect(0, 0, frame_.left, MAP_HEIGHT);
    canvas_.rect(frame_.right, 0, MAP_WIDTH, MAP_HEIGHT);
    const std::int32_t roof_gaps = random_.pick({0, 1, 1, 2, 3});

    for (const Stretch& gap : gaps_in(random_, {0, MAP_WIDTH}, {roof_gaps, 46, 120, 170})) {
        canvas_.rect(gap.from, 0, gap.to, frame_.roof, Paint::AIR);
    }

    for (const Stretch& wall : {Stretch{0, frame_.left}, Stretch{frame_.right, MAP_WIDTH}}) {
        const std::int32_t wall_gaps = random_.pick({0, 1, 1, 2});

        for (const Stretch& gap : gaps_in(random_, {60, MAP_HEIGHT - 60}, {wall_gaps, 36, 48, 60})) {
            canvas_.rect(wall.from, gap.from, wall.to, gap.to, Paint::AIR);
        }
    }
}

std::int32_t CityMap::building_count() {
    switch (skyline_) {
    case Skyline::DOWNTOWN:
        return random_.pick({3, 3, 4});
    case Skyline::TOWERS:
        return random_.pick({2, 3});
    case Skyline::VILLAGE:
        return random_.pick({4, 5});
    default:  // Skyline::CANYON
        break;
    }

    return 3;
}

std::int32_t CityMap::building_height(std::int32_t number, std::int32_t count, std::int32_t tallest) {
    switch (skyline_) {
    case Skyline::DOWNTOWN:
        return number == tallest ? random_.between(350, 455) : random_.between(190, 390);
    case Skyline::TOWERS:
        return number != tallest || count == 2 ? random_.between(390, 470) : random_.between(150, 240);
    case Skyline::VILLAGE:
        return number == tallest ? random_.between(270, 340) : random_.between(140, 250);
    default:  // Skyline::CANYON
        break;
    }

    return number == 1 ? random_.between(150, 260) : random_.between(380, 460);
}

BuildingPlan CityMap::take_plan(std::vector<BuildingPlan>& plans, bool low) {
    const auto suits = [&](BuildingPlan plan) { return !low || suits_low_building(plan); };

    if (std::ranges::none_of(plans, suits)) {
        plans.insert(plans.end(), {BuildingPlan::HOUSE, BuildingPlan::STEPPED, BuildingPlan::TOWER});
    }

    const auto found = std::ranges::find_if(plans, suits);
    const BuildingPlan plan = *found;
    plans.erase(found);
    return plan;
}

std::vector<std::int32_t> CityMap::split(std::int32_t length, std::int32_t parts) {
    std::vector<std::int32_t> shares(static_cast<std::size_t>(parts));

    for (std::int32_t& share : shares) {
        share = random_.between(700, 1400);
    }

    const std::int32_t all = std::accumulate(shares.begin(), shares.end(), 0);

    for (std::int32_t& share : shares) {
        share = length * share / all;
    }

    return shares;
}

void CityMap::place_buildings() {
    skyline_ = pick_weighted<Skyline>(
        random_, {{Skyline::DOWNTOWN, 4}, {Skyline::TOWERS, 3}, {Skyline::VILLAGE, 3}, {Skyline::CANYON, 3}});
    const bool canyon = skyline_ == Skyline::CANYON;
    const std::int32_t count = building_count();
    const std::int32_t room = frame_.right - frame_.left;
    const bool drawn_left = random_.chance(25);
    const bool drawn_right = random_.chance(25);
    const bool lean_left = canyon || drawn_left;
    const bool lean_right = canyon || drawn_right;

    // How much of the ground is built on, in thousandths.
    Stretch built{420, 540};

    if (skyline_ == Skyline::TOWERS) {
        built = {360, 440};
    } else if (skyline_ == Skyline::VILLAGE) {
        built = {500, 580};
    }

    std::vector<std::int32_t> widths = split(room * random_.between(built.from, built.to) / THOUSAND, count);
    std::ranges::transform(widths, widths.begin(), [](std::int32_t wide) { return std::clamp(wide, 150, 400); });
    const std::int32_t widest_leaning = canyon ? 260 : 300;

    if (lean_left) {
        widths.front() = std::min(widths.front(), widest_leaning);
    }

    if (lean_right) {
        widths.back() = std::min(widths.back(), widest_leaning);
    }

    const std::int32_t street_count = count + 1 - (lean_left ? 1 : 0) - (lean_right ? 1 : 0);
    std::vector<std::int32_t> gaps = split(room - std::accumulate(widths.begin(), widths.end(), 0), street_count);
    std::vector<BuildingPlan> plans{BuildingPlan::STEPPED, BuildingPlan::OVERHANG, BuildingPlan::TOWER,
                                    BuildingPlan::GATE,    BuildingPlan::SPLIT,    BuildingPlan::HOUSE,
                                    BuildingPlan::TERRACE, BuildingPlan::FACTORY};
    random_.shuffle(plans);
    const std::int32_t tallest = random_.between(0, count - 1);
    std::int32_t x = frame_.left;

    for (std::int32_t number = 0; number < count; ++number) {
        LeansOn leans_on = LeansOn::NOTHING;

        if (number == 0 && lean_left) {
            leans_on = LeansOn::LEFT_WALL;
        } else {
            streets_.push_back({x, x + gaps.back()});
            x += gaps.back();
            gaps.pop_back();
        }

        const std::int32_t wide = widths[static_cast<std::size_t>(number)];

        if (number == count - 1 && lean_right) {
            leans_on = LeansOn::RIGHT_WALL;
            x = frame_.right - wide;
        }

        std::int32_t height = building_height(number, count, tallest);

        if (!canyon && leans_on != LeansOn::NOTHING) {
            height = std::min(height, random_.between(280, 370));
        }

        const BuildingPlan plan = take_plan(plans, height < LOW_BUILDING);
        pieces_.add_building(plan, {.left = x, .right = x + wide, .height = height, .leans_on = leans_on});
        x += wide;
    }

    if (!gaps.empty()) {
        streets_.push_back({x, frame_.right});
    }
}

void CityMap::build_bridges() {
    constexpr std::int32_t TRIES = 8;
    const std::vector<Building>& buildings = pieces_.buildings();
    const std::int32_t lowest = frame_.floor - 130;

    for (std::size_t number = 1; number < buildings.size(); ++number) {
        const Building& left = buildings[number - 1];
        const Building& right = buildings[number];

        if (!random_.chance(50)) {
            continue;
        }

        const std::int32_t from = left.right;
        const std::int32_t to = right.left;
        const std::int32_t highest = std::max(left.top, right.top) + 30;

        for (std::int32_t attempt = 0; attempt < TRIES && highest < lowest; ++attempt) {
            const std::int32_t y = random_.between(highest, lowest);

            if (to - from < 150 || !canvas_.is_filled(from - 12, y - 4, from - 7, y + 12) ||
                !canvas_.is_filled(to + 7, y - 4, to + 12, y + 12) ||
                !canvas_.is_free(from + 6, y - 60, to - 6, y + 64)) {
                continue;
            }

            const std::int32_t hole = random_.between(70, 100);
            const std::int32_t middle = random_.between(from + 30, to - 30 - hole);
            canvas_.rect(from - 6, y, middle, y + 9);
            canvas_.rect(middle + hole, y, to + 6, y + 9);
            break;
        }
    }
}

void CityMap::build_annexes() {
    constexpr std::int32_t TRIES = 10;

    for (const Building& building : pieces_.buildings()) {
        if (!random_.chance(45)) {
            continue;
        }

        for (std::int32_t attempt = 0; attempt < TRIES; ++attempt) {
            const std::int32_t number = random_.between(0, static_cast<std::int32_t>(building.tiers.size()) - 1);
            const Box& tier = building.tiers[static_cast<std::size_t>(number)];
            const std::int32_t wide = random_.between(60, 110);
            const std::int32_t tall = random_.between(60, 110);
            const bool on_left = random_.side() < 0;
            const std::int32_t y =
                random_.between(tier.top - tall / 2, std::min(tier.bottom, frame_.floor) - tall - 60);
            const std::int32_t left = on_left ? tier.left - 14 - wide : tier.right + 14;
            const std::int32_t right = left + wide;

            if (y < frame_.roof + 110 ||
                !canvas_.is_free(left - (on_left ? 70 : 8), y - 50, right + (on_left ? 8 : 70), y + tall + 56)) {
                continue;
            }

            canvas_.rect(left, y, right, y + tall);
            // A room that opens away from the building.
            canvas_.rect(on_left ? left - 1 : right - 33, y + tall - 44, on_left ? left + 33 : right + 1, y + tall - 12,
                         Paint::AIR);
            break;
        }
    }
}

void CityMap::fill_sky() {
    constexpr std::int32_t TRIES = 60;
    std::vector<SkyPiece> kinds{SkyPiece::BLIMP, SkyPiece::SAUCER, SkyPiece::BANNER, SkyPiece::LIFT};
    random_.shuffle(kinds);
    std::int32_t wanted = random_.pick({1, 2, 2, 3});

    for (std::int32_t attempt = 0; attempt < TRIES && wanted > 0; ++attempt) {
        const SkyPiece piece = kinds.front();
        BoxSize size{130, 66};

        if (piece == SkyPiece::SAUCER) {
            size = {120, 40};
        } else if (piece == SkyPiece::BANNER) {
            size = {190, 30};
        } else if (piece == SkyPiece::LIFT) {
            size = {84, 74};
        }

        const std::int32_t x = random_.between(frame_.left + 90, frame_.right - 90 - size.width);
        const std::int32_t y = random_.between(frame_.roof + 110, 400);

        if (canvas_.is_free(x - 64, y - 60, x + size.width + 64, y + size.height + 60)) {
            draw_sky_piece(piece, x, y);
            kinds.erase(kinds.begin());
            --wanted;
        }
    }
}

void CityMap::draw_sky_piece(SkyPiece piece, std::int32_t x, std::int32_t y) {
    switch (piece) {
    case SkyPiece::BLIMP:
        canvas_.polygon({{x, y + 22},
                         {x + 24, y + 4},
                         {x + 60, y},
                         {x + 100, y + 4},
                         {x + 130, y + 22},
                         {x + 100, y + 40},
                         {x + 60, y + 44},
                         {x + 24, y + 40}});
        canvas_.polygon({{x, y + 22}, {x - 18, y + 4}, {x + 16, y + 10}});
        canvas_.polygon({{x, y + 22}, {x - 18, y + 40}, {x + 16, y + 34}});
        canvas_.rect(x + 46, y + 42, x + 84, y + 60);
        break;
    case SkyPiece::SAUCER:
        canvas_.polygon(
            {{x, y + 24}, {x + 34, y + 12}, {x + 86, y + 12}, {x + 120, y + 24}, {x + 86, y + 36}, {x + 34, y + 36}});
        canvas_.polygon({{x + 38, y + 14}, {x + 46, y}, {x + 74, y}, {x + 82, y + 14}});

        for (const std::int32_t foot : {x + 34, x + 56, x + 78}) {
            canvas_.rect(foot, y + 34, foot + 8, y + 42);
        }

        break;
    case SkyPiece::BANNER:  // a plane pulling a row of flags
        canvas_.polygon({{x, y + 12},
                         {x + 14, y + 4},
                         {x + 52, y + 4},
                         {x + 58, y - 8},
                         {x + 66, y - 8},
                         {x + 66, y + 18},
                         {x + 14, y + 18}});
        canvas_.rect(x + 22, y + 10, x + 44, y + 28);
        canvas_.rect(x + 64, y + 9, x + 190, y + 13);

        for (const std::int32_t flag : {x + 78, x + 106, x + 134, x + 162}) {
            canvas_.rect(flag, y + 11, flag + 20, y + 30);
        }

        break;
    default:  // SkyPiece::LIFT: a platform on a balloon
        canvas_.polygon({{x + 22, y + 8},
                         {x + 32, y},
                         {x + 52, y},
                         {x + 62, y + 8},
                         {x + 62, y + 24},
                         {x + 48, y + 38},
                         {x + 36, y + 38},
                         {x + 22, y + 24}});
        canvas_.rect(x + 40, y + 36, x + 44, y + 68);
        canvas_.rect(x, y + 66, x + 84, y + 74);
        canvas_.rect(x, y + 56, x + 7, y + 74);
        canvas_.rect(x + 77, y + 56, x + 84, y + 74);
        break;
    }
}

}  // namespace

Mask draw_city_map(math::RandomSource random) { return CityMap(random).draw(); }

}  // namespace wh::shopper_map_generator
