// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/collision_shapes.hh>

#include <algorithm>
#include <cstddef>

namespace wh::sim::setup {

namespace {

// A rectangle of a picture, from (left, top) up to but not including
// (right, bottom), and the hotspot in the picture's coordinates.
struct ShapeCut {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    std::int32_t hot_x = 0;
    std::int32_t hot_y = 0;
};

struct FixedShape {
    std::size_t subtype = 0;
    ShapeCut cut;
};

// The eight calls, in WA.exe's order.
constexpr std::array<FixedShape, 8> FIXED_SHAPES{{
    {.subtype = 4, .cut = {.left = 46, .top = 36, .right = 65, .bottom = 54, .hot_x = 55, .hot_y = 45}},
    {.subtype = 2, .cut = {.left = 45, .top = 7, .right = 52, .bottom = 12, .hot_x = 48, .hot_y = 9}},
    {.subtype = 3, .cut = {.left = 13, .top = 10, .right = 22, .bottom = 26, .hot_x = 17, .hot_y = 19}},
    {.subtype = 5, .cut = {.left = 0, .top = 32, .right = 24, .bottom = 61, .hot_x = 12, .hot_y = 51}},
    {.subtype = 6, .cut = {.left = 0, .top = 0, .right = 1, .bottom = 1, .hot_x = 0, .hot_y = 0}},
    {.subtype = 8, .cut = {.left = 371, .top = 9, .right = 472, .bottom = 27, .hot_x = 418, .hot_y = 3}},
    {.subtype = 9, .cut = {.left = 485, .top = 7, .right = 505, .bottom = 38, .hot_x = 495, .hot_y = 22}},
    {.subtype = 7, .cut = {.left = 45, .top = 7, .right = 46, .bottom = 8, .hot_x = 45, .hot_y = 7}},
}};

// One bit per pixel, pixel x in bit (x & 7) of byte x / 8, rows padded to
// 4 bytes (the picture's construction at one bit).
CollisionShape cut_shape(const ShapePicture& picture, const ShapeCut& cut) {
    CollisionShape shape;
    shape.hot_x = cut.hot_x - cut.left;
    shape.hot_y = cut.hot_y - cut.top;
    CollisionMask& mask = shape.mask;
    mask.width = cut.right - cut.left;
    mask.height = cut.bottom - cut.top;
    mask.stride = ((static_cast<std::size_t>(mask.width) + 7) / 8 + 3) & ~std::size_t{3};
    mask.rows.assign(mask.stride * static_cast<std::size_t>(mask.height), 0);

    for (std::int32_t row = 0; row < mask.height; ++row) {
        for (std::int32_t column = 0; column < mask.width; ++column) {
            if (picture.solid(cut.left + column, cut.top + row)) {
                mask.rows[(static_cast<std::size_t>(row) * mask.stride) + static_cast<std::size_t>(column / 8)] |=
                    static_cast<std::uint8_t>(1U << (column % 8));
            }
        }
    }

    return shape;
}

// The landscape's cut shapes in WA.exe's order: its type, then the
// rectangle. Types 9 to 11 come after the mirror.
struct LandscapeCut {
    std::size_t type = 0;
    ShapeCut cut;
};

constexpr std::array<LandscapeCut, 12> CUTS_BEFORE_MIRROR{{
    {.type = 1, .cut = {.left = 46, .top = 36, .right = 65, .bottom = 54, .hot_x = 55, .hot_y = 45}},
    {.type = 3, .cut = {.left = 200, .top = 3, .right = 219, .bottom = 26, .hot_x = 209, .hot_y = 19}},
    {.type = 2, .cut = {.left = 104, .top = 8, .right = 123, .bottom = 34, .hot_x = 113, .hot_y = 19}},
    {.type = 4, .cut = {.left = 136, .top = 8, .right = 155, .bottom = 27, .hot_x = 145, .hot_y = 19}},
    {.type = 5, .cut = {.left = 165, .top = 6, .right = 188, .bottom = 29, .hot_x = 176, .hot_y = 17}},
    {.type = 12, .cut = {.left = 224, .top = 0, .right = 230, .bottom = 6, .hot_x = 227, .hot_y = 3}},
    {.type = 13, .cut = {.left = 224, .top = 8, .right = 229, .bottom = 13, .hot_x = 226, .hot_y = 10}},
    {.type = 14, .cut = {.left = 224, .top = 16, .right = 228, .bottom = 20, .hot_x = 226, .hot_y = 18}},
    {.type = 15, .cut = {.left = 224, .top = 24, .right = 227, .bottom = 27, .hot_x = 225, .hot_y = 25}},
    {.type = 7, .cut = {.left = 256, .top = 0, .right = 288, .bottom = 32, .hot_x = 273, .hot_y = 19}},
    {.type = 8, .cut = {.left = 288, .top = 0, .right = 320, .bottom = 32, .hot_x = 305, .hot_y = 19}},
    {.type = 6, .cut = {.left = 320, .top = 0, .right = 352, .bottom = 32, .hot_x = 337, .hot_y = 19}},
}};

constexpr std::array<LandscapeCut, 3> CUTS_AFTER_MIRROR{{
    {.type = 10, .cut = {.left = 320, .top = 32, .right = 352, .bottom = 64, .hot_x = 337, .hot_y = 51}},
    {.type = 11, .cut = {.left = 288, .top = 32, .right = 320, .bottom = 64, .hot_x = 305, .hot_y = 51}},
    {.type = 9, .cut = {.left = 256, .top = 32, .right = 288, .bottom = 64, .hot_x = 273, .hot_y = 51}},
}};

// The pixels between the five-pixel borders are the rectangle's.
constexpr std::int32_t CUT_BORDER = 5;

ShapeCut with_border(const ShapeCut& cut) {
    return ShapeCut{.left = cut.left - CUT_BORDER,
                    .top = cut.top - CUT_BORDER,
                    .right = cut.right + CUT_BORDER,
                    .bottom = cut.bottom + CUT_BORDER,
                    .hot_x = cut.hot_x,
                    .hot_y = cut.hot_y};
}

// Masks.img's columns 256..351 of rows 0..31 into columns 354 down to 259 of
// rows 32..63; the picture clips what falls outside it.
void mirror_arrow_block(ShapePicture& masks) {
    for (std::int32_t row = 0; row < 32; ++row) {
        for (std::int32_t offset = 0; offset < 96; ++offset) {
            const std::int32_t column = 354 - offset;
            if (column >= masks.width || row + 32 >= masks.height) {
                continue;
            }

            masks.pixels[(static_cast<std::size_t>(row + 32) * static_cast<std::size_t>(masks.width)) +
                         static_cast<std::size_t>(column)] = masks.solid(256 + offset, row) ? 1 : 0;
        }
    }
}

// A crop of at most 20 x 20 about the arrow's middle (the halvings truncate,
// as a signed halving does on these positive sizes).
ShapeCut arrow_cut(const ShapePicture& arrow) {
    const std::int32_t left = std::max(arrow.width / 2 - 10, 0);
    const std::int32_t top = std::max(arrow.height / 2 - 10, 0);
    return ShapeCut{
        .left = left,
        .top = top,
        .right = arrow.width - left,
        .bottom = arrow.height - top,
        .hot_x = arrow.width / 2,
        .hot_y = arrow.height / 2,
    };
}

}  // namespace

bool ShapePicture::solid(std::int32_t x, std::int32_t y) const {
    if (x < 0 || x >= width || y < 0 || y >= height) {
        return false;
    }

    return pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x)] != 0;
}

