// SPDX-License-Identifier: GPL-3.0-or-later
// The spawn points: the surface search (with its occupied and reserved
// cells), the girder fallback and the sort.
#include <landgen/spawn_search.hh>

#include <landgen/picture_ops.hh>
#include <landgen/theme_art.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

namespace wh::assets::landgen {

namespace {

constexpr std::int32_t CELL_PIXELS = 8;
constexpr std::int32_t SURFACE_ATTEMPTS = 500;
constexpr std::int32_t COLUMN_STEPS = 70;      // the surface search steps width / 70 columns
constexpr std::int32_t EDGE_MARGIN = 20;       // columns [20, width - 60), rows down to 20
constexpr std::int32_t EDGE_SPAN = 80;
constexpr std::int32_t GROUND_BELOW = 60;      // the collision pixel tested is 60 rows below y
constexpr std::int32_t POINT_OFFSET = 20;      // a surface point is (x + 20, y + 20)
constexpr std::int32_t FREE_AREA = 0x2F;       // 48 x 48 pixels must have no cell set
constexpr std::int32_t RESERVE_OFFSET = 30;    // the reserved area starts 30 pixels up and left
constexpr std::int32_t RESERVE_AREA = 0x6B;    // 108 x 108 pixels
constexpr std::int32_t GIRDER_ATTEMPTS = 0x8000;
constexpr std::int32_t GIRDER_MARGIN = 0x41;   // spots in [65, width - 65) x [65, water line - 65)
constexpr std::int32_t GIRDER_SPAN = 0x82;
constexpr std::int32_t GIRDER_SPACING = 0x4204;  // 130 * 130 + 4: the least squared distance
constexpr std::int32_t GIRDER_DROP = 0x18;       // the girder's centre is 24 rows below the spot
constexpr std::uint16_t SITE_SIZE = 0x6F;
constexpr std::int32_t SITE_CENTRE = 0x37;
constexpr std::int32_t SITE_HOLE_RADIUS = 0x32;
constexpr std::int32_t SITE_RING_RADIUS = 0x37;
constexpr std::int32_t GIRDER_COLOUR_X = 0x80;   // grass.img's pixel (128, 0)

std::int32_t wrapping(std::uint32_t value) { return std::bit_cast<std::int32_t>(value); }

std::int32_t wrapping_sub(std::int32_t lhs, std::int32_t rhs) {
    return wrapping(std::bit_cast<std::uint32_t>(lhs) - std::bit_cast<std::uint32_t>(rhs));
}

std::int32_t wrapping_mul(std::int32_t lhs, std::int32_t rhs) {
    return wrapping(std::bit_cast<std::uint32_t>(lhs) * std::bit_cast<std::uint32_t>(rhs));
}

// The first row under water: (100 - water percent) * height / 100, in 32 bits.
std::int32_t water_line(const Generator& generator) {
    return wrapping_mul(wrapping_sub(100, generator.water_percent), generator.height) / 100;
}

// A grid cell under the 48 x 48 area at (x, y) is set.
bool area_occupied(const Generator& generator, std::int32_t x, std::int32_t y) {
    for (std::int32_t row = y / CELL_PIXELS; row < (y + FREE_AREA) / CELL_PIXELS; ++row) {
        for (std::int32_t column = x / CELL_PIXELS; column < (x + FREE_AREA) / CELL_PIXELS; ++column) {
            if (generator.cells.pixel(column, row) != 0) {
                return true;
            }
        }
    }

    return false;
}

// The cells under the 108 x 108 area at (x, y) become reserved.
void reserve_cells(Generator& generator, std::int32_t x, std::int32_t y) {
    for (std::int32_t row = y / CELL_PIXELS; row < (y + RESERVE_AREA) / CELL_PIXELS; ++row) {
        for (std::int32_t column = x / CELL_PIXELS; column < (x + RESERVE_AREA) / CELL_PIXELS; ++column) {
            set_pixel(generator.cells, column, row, std::to_underlying(Cell::RESERVED));
        }
    }
}

// The collision mask's byte at `offset` from its first row, as WA.exe reads
// it through a raw pointer; nothing past the rows. (The search never reads
// before them: a column is searched only from a row above 20.)
std::optional<std::uint8_t> mask_byte(const Generator& generator, std::int64_t offset) {
    const Image& mask = generator.collision;
    if (static_cast<std::uint64_t>(offset) >= mask.stride * mask.height) {
        return std::nullopt;
    }

    return mask.pixels[static_cast<std::size_t>(offset)];
}

struct Spot {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

// One column's search, down from `top` while above `bottom` and then up from
// `top` while below row 20; the spot of the first ground pixel with a free area.
std::expected<std::optional<Spot>, SpawnSearchError> search_column(const Generator& generator, std::int32_t x,
                                                                   std::int32_t top, std::int32_t bottom) {
    const std::int32_t ground_x = x + POINT_OFFSET;
    const auto bit = static_cast<std::uint8_t>(1u << (ground_x & 7));
    const auto stride = static_cast<std::int64_t>(generator.collision.stride);
    const std::int64_t start = (std::int64_t{top} + GROUND_BELOW) * stride + (ground_x >> 3);
    const auto ground_at = [&](std::int32_t y) -> std::expected<std::optional<Spot>, SpawnSearchError> {
        const auto byte = mask_byte(generator, start + (std::int64_t{y} - top) * stride);
        if (!byte) {
            return std::unexpected(SpawnSearchError::OUTSIDE_MASK);
        }

        if ((*byte & bit) != 0 && !area_occupied(generator, x, y)) {
            return Spot{.x = x, .y = y};
        }

        return std::nullopt;
    };

    if (top < bottom) {
        for (std::int32_t y = top; y < bottom; ++y) {
            const auto spot = ground_at(y);
            if (!spot || *spot) {
                return spot;
            }
        }
    }

    for (std::int32_t y = top; y > EDGE_MARGIN; --y) {
        const auto spot = ground_at(y);
        if (!spot || *spot) {
            return spot;
        }
    }

    return std::nullopt;
}

// Up to 500 columns, starting after `x`, until one has a spot.
std::expected<std::optional<Spot>, SpawnSearchError> find_surface_spot(const Generator& generator, std::int32_t& x) {
    // The column wraps within the width less its margins: a map 80 pixels
    // wide is the division WA.exe faults on. A narrower one wraps by a
    // negative, as WA.exe's signed divide does, and the mask reads say when
    // the column is outside.
    if (generator.width == EDGE_SPAN) {
        return std::unexpected(SpawnSearchError::OUTSIDE_MASK);
    }

    const std::int32_t line = water_line(generator);
    std::int32_t top = line / 2;
    std::int32_t bottom = line - GROUND_BELOW;
    if (bottom >= generator.height) {
        bottom = generator.height - 1;
    }

    if (top >= generator.height) {
        top = generator.height - 1;
    }

    const std::int32_t step = generator.width / COLUMN_STEPS;

    for (std::int32_t attempt = 0; attempt < SURFACE_ATTEMPTS; ++attempt) {
        x = (x + step - EDGE_MARGIN) % (generator.width - EDGE_SPAN) + EDGE_MARGIN;
        auto spot = search_column(generator, x, top, bottom);
        if (!spot || *spot) {
            return spot;
        }
    }

    return std::nullopt;
}

// The hole cleared from the art and both masks, then the ring painted in
// the girder colour where the land is solid. Both passes walk the hole's
// picture.
void carve_site(Generator& generator, const Image& hole, const Image& ring, std::int32_t x, std::int32_t y) {
    const std::uint8_t girder_colour = generator.grass->pixel(GIRDER_COLOUR_X, 0);

    for (std::int32_t row = 0; row < hole.height; ++row) {
        for (std::int32_t column = 0; column < hole.width; ++column) {
            if (hole.pixel(column, row) == 0) {
                continue;
            }

            if (generator.collision.pixel(x + column, y + row) != 0) {
                set_pixel(generator.art, x + column, y + row, 0);
            }

            set_pixel(generator.collision, x + column, y + row, 0);
            set_pixel(generator.display, x + column, y + row, 0);
        }
    }

    for (std::int32_t row = 0; row < hole.height; ++row) {
        for (std::int32_t column = 0; column < hole.width; ++column) {
            if (ring.pixel(column, row) != 0 && generator.collision.pixel(x + column, y + row) != 0) {
                set_pixel(generator.art, x + column, y + row, girder_colour);
            }
        }
    }
}

// dx * dx + dy * dy in 32 bits, compared signed.
bool far_from_all(std::span<const LandPoint> points, std::int32_t x, std::int32_t y) {
    return std::ranges::all_of(points, [&](const LandPoint& point) {
        const std::int32_t dx = wrapping_sub(x, point.x);
        const std::int32_t dy = wrapping_sub(y, point.y);
        return wrapping(std::bit_cast<std::uint32_t>(wrapping_mul(dy, dy)) +
                        std::bit_cast<std::uint32_t>(wrapping_mul(dx, dx))) >= GIRDER_SPACING;
    });
}

std::int32_t random_below(Generator& generator, std::int32_t range) {
    return static_cast<std::int32_t>((advance_random(generator) & 0xFFFFu) % static_cast<std::uint32_t>(range));
}

// A random spot far from every point, carved, with a girder.
std::expected<std::optional<Spot>, SpawnSearchError> place_girder(Generator& generator,
                                                                  std::span<const LandPoint> points, const Image& hole,
                                                                  const Image& ring) {
    const std::int32_t columns = generator.width - GIRDER_SPAN;
    const std::int32_t rows = water_line(generator) - GIRDER_SPAN;
    if (columns <= 0 || rows <= 0) {
        return std::nullopt;
    }

    for (std::int32_t attempt = 0; attempt < GIRDER_ATTEMPTS; ++attempt) {
        const std::int32_t x = random_below(generator, columns) + GIRDER_MARGIN;
        const std::int32_t y = random_below(generator, rows) + GIRDER_MARGIN;
        if (!far_from_all(points, x, y)) {
            continue;
        }

        if (generator.grass == nullptr) {
            return std::unexpected(SpawnSearchError::GRASS_MISSING);
        }

        carve_site(generator, hole, ring, x - ring.width / 2, y - ring.height / 2);

        if (generator.bridge == nullptr) {
            return std::unexpected(SpawnSearchError::GIRDER_MISSING);
        }

        const Image& girder = *generator.bridge;
        const std::int32_t left = x - girder.width / 2;
        const std::int32_t top = y - girder.height / 2 + GIRDER_DROP;
        blit_keyed(generator.collision, left, top, girder);
        blit_keyed(generator.art, left, top, girder);
        return Spot{.x = x, .y = y};
    }

    return std::nullopt;
}

// `count` passes over the neighbours, swapping when the left x is not below
// the right one (so equal x swap on every pass).
void sort_by_x(std::vector<LandPoint>& points) {
    for (std::size_t pass = 0; pass < points.size(); ++pass) {
        for (std::size_t index = 1; index < points.size(); ++index) {
            if (points[index - 1].x >= points[index].x) {
                std::swap(points[index - 1], points[index]);
            }
        }
    }
}

// The surface points, at most `limit`, starting at the column after `x`.
std::expected<std::vector<LandPoint>, SpawnSearchError> surface_points(Generator& generator, std::int32_t x,
                                                                       std::int32_t limit) {
    std::vector<LandPoint> points;
    while (std::cmp_less(points.size(), limit)) {
        const auto spot = find_surface_spot(generator, x);
        if (!spot) {
            return std::unexpected(spot.error());
        }

        if (!*spot) {
            break;
        }

        reserve_cells(generator, (*spot)->x - RESERVE_OFFSET, (*spot)->y - RESERVE_OFFSET);
        points.push_back({.x = (*spot)->x + POINT_OFFSET, .y = (*spot)->y + POINT_OFFSET});
    }

    return points;
}

// Girder points after `points` until there are `quota`.
std::expected<void, SpawnSearchError> girder_points(Generator& generator, std::vector<LandPoint>& points,
                                                    std::int32_t quota) {
    Image hole = blank_picture(1, SITE_SIZE, SITE_SIZE);
    fill_disc(hole, 1, SITE_CENTRE, SITE_CENTRE, SITE_HOLE_RADIUS);
    Image ring = blank_picture(1, SITE_SIZE, SITE_SIZE);
    fill_disc(ring, 1, SITE_CENTRE, SITE_CENTRE, SITE_RING_RADIUS);
    fill_disc(ring, 0, SITE_CENTRE, SITE_CENTRE, SITE_HOLE_RADIUS);

    while (std::cmp_less(points.size(), quota)) {
        const auto spot = place_girder(generator, points, hole, ring);
        if (!spot) {
            return std::unexpected(spot.error());
        }

        if (!*spot) {
            break;
        }

        points.push_back({.x = (*spot)->x, .y = (*spot)->y});
    }

    return {};
}

}  // namespace

std::expected<std::vector<LandPoint>, SpawnSearchError> place_spawn_points(Generator& generator, std::int32_t quota,
                                                                           std::int32_t limit) {
    const auto x = static_cast<std::int32_t>(advance_random(generator) >> 16);
    auto points = surface_points(generator, x, limit);
    if (!points) {
        return points;
    }

    if (std::cmp_less(points->size(), limit) && std::cmp_less(points->size(), quota)) {
        if (const auto girders = girder_points(generator, *points, quota); !girders) {
            return std::unexpected(girders.error());
        }
    }

    sort_by_x(*points);
    return points;
}

LandBuildFailure spawn_failure(SpawnSearchError error) {
    switch (error) {
    case SpawnSearchError::OUTSIDE_MASK:
        return build_failure(LandBuildError::SPAWN_SEARCH_OUTSIDE_MASK);
    case SpawnSearchError::GRASS_MISSING:
        return build_failure(LandBuildError::THEME_UNREADABLE, "grass.img");
    default:  // SpawnSearchError::GIRDER_MISSING
        return build_failure(LandBuildError::THEME_UNREADABLE, "bridge.img");
    }
}

}  // namespace wh::assets::landgen
