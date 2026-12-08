// SPDX-License-Identifier: GPL-3.0-or-later
// Bridges and theme objects.
#include <landgen/placement.hh>

#include <landgen/fixed_math.hh>
#include <landgen/picture_ops.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::assets::landgen {

namespace {

constexpr std::int32_t TRIES = 16;
constexpr std::int32_t BRIDGE_PIECE = 64;    // pixels between middle pieces
constexpr std::int32_t BRIDGE_ROWS = 6;      // cells reserved under a bridge
constexpr std::int32_t SHORTEST_BRIDGE = 4;  // in pieces of 8 cells

std::int32_t cells_wide(const Generator& generator) { return generator.width / 8; }

std::int32_t cells_high(const Generator& generator) { return generator.height / 8; }

std::uint8_t cell(const Generator& generator, std::int32_t column, std::int32_t row) {
    return generator.cells.pixel(column, row);
}

bool solid(const Generator& generator, std::int32_t column, std::int32_t row) {
    return cell(generator, column, row) == static_cast<std::uint8_t>(Cell::SOLID);
}

// The three solid cells a bridge end rests on.
bool ledge(const Generator& generator, std::int32_t column, std::int32_t row) {
    return solid(generator, column, row + 3) && solid(generator, column, row + 4) && solid(generator, column, row + 5);
}

void reserve(Generator& generator, std::int32_t column, std::int32_t row, std::int32_t wide, std::int32_t high) {
    for (std::int32_t down = 0; down < high; ++down) {
        for (std::int32_t across = 0; across < wide; ++across) {
            set_pixel(generator.cells, column + across, row + down, static_cast<std::uint8_t>(Cell::RESERVED));
        }
    }
}

// A random number below `range` from the generator's next state, the
// division unsigned as WA.exe's div.
std::int32_t random_below(Generator& generator, std::int32_t range) {
    const std::uint32_t value = advance_random(generator) & 0xFFFF;
    return static_cast<std::int32_t>(value % static_cast<std::uint32_t>(range));
}

// A bridge piece into the art, behind, and over the collision mask.
void paste_piece(Generator& generator, const Image& piece, std::int32_t x, std::int32_t y) {
    blit(generator.art, x, y, piece, Blit::BEHIND);
    blit(generator.collision, x, y, piece, Blit::OVER);
}

}  // namespace

void blit(Image& destination, std::int32_t x, std::int32_t y, const Image& source, Blit mode) {
    if (mode == Blit::BEHIND) {
        blit_behind(destination, x, y, source);
    } else {
        blit_keyed(destination, x, y, source);
    }
}

bool block_clear(const Generator& generator, std::int32_t column, std::int32_t row) {
    for (std::int32_t across = 0; across < 8; ++across) {
        for (std::int32_t down = -3; down <= 3; ++down) {
            if (cell(generator, column + across, row + down) != 0) {
                return false;
            }
        }
    }

    return true;
}

bool bridge_fits(const Generator& generator, std::int32_t column, std::int32_t row, std::int32_t& pieces) {
    if (!ledge(generator, column, row)) {
        return false;
    }

    pieces = 0;

    if (column >= cells_wide(generator)) {
        return false;
    }

    do {
        ++pieces;

        if (!block_clear(generator, column + pieces * 8, row)) {
            return false;
        }

        if (ledge(generator, column + pieces * 8 + 15, row)) {
            return pieces >= SHORTEST_BRIDGE;
        }
    } while (column + pieces * 8 < cells_wide(generator));
    return false;
}

bool span_clear(const Generator& generator, std::int32_t column, std::int32_t row, std::int32_t pieces) {
    const std::int32_t length = pieces * 8;
    const std::int32_t half = length / 2;
    for (std::int32_t across = 0; across < length; ++across) {
        const std::int32_t depth = across < half ? across : length - across;
        for (std::int32_t down = 0; down < depth; ++down) {
            if (cell(generator, column + 8 + across, row + down) != 0) {
                return false;
            }
        }
    }

    return true;
}

void paste_bridge(Generator& generator, std::int32_t column, std::int32_t row, std::int32_t pieces) {
    const std::int32_t y = row * 8;
    paste_piece(generator, *generator.bridge_left, column * 8, y);

    for (std::int32_t piece = 0; piece < pieces; ++piece) {
        paste_piece(generator, *generator.bridge, column * 8 + BRIDGE_PIECE + piece * BRIDGE_PIECE, y);
    }

    paste_piece(generator, *generator.bridge_right, (column + (std::max(pieces, 0) + 1) * 8) * 8, y);
    reserve(generator, column, row, pieces * 8 + 16, BRIDGE_ROWS);
}

bool try_bridge(Generator& generator, std::int32_t column, std::int32_t row, std::int32_t step) {
    for (; column >= 0 && column < cells_wide(generator); column += step) {
        std::int32_t pieces = 0;
        if (bridge_fits(generator, column, row, pieces) && span_clear(generator, column, row, pieces)) {
            paste_bridge(generator, column, row, pieces);
            return true;
        }
    }

    return false;
}