std::array<std::optional<CollisionShape>, SHAPE_COUNT> build_collision_shapes(const ShapeSources& sources) {
    std::array<std::optional<CollisionShape>, SHAPE_COUNT> shapes{};

    for (const FixedShape& fixed : FIXED_SHAPES) {
        shapes[fixed.subtype] = cut_shape(sources.masks, fixed.cut);
    }

    for (std::size_t arrow = 0; arrow < AIM_ARROW_COUNT; ++arrow) {
        const ShapePicture& picture = sources.aim_arrows[arrow];
        shapes[FIRST_AIM_ARROW_SHAPE + arrow] = cut_shape(picture, arrow_cut(picture));
    }

    return shapes;
}

std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> build_landscape_cuts(const ShapePicture& masks) {
    std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> cuts{};
    // The rectangle with a border reads pixels outside it, which are clear
    // in the copy WA.exe makes.
    const auto copy_inside = [](const ShapePicture& picture, const ShapeCut& cut) {
        CollisionShape shape = cut_shape(picture, with_border(cut));
        for (std::int32_t row = 0; row < shape.mask.height; ++row) {
            for (std::int32_t column = 0; column < shape.mask.width; ++column) {
                const std::int32_t x = cut.left - CUT_BORDER + column;
                const std::int32_t y = cut.top - CUT_BORDER + row;
                if (x < cut.left || x >= cut.right || y < cut.top || y >= cut.bottom) {
                    shape.mask.rows[(static_cast<std::size_t>(row) * shape.mask.stride) +
                                    static_cast<std::size_t>(column / 8)] &=
                        static_cast<std::uint8_t>(~(1U << (column % 8)));
                }
            }
        }

        return shape;
    };

    for (const LandscapeCut& entry : CUTS_BEFORE_MIRROR) {
        cuts[entry.type] = copy_inside(masks, entry.cut);
    }

    ShapePicture mirrored = masks;
    mirror_arrow_block(mirrored);

    for (const LandscapeCut& entry : CUTS_AFTER_MIRROR) {
        cuts[entry.type] = copy_inside(mirrored, entry.cut);
    }

    return cuts;
}

}  // namespace wh::sim::setup
