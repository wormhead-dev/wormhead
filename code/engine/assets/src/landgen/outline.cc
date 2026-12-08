// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's outline and fill: the preset outlines, the lines,
// the subdivision, the B-spline and the parity fill.
#include <landgen/outline.hh>

#include <landgen/fixed_math.hh>
#include <landgen/picture_ops.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::assets::landgen {

namespace {

constexpr std::int32_t ONE = 0x10000;
constexpr std::int32_t MARGIN = 16;
constexpr std::int32_t SPLINE_STEP = 0x3333;
constexpr std::uint32_t SECOND_RANDOM_MULTIPLIER = 0x11C4ED;  // not the LCG's
constexpr std::uint32_t SECOND_RANDOM_INCREMENT = 0xB3A4875F;  // sub 4C5B78A1h

consteval Point at(double x, double y) {
    return {static_cast<std::int32_t>(x * ONE), static_cast<std::int32_t>(y * ONE)};
}

// The island outlines.
constexpr std::array ISLAND_0{at(120, 695), at(240, 261), at(1680, 261), at(1800, 695)};
constexpr std::array ISLAND_1{at(120, 695),  at(240, 261),  at(600, 261),  at(720, 696),
                              at(1200, 696), at(1320, 261), at(1680, 261), at(1800, 695)};
constexpr std::array ISLAND_2{at(120, 695), at(240, 522), at(1680, 522), at(1800, 695)};
constexpr std::array ISLAND_3{at(120, 695), at(240, 174), at(960, 739), at(1680, 174), at(1800, 695)};
// The cavern outlines.
constexpr std::array CAVERN_0{at(120, 43), at(1800, 43), at(1800, 565), at(120, 565)};
constexpr std::array CAVERN_1{at(-120, 43),  at(2040, 43),  at(2040, 261), at(-120, 261),
                              at(-120, 478), at(2040, 478), at(2040, 652), at(-120, 652)};
constexpr std::array CAVERN_2{at(120, 43), at(1800, 43), at(1440, 696), at(360, 696)};
constexpr std::array CAVERN_3{at(-120, 43), at(2040, 43), at(2040, 652), at(-120, 652)};

// A line in 24.8 along its major axis (x or y).
struct Run {
    std::int32_t major0;
    std::int32_t minor0;
    std::int32_t major1;
    std::int32_t minor1;
    bool steep;  // the major axis is y
};

std::uint8_t art_at(const Generator& generator, const Run& run, std::int32_t major, std::int32_t minor) {
    return run.steep ? generator.art.pixel(minor, major) : generator.art.pixel(major, minor);
}

std::int32_t trace_run(Generator& generator, const Run& run, bool draw, std::uint8_t colour) {
    const std::int32_t first = shift_right(wrapping_add(run.major0, 0x7F), 8);
    const std::int32_t last = shift_right(wrapping_add(run.major1, 0x7F), 8);
    if (first == last) {
        return 0;
    }

    const std::int32_t slope = divide(wrapping_sub(shift_left(run.minor1, 8), shift_left(run.minor0, 8)),
                                      wrapping_sub(run.major1, run.major0));
    std::int32_t minor =
        wrapping_add(shift_left(run.minor0, 8),
                     wrapping_mul(wrapping_add(wrapping_sub(shift_left(first, 8), run.major0), 0x80), slope));
    const std::int32_t span = wrapping_add(
        wrapping_sub(wrapping_mul(wrapping_add(wrapping_sub(shift_left(last, 8), run.major1), 0x80), slope), minor),
        shift_left(run.minor1, 8));
    const std::int32_t steps = wrapping_abs(wrapping_sub(last, first));
    const std::int32_t direction = last >= first ? 1 : -1;
    minor = wrapping_add(minor, 0x8000);
    const std::int32_t step = divide(span, steps);
    std::int32_t major = first;
    std::int32_t sum = 0;

    for (std::int32_t left = steps; left != 0; --left) {
        const std::int32_t row = shift_right(minor, 16);

        if (draw) {
            if (run.steep) {
                set_pixel(generator.art, row, major, colour);
            } else {
                set_pixel(generator.art, major, row, colour);
            }
        } else {
            sum = wrapping_add(sum, art_at(generator, run, major, row));
        }

        minor = wrapping_add(minor, step);

        if (!draw) {
            const std::int32_t next = shift_right(minor, 16);
            if (next != row) {
                sum = wrapping_add(sum, art_at(generator, run, major, next));
            }
        }

        major = wrapping_add(major, direction);
    }

    return sum;
}

std::uint32_t lcg(std::uint32_t value) { return value * 1664525u + 1013904223u; }

// One edge of the fill, toggling the art pixel at each column it crosses
// (rows above 0 clamped to 0).
void toggle_edge(Generator& generator, Point from, Point to) {
    std::int32_t x0 = shift_right(from.x, 8);
    std::int32_t x1 = shift_right(to.x, 8);
    std::int32_t y0 = shift_right(from.y, 8);
    std::int32_t y1 = shift_right(to.y, 8);
    if (x0 > x1) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }

    const std::int32_t first = shift_right(wrapping_add(x0, 0x7F), 8);
    const std::int32_t last = shift_right(wrapping_add(x1, 0x7F), 8);
    if (first == last) {
        return;
    }

    const std::int32_t slope = divide(wrapping_sub(shift_left(y1, 8), shift_left(y0, 8)), wrapping_sub(x1, x0));
    const std::int32_t steps = wrapping_sub(last, first);
    std::int32_t row = wrapping_add(shift_left(y0, 8),
                                    wrapping_mul(wrapping_add(wrapping_sub(shift_left(first, 8), x0), 0x80), slope));
    row = wrapping_add(row, 0x8000);
    const std::int32_t span =
        wrapping_add(wrapping_sub(wrapping_mul(wrapping_add(wrapping_sub(shift_left(last, 8), x1), 0x80), slope), row),
                     shift_left(y1, 8));
    const std::int32_t step = divide(span, steps);
    std::int32_t column = first;

    for (std::int32_t left = steps; left != 0; --left) {
        const std::int32_t y = std::max(shift_right(row, 16), 0);
        const std::uint8_t value = generator.art.pixel(column, y);
        set_pixel(generator.art, column, y, static_cast<std::uint8_t>(value ^ 1));
        row = wrapping_add(row, step);
        column = wrapping_add(column, 1);
    }
}

// Each column's rows (height / 8 * 8 of them) become the running XOR from
// the top, starting at the cavern flag's low byte.
void fill_columns(Generator& generator, std::int32_t cavern) {
    const std::int32_t column_step = generator.style == 3 ? 16 : 1;
    const std::int32_t rows = generator.height / 8 * 8;
    for (std::int32_t x = 0; x < generator.width; x += column_step) {
        auto parity = static_cast<std::uint8_t>(cavern);

        for (std::int32_t y = 0; y < rows; ++y) {
            std::uint8_t& pixel =
                generator.art
                    .pixels[(static_cast<std::size_t>(y) * generator.art.stride) + static_cast<std::size_t>(x)];
            parity = static_cast<std::uint8_t>(parity ^ pixel);
            pixel = parity;
        }
    }
}

}  // namespace

std::int32_t trace_line(Generator& generator, Point from, Point to, bool draw, std::uint8_t colour) {
    const Run shallow{.major0 = shift_right(from.x, 8),
                      .minor0 = shift_right(from.y, 8),
                      .major1 = shift_right(to.x, 8),
                      .minor1 = shift_right(to.y, 8),
                      .steep = false};
    const std::int32_t across = wrapping_abs(wrapping_sub(shallow.major1, shallow.major0));
    const std::int32_t down = wrapping_abs(wrapping_sub(shallow.minor1, shallow.minor0));
    if (across < down) {
        const Run steep{.major0 = shallow.minor0,
                        .minor0 = shallow.major0,
                        .major1 = shallow.minor1,
                        .minor1 = shallow.major1,
                        .steep = true};
        return trace_run(generator, steep, draw, colour);
    }

    return trace_run(generator, shallow, draw, colour);
}

void subdivide(Generator& generator, Point from, Point to, std::int32_t min_length, std::uint32_t random) {
    while (true) {
        std::int32_t unit_x = wrapping_sub(to.x, from.x);
        std::int32_t unit_y = wrapping_sub(to.y, from.y);
        const std::int32_t length = distance(unit_x, unit_y);
        if (length != 0) {
            unit_x = fixed_divide(unit_x, length);
            unit_y = fixed_divide(unit_y, length);
        }

        if (shift_right(length, 16) < min_length) {
            break;
        }

        trace_line(generator, from, to, true, 0);
        const Point middle{wrapping_add(from.x, to.x) / 2, wrapping_add(from.y, to.y) / 2};
        Point cut = middle;
        const auto inside = [&](Point point) {
            return shift_right(point.x, 16) >= MARGIN && shift_right(point.y, 16) >= MARGIN &&
                   shift_right(point.x, 16) < generator.width - MARGIN &&
                   shift_right(point.y, 16) < generator.height - MARGIN;
        };

        if (inside(middle)) {
            const std::int32_t along = std::clamp(length / generator.width, 0, ONE);
            const auto& complexity = generator.complexity;
            const std::int32_t range =
                wrapping_add(fixed_mul(wrapping_sub(complexity[1], complexity[0]), along), complexity[0]);
            std::int32_t push = fixed_mul(range, length);
            push = fixed_mul(static_cast<std::int32_t>(random & 0xFFFF) - 0x8000, push);
            cut.x = wrapping_sub(middle.x, fixed_mul(fixed_mul(unit_y, push), complexity[2]));
            cut.y = wrapping_add(fixed_mul(fixed_mul(unit_x, push), complexity[3]), middle.y);

            if (!inside(cut) || trace_line(generator, from, cut, false, 0) != 0 ||
                trace_line(generator, cut, to, false, 0) != 0) {
                cut = middle;
            }
        }

        trace_line(generator, from, cut, true, 1);
        trace_line(generator, cut, to, true, 1);
        subdivide(generator, from, cut, min_length, lcg(random));
        random = random * SECOND_RANDOM_MULTIPLIER + SECOND_RANDOM_INCREMENT;
        from = cut;
    }

    generator.outline.push_back(from);
}

