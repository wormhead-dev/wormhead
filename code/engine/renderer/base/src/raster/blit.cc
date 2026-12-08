// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/blit.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/rows.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>

namespace wh::renderer {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

enum class Mode : std::uint16_t {
    COPY = 0,
    KEYED = 1,
    OVER_OPAQUE = 2,
    OVER_BACKGROUND = 3,
    CLEAR = 4,
    COLLIDE = 5,
};

// The rotation ids that pair up in WA.exe's switches (1 and 10, 2 and 9, ...)
// as one of eight orientations; anything else is the plain one.
enum class Orientation : std::uint8_t {
    PLAIN,
    MIRRORED_X,
    MIRRORED_Y,
    MIRRORED_XY,
    TURNED_LEFT,      // a quarter turn counter-clockwise
    ANTI_TRANSPOSED,  // mirrored across the other diagonal
    TRANSPOSED,       // mirrored across the main diagonal
    TURNED_RIGHT,     // a quarter turn clockwise
};

Orientation orientation(std::int32_t rotation) {
    switch (rotation) {
    case 1:
    case 10:
        return Orientation::MIRRORED_X;
    case 2:
    case 9:
        return Orientation::MIRRORED_Y;
    case 3:
    case 8:
        return Orientation::MIRRORED_XY;
    case 4:
    case 15:
        return Orientation::TURNED_LEFT;
    case 5:
    case 14:
        return Orientation::ANTI_TRANSPOSED;
    case 6:
    case 13:
        return Orientation::TRANSPOSED;
    case 7:
    case 12:
        return Orientation::TURNED_RIGHT;
    default:
        return Orientation::PLAIN;
    }
}

// The clipped rectangle on the surface, and where it began before clipping.
struct Area {
    std::int32_t left;
    std::int32_t top;
    std::int32_t right;
    std::int32_t bottom;
    std::int32_t trimmed_left;    // left - x
    std::int32_t trimmed_top;     // top - y
    std::int32_t trimmed_right;   // (x + width) - right
    std::int32_t trimmed_bottom;  // (y + height) - bottom
};

std::optional<Area> clipped_area(const ClipRect& clip, const BlitRequest& request) {
    const std::int32_t rectangle_right = wrapping_add(request.x, request.width);
    const std::int32_t rectangle_bottom = wrapping_add(request.y, request.height);
    if (request.x >= clip.right || rectangle_right <= clip.left || request.y >= clip.bottom ||
        rectangle_bottom <= clip.top) {
        return std::nullopt;
    }

    Area area{.left = std::max(request.x, clip.left),
              .top = std::max(request.y, clip.top),
              .right = std::min(rectangle_right, clip.right),
              .bottom = std::min(rectangle_bottom, clip.bottom),
              .trimmed_left = 0,
              .trimmed_top = 0,
              .trimmed_right = 0,
              .trimmed_bottom = 0};
    if (area.left == area.right || area.top == area.bottom) {
        return std::nullopt;
    }

    area.trimmed_left = wrapping_sub(area.left, request.x);
    area.trimmed_top = wrapping_sub(area.top, request.y);
    area.trimmed_right = wrapping_sub(rectangle_right, area.right);
    area.trimmed_bottom = wrapping_sub(rectangle_bottom, area.bottom);
    return area;
}

struct ReadOrigin {
    std::int32_t x;
    std::int32_t y;
};

// How an orientation reads the image along one of its axes: from the
// surface's columns or rows, forward or backward, and so which side's
// clipping it starts past.
struct ImageAxis {
    bool from_rows;
    bool backward;
};

struct Reading {
    ImageAxis x;
    ImageAxis y;
};

// In Orientation's order (where the blit starts reading and how it maps).
constexpr std::array<Reading, 8> READINGS{{
    {{false, false}, {true, false}},  // PLAIN
    {{false, true}, {true, false}},   // MIRRORED_X
    {{false, false}, {true, true}},   // MIRRORED_Y
    {{false, true}, {true, true}},    // MIRRORED_XY
    {{true, true}, {false, false}},   // TURNED_LEFT
    {{true, true}, {false, true}},    // ANTI_TRANSPOSED
    {{true, false}, {false, false}},  // TRANSPOSED
    {{true, false}, {false, true}},   // TURNED_RIGHT
}};

const Reading& reading(Orientation turn) { return READINGS[static_cast<std::size_t>(std::to_underlying(turn))]; }

// Where the clipped rectangle's reading starts in the image: past the columns
// or rows clipping cut off on the side the orientation reads first.
ReadOrigin read_origin(Orientation turn, const Area& area, const BlitRequest& request) {
    const auto skipped = [&](const ImageAxis& axis) {
        if (axis.from_rows) {
            return axis.backward ? area.trimmed_bottom : area.trimmed_top;
        }

        return axis.backward ? area.trimmed_right : area.trimmed_left;
    };
    const Reading& read = reading(turn);
    return {wrapping_add(request.source_x, skipped(read.x)), wrapping_add(request.source_y, skipped(read.y))};
}

// The image pixel a surface pixel shows: column `i` and row `j` of the clipped
// rectangle, counted from its top left.
ReadOrigin source_of(Orientation turn, const Area& area, ReadOrigin origin, std::int32_t i, std::int32_t j) {
    const auto step = [&](const ImageAxis& axis) {
        const std::int32_t count =
            axis.from_rows ? wrapping_sub(area.bottom, area.top) : wrapping_sub(area.right, area.left);
        const std::int32_t index = axis.from_rows ? j : i;
        return axis.backward ? wrapping_sub(count, wrapping_add(index, 1)) : index;
    };
    const Reading& read = reading(turn);
    return {wrapping_add(origin.x, step(read.x)), wrapping_add(origin.y, step(read.y))};
}

class Blitter {
public:
    Blitter(IndexedSurface& surface, const BlitRequest& request, const Area& area, ReadOrigin origin)
        : surface_(surface)
        , request_(request)
        , area_(area)
        , origin_(origin) {}

