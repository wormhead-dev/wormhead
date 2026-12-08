// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/target_images.hh>

#include <wh/sim/state/rules.hh>

#include <cstddef>

namespace wh::sim::setup {

namespace {

// By the rules the level short girder is cut down to a fresh 70
// x 20 picture copied from its top-left corner.
constexpr std::size_t LEVEL_GIRDER = 5;  // grds4
constexpr std::int32_t LEVEL_GIRDER_WIDTH = 70;
constexpr std::int32_t LEVEL_GIRDER_HEIGHT = 20;

// The picture's solid pixels, one bit a pixel, rows padded to 4 bytes.
CollisionMask mask_of(const ShapePicture& picture, std::int32_t width, std::int32_t height) {
    CollisionMask mask;
    mask.width = width;
    mask.height = height;
    mask.stride = ((static_cast<std::size_t>(width) + 7) / 8 + 3) & ~std::size_t{3};
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0);

    for (std::int32_t row = 0; row < height; ++row) {
        for (std::int32_t column = 0; column < width; ++column) {
            if (picture.solid(column, row)) {
                mask.rows[(static_cast<std::size_t>(row) * mask.stride) + static_cast<std::size_t>(column / 8)] |=
                    static_cast<std::uint8_t>(1U << (column % 8));
            }
        }
    }

    return mask;
}

CollisionMask mask_of(const ShapePicture& picture) { return mask_of(picture, picture.width, picture.height); }

}  // namespace

ImageMasks build_target_images(const TargetSources& sources, std::int32_t logic_version) {
    ImageMasks images(TARGET_IMAGE_COUNT);
    images[0] = mask_of(sources.stop_sign);

    for (std::size_t angle = 0; angle < GIRDER_ANGLES; ++angle) {
        images[1 + angle] = mask_of(sources.short_girders[angle]);
        images[1 + GIRDER_ANGLES + angle] = mask_of(sources.long_girders[angle]);
    }

    if (Rules{logic_version}.level_girder_cut()) {
        images[LEVEL_GIRDER] =
            mask_of(sources.short_girders[LEVEL_GIRDER - 1], LEVEL_GIRDER_WIDTH, LEVEL_GIRDER_HEIGHT);
    }

    return images;
}

ImageMasks build_arrow_images(const std::array<ShapePicture, AIM_ARROW_COUNT>& arrows) {
    ImageMasks images(ARROW_IMAGE_COUNT);

    for (std::size_t arrow = 0; arrow < arrows.size(); ++arrow) {
        images[arrow] = mask_of(arrows[arrow]);
    }

    return images;
}

}  // namespace wh::sim::setup