std::span<const Point> preset_outline(bool cavern, std::int32_t variant) {
    static constexpr std::array<std::span<const Point>, 4> ISLANDS{ISLAND_0, ISLAND_1, ISLAND_2, ISLAND_3};
    static constexpr std::array<std::span<const Point>, 4> CAVERNS{CAVERN_0, CAVERN_1, CAVERN_2, CAVERN_3};
    const auto index = static_cast<std::size_t>(variant & 3);
    return cavern ? CAVERNS[index] : ISLANDS[index];
}

bool build_outline(Generator& generator, std::span<const Point> controls, bool cavern, std::size_t capacity) {
    generator.outline.clear();
    const std::size_t count = controls.size();

    if (cavern) {
        for (std::size_t index = 0; index < count; ++index) {
            trace_line(generator, controls[(index + count - 1) % count], controls[index], true, 1);
        }

        for (std::size_t index = 0; index < count; ++index) {
            subdivide(generator, controls[(index + count - 1) % count], controls[index], 64, advance_random(generator));
        }

        for (std::size_t index = 0; index < 4; ++index) {
            generator.outline.push_back(generator.outline[index]);
        }
    } else {
        generator.outline.assign(3, controls.front());

        for (std::size_t index = 1; index < count; ++index) {
            trace_line(generator, controls[index - 1], controls[index], true, 1);
        }

        for (std::size_t index = 1; index < count; ++index) {
            subdivide(generator, controls[index - 1], controls[index], 64, advance_random(generator));
        }

        generator.outline.insert(generator.outline.end(), 4, controls.back());
    }

    if (generator.outline.size() > capacity) {
        return false;
    }

    std::fill(generator.art.pixels.begin(), generator.art.pixels.end() - IMAGE_SLACK, std::uint8_t{0});
    fill_outline(generator, cavern);
    return true;
}

Point spline_point(std::span<const Point, 4> points, std::int32_t t) {
    const std::int32_t t2 = fixed_mul(t, t);
    const std::int32_t t3 = fixed_mul(t2, t);
    const std::array<std::int32_t, 4> weight{
        wrapping_add(wrapping_sub(wrapping_mul(wrapping_sub(t2, t), 3), t3), ONE),
        wrapping_add(wrapping_mul(wrapping_sub(t3, wrapping_add(t2, t2)), 3), 4 * ONE),
        wrapping_add(wrapping_mul(wrapping_add(wrapping_sub(t2, t3), t), 3), ONE),
        t3,
    };
    const auto coordinate = [&](auto member) {
        const std::int32_t sum = wrapping_add(
            wrapping_add(wrapping_add(fixed_mul(points[1].*member, weight[1]), fixed_mul(points[0].*member, weight[0])),
                         fixed_mul(points[3].*member, weight[3])),
            fixed_mul(points[2].*member, weight[2]));
        return sum / 6;
    };
    return {coordinate(&Point::x), coordinate(&Point::y)};
}

void fill_outline(Generator& generator, bool cavern) {
    const auto count = static_cast<std::int32_t>(generator.outline.size());
    bool first = true;
    Point start;
    Point previous;
    for (std::int32_t span = 3; span - 3 < count - 4; ++span) {
        std::array<Point, 4> points{};

        for (std::int32_t corner = 0; corner < 4; ++corner) {
            points[static_cast<std::size_t>(corner)] =
                generator.outline[static_cast<std::size_t>((span - 3 + corner) % count)];
        }

        for (std::int32_t t = 0; t < ONE; t += SPLINE_STEP) {
            const Point point = spline_point(points, t);

            if (first) {
                first = false;
                start = point;
            } else {
                toggle_edge(generator, previous, point);
            }

            previous = point;
        }
    }

    if (cavern) {
        toggle_edge(generator, previous, start);
    }

    fill_columns(generator, generator.cavern);
}

}  // namespace wh::assets::landgen