    [[nodiscard]] std::int32_t columns() const { return wrapping_sub(area_.right, area_.left); }

    [[nodiscard]] std::int32_t rows() const { return wrapping_sub(area_.bottom, area_.top); }

    [[nodiscard]] std::optional<std::uint8_t> read(ReadOrigin at) const { return request_.source.at(at.x, at.y); }

    [[nodiscard]] std::optional<std::uint8_t> read_forward(std::int32_t i, std::int32_t j) const {
        return read({wrapping_add(origin_.x, i), wrapping_add(origin_.y, j)});
    }

    [[nodiscard]] std::uint8_t destination(std::int32_t i, std::int32_t j) const {
        return surface_.at(area_.left + i, area_.top + j);
    }

    void write(std::int32_t i, std::int32_t j, std::uint8_t value) {
        surface_.put_pixel(area_.left + i, area_.top + j, value);
    }

    [[nodiscard]] std::uint8_t combined(std::int32_t i, std::int32_t j, std::uint8_t source) const {
        return (*request_.table)[(static_cast<std::size_t>(destination(i, j)) << 8U) + source];
    }

    // A keyed pixel: nothing for index 0, else the source or its blend.
    void key(std::int32_t i, std::int32_t j, std::uint8_t source) {
        if (source == 0) {
            return;
        }

        write(i, j, request_.table != nullptr ? combined(i, j, source) : source);
    }

    // Mode 0: forward rows from the read origin, whatever the rotation, each
    // copied whole. A row that leaves the picture's bytes is the fault (WA.exe
    // would read past them).
    std::expected<void, BlitFault> copy() {
        for (std::int32_t j = 0; j < rows(); ++j) {
            const auto source = request_.source.row(origin_.x, wrapping_add(origin_.y, j), columns());
            if (!source) {
                return std::unexpected(BlitFault::SOURCE_OUTSIDE);
            }

            std::ranges::copy(*source, destination_row(j).begin());
        }

        return {};
    }

    // Modes 2 to 4 (the scaled row blitters at one pixel per step, and the
    // general blit): forward, by what the destination holds.
    std::expected<void, BlitFault> forward(Mode mode) {
        return each_forward([&](std::int32_t i, std::int32_t j, std::uint8_t source) {
            if (source == 0) {
                return;
            }

            const bool drawn = destination(i, j) != 0;

            if (mode == Mode::CLEAR) {
                write(i, j, 0);
            } else if ((mode == Mode::OVER_OPAQUE) == drawn) {
                write(i, j, source);
            }
        });
    }

    // Mode 5: the test whether the picture touches what the surface holds. Each
    // pixel the surface has drawn reads the picture's under it, until one of
    // those is drawn too; nothing is written.
    std::expected<void, BlitFault> collide() {
        for (std::int32_t j = 0; j < rows(); ++j) {
            for (std::int32_t i = 0; i < columns(); ++i) {
                if (destination(i, j) == 0) {
                    continue;
                }

                const auto source = read_forward(i, j);
                if (!source) {
                    return std::unexpected(BlitFault::SOURCE_OUTSIDE);
                }

                if (*source != 0) {
                    return {};
                }
            }
        }

        return {};
    }