void place_bridges(Generator& generator, std::int32_t count) {
    classify_cells(generator, 0, 0, cells_wide(generator), cells_high(generator));

    for (; count != 0; --count) {
        for (std::int32_t attempt = 0; attempt < TRIES; ++attempt) {
            const std::int32_t column = random_below(generator, (generator.width - 0xC0) / 8);
            const std::int32_t row = random_below(generator, (generator.height - 0x40) / 8);
            if (try_bridge(generator, column, row, -1) || try_bridge(generator, column, row, 1)) {
                break;
            }
        }
    }
}

bool object_fits(const Generator& generator, const LevelObject& object, std::int32_t column, std::int32_t row) {
    std::size_t index = 0;

    for (std::int32_t down = 0; down < object.cells.high; ++down) {
        for (std::int32_t across = 0; across < object.cells.wide; ++across, ++index) {
            const std::uint8_t value = cell(generator, column + across, row + down);
            if (value == static_cast<std::uint8_t>(Cell::RESERVED) || (value & CELL_UNDER_OBJECT) != 0) {
                return false;
            }

            const FitCell need = object.cells.fit[index];
            if (need == FitCell::MUST_BE_EMPTY && value != 0) {
                return false;
            }

            if (need == FitCell::MUST_BE_SOLID && value != static_cast<std::uint8_t>(Cell::SOLID)) {
                return false;
            }
        }
    }

    return true;
}

void paste_object(Generator& generator, const LevelObject& object, std::int32_t column, std::int32_t row) {
    const Image& picture = object.picture;
    const std::int32_t x = column * 8;
    const std::int32_t y = row * 8;
    blit(generator.art, x, y, picture,
         object.info.drawing == ObjectDrawing::BEHIND_TERRAIN ? Blit::BEHIND : Blit::OVER);

    if (object.info.stamps_collision_mask) {
        blit(generator.collision, x, y, picture, Blit::OVER);
    }

    if (object.info.stamps_second_mask) {
        blit(generator.display, x, y, picture, Blit::OVER);
    }

    if (object.info.reserves_cells) {
        reserve(generator, column, row, object.cells.wide, object.cells.high);
    } else {
        classify_cells(generator, row, column, column + object.cells.wide, row + object.cells.high);
    }

    std::size_t index = 0;

    for (std::int32_t down = 0; down < object.cells.high; ++down) {
        for (std::int32_t across = 0; across < object.cells.wide; ++across, ++index) {
            if (object.cells.coverage[index] != CoverageCell::PARTIAL) {
                continue;
            }

            const std::uint8_t value = cell(generator, column + across, row + down);
            set_pixel(generator.cells, column + across, row + down,
                      static_cast<std::uint8_t>(value | CELL_UNDER_OBJECT));
        }
    }
}

bool slide_and_place(Generator& generator, const LevelObject& object, std::int32_t column, std::int32_t row,
                     ObjectAnchor direction) {
    if (column < 0) {
        return false;
    }

    do {
        if (row < 0 || column + object.cells.wide > cells_wide(generator) ||
            row + object.cells.high > cells_high(generator)) {
            return false;
        }

        if (object_fits(generator, object, column, row)) {
            paste_object(generator, object, column, row);
            return true;
        }

        switch (direction) {
        case ObjectAnchor::LEFT:
            --column;
            break;
        case ObjectAnchor::RIGHT:
            ++column;
            break;
        case ObjectAnchor::TOP:
            --row;
            break;
        default:  // ObjectAnchor::BOTTOM
            ++row;
            break;
        }
    } while (column >= 0);
    return false;
}

void place_objects(Generator& generator, std::int32_t count) {
    if (count == 0 || generator.objects.empty()) {
        return;
    }

    // Each object's share of 0x10000.
    std::int32_t total = 0;

    for (const LevelObject& object : generator.objects) {
        total = wrapping_add(total, object.info.weight);
    }

    struct Range {
        std::int32_t high;  // each starts where the one before ends
    };

    std::vector<Range> ranges;
    std::int32_t cumulative = 0;

    for (const LevelObject& object : generator.objects) {
        cumulative = wrapping_add(cumulative, object.info.weight);
        ranges.push_back({fixed_divide(cumulative, total)});
    }

    for (; count != 0; --count) {
        // WA.exe tests the key against both ends; with the weights checked
        // the ranges run on from 0 without gaps, so the first range the key
        // is below is the one.
        const auto key = static_cast<std::int32_t>(advance_random(generator) & 0xFFFF);
        const auto picked = std::ranges::find_if(ranges, [&](Range range) { return key < range.high; });
        const LevelObject& object = generator.objects[static_cast<std::size_t>(picked - ranges.begin())];
        const ObjectAnchor anchor = object.info.anchor;
        // The other way: LEFT and RIGHT, TOP and BOTTOM differ in bit 0.
        const auto opposite = static_cast<ObjectAnchor>(std::to_underlying(anchor) ^ 1U);

        for (std::int32_t attempt = 0; attempt < TRIES; ++attempt) {
            const std::int32_t column = random_below(generator, cells_wide(generator) - object.cells.wide);
            const std::int32_t row = random_below(generator, cells_high(generator) - object.cells.high);
            if (slide_and_place(generator, object, column, row, anchor) ||
                slide_and_place(generator, object, column, row, opposite)) {
                break;
            }
        }
    }
}

}  // namespace wh::assets::landgen