    // Mode 1 for the plain and mirrored rotations with a blend table at
    // rotation 0: whole groups of four columns from the left, each blended
    // entirely, zero lanes included, unless all four source pixels are 0; the
    // last one to three columns one by one.
    std::expected<void, BlitFault> blend_in_groups() {
        constexpr std::int32_t GROUP = 4;
        const std::int32_t grouped = columns() - (columns() % GROUP);

        for (std::int32_t j = 0; j < rows(); ++j) {
            for (std::int32_t i = 0; i < grouped; i += GROUP) {
                std::array<std::uint8_t, GROUP> sources{};

                for (std::int32_t lane = 0; lane < GROUP; ++lane) {
                    const auto source = read_forward(i + lane, j);
                    if (!source) {
                        return std::unexpected(BlitFault::SOURCE_OUTSIDE);
                    }

                    sources[static_cast<std::size_t>(lane)] = *source;
                }

                if (std::ranges::all_of(sources, [](std::uint8_t source) { return source == 0; })) {
                    continue;
                }

                for (std::int32_t lane = 0; lane < GROUP; ++lane) {
                    write(i + lane, j, combined(i + lane, j, sources[static_cast<std::size_t>(lane)]));
                }
            }

            for (std::int32_t i = grouped; i < columns(); ++i) {
                const auto source = read_forward(i, j);
                if (!source) {
                    return std::unexpected(BlitFault::SOURCE_OUTSIDE);
                }

                key(i, j, *source);
            }
        }

        return {};
    }

    // Mode 1 otherwise: each pixel from its rotated place, keyed or blended.
    // Unblended, the plain and the mirrored rotations read a row of the
    // picture forward or backward, which a row inside its bytes does whole.
    std::expected<void, BlitFault> keyed(Orientation turn) {
        const bool whole_rows =
            request_.table == nullptr && (turn == Orientation::PLAIN || turn == Orientation::MIRRORED_X);
        const auto keyed_pixel = [](std::uint8_t source, std::uint8_t drawn) { return source != 0 ? source : drawn; };

        for (std::int32_t j = 0; j < rows(); ++j) {
            if (whole_rows) {
                if (const auto source = request_.source.row(origin_.x, wrapping_add(origin_.y, j), columns())) {
                    const std::span<std::uint8_t> target = destination_row(j);

                    if (turn == Orientation::PLAIN) {
                        key_row(*source, target);
                    } else {
                        std::ranges::transform(*source | std::views::reverse, target, target.begin(), keyed_pixel);
                    }

                    continue;
                }
            }

            for (std::int32_t i = 0; i < columns(); ++i) {
                const auto source = read(source_of(turn, area_, origin_, i, j));
                if (!source) {
                    return std::unexpected(BlitFault::SOURCE_OUTSIDE);
                }

                key(i, j, *source);
            }
        }

        return {};
    }

private:
    [[nodiscard]] std::span<std::uint8_t> destination_row(std::int32_t j) {
        return surface_.row(area_.left, area_.top + j, columns());
    }

    template <typename Pixel>
    std::expected<void, BlitFault> each_forward(Pixel pixel) {
        for (std::int32_t j = 0; j < rows(); ++j) {
            for (std::int32_t i = 0; i < columns(); ++i) {
                const auto source = read_forward(i, j);
                if (!source) {
                    return std::unexpected(BlitFault::SOURCE_OUTSIDE);
                }

                pixel(i, j, *source);
            }
        }

        return {};
    }

    IndexedSurface& surface_;
    const BlitRequest& request_;
    Area area_;
    ReadOrigin origin_;
};

// The plan's reading: the area's columns and rows forward for every mode
// but the keyed one without groups, which reads as its orientation turns.
BlitAxis axis_of(const ImageAxis& axis) { return {.from_rows = axis.from_rows, .backward = axis.backward}; }

// The pixels written before the first read past the picture, row by row:
// whole rows for the copy, whole groups of four for the grouped blend, else
// one pixel at a time.
std::optional<std::int64_t> written_before_fault(const BlitPlan& plan, const ImageView& source) {
    const std::int32_t columns = wrapping_sub(plan.area.right, plan.area.left);
    const std::int32_t rows = wrapping_sub(plan.area.bottom, plan.area.top);
    const auto step = [&](const BlitAxis& axis, std::int32_t i, std::int32_t j) {
        const std::int32_t count = axis.from_rows ? rows : columns;
        const std::int32_t index = axis.from_rows ? j : i;
        return axis.backward ? wrapping_sub(count, wrapping_add(index, 1)) : index;
    };
    const auto inside = [&](std::int32_t i, std::int32_t j) {
        return source
            .at(wrapping_add(plan.origin_x, step(plan.read_x, i, j)),
                wrapping_add(plan.origin_y, step(plan.read_y, i, j)))
            .has_value();
    };
    constexpr std::int32_t GROUP = 4;
    const std::int32_t grouped = plan.rule == BlitRule::GROUPED ? columns - (columns % GROUP) : 0;

    for (std::int32_t j = 0; j < rows; ++j) {
        for (std::int32_t i = 0; i < columns; ++i) {
            if (inside(i, j)) {
                continue;
            }

            const std::int32_t first = plan.rule == BlitRule::COPY ? 0 : (i < grouped ? i - (i % GROUP) : i);
            return (static_cast<std::int64_t>(j) * columns) + first;
        }
    }

    return std::nullopt;
}

}  // namespace

std::optional<BlitPlan> plan_blit(const ClipRect& clip, const BlitRequest& request) {
    if (request.width == 0 || request.height == 0) {
        return std::nullopt;
    }

    const std::optional<Area> area = clipped_area(clip, request);
    if (!area) {
        return std::nullopt;
    }

    const auto mode = static_cast<Mode>(static_cast<std::uint32_t>(request.transform) & 0xFFFFU);
    const std::int32_t rotation = request.transform >> 16;
    const Orientation turn = orientation(rotation);
    const ReadOrigin origin = read_origin(turn, *area, request);
    BlitPlan plan{.area = {.left = area->left, .top = area->top, .right = area->right, .bottom = area->bottom},
                  .origin_x = origin.x,
                  .origin_y = origin.y,
                  .read_x = {},
                  .read_y = {.from_rows = true, .backward = false},
                  .rule = BlitRule::COPY,
                  .written = std::nullopt};
    switch (mode) {
    case Mode::COPY:
        break;
    case Mode::KEYED:
        if ((rotation == 0 || rotation == 11) && request.table != nullptr) {
            plan.rule = BlitRule::GROUPED;
        } else {
            plan.rule = BlitRule::KEYED;
            plan.read_x = axis_of(reading(turn).x);
            plan.read_y = axis_of(reading(turn).y);
        }

        break;
    case Mode::OVER_OPAQUE:
        plan.rule = BlitRule::OVER_OPAQUE;
        break;
    case Mode::OVER_BACKGROUND:
        plan.rule = BlitRule::OVER_BACKGROUND;
        break;
    case Mode::CLEAR:
        plan.rule = BlitRule::CLEAR;
        break;
    default:
        return std::nullopt;
    }

    // A negative width or height clips inside out: nothing is written, but
    // the copy reads its first row whole, with a negative count, and faults.
    if (area->right < area->left || area->bottom < area->top) {
        if (mode != Mode::COPY || area->bottom < area->top) {
            return std::nullopt;
        }

        plan.written = 0;
        return plan;
    }

    plan.written = written_before_fault(plan, request.source);
    return plan;
}

std::expected<void, BlitFault> blit_rect(IndexedSurface& surface, const BlitRequest& request) {
    if (request.width == 0 || request.height == 0) {
        return {};
    }

    const std::optional<Area> area = clipped_area(surface.clip(), request);
    if (!area) {
        return {};
    }

    const std::int32_t rotation = request.transform >> 16;
    const Orientation turn = orientation(rotation);
    Blitter blitter(surface, request, *area, read_origin(turn, *area, request));

    switch (static_cast<Mode>(static_cast<std::uint32_t>(request.transform) & 0xFFFFU)) {
    case Mode::COPY:
        return blitter.copy();
    case Mode::KEYED:
        // Rotations 0 and 11 take the forward rows, 1 and 10 the mirrored ones;
        // the rest go through the pixel-by-pixel body. All agree pixel for
        // pixel except the blend in groups at 0 and 11.
        if ((rotation == 0 || rotation == 11) && request.table != nullptr) {
            return blitter.blend_in_groups();
        }

        return blitter.keyed(turn);
    case Mode::OVER_OPAQUE:
    case Mode::OVER_BACKGROUND:
    case Mode::CLEAR:
        return blitter.forward(static_cast<Mode>(static_cast<std::uint32_t>(request.transform) & 0xFFFFU));
    case Mode::COLLIDE:
        return blitter.collide();
    }

    return {};
}

}  // namespace wh::renderer
