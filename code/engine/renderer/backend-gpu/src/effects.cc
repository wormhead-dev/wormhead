// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/effects.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::renderer::gpu {

namespace {

std::size_t offset_of(std::int32_t x, std::int32_t y, std::int32_t width) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
}

void shade(RgbaImage& image, const LayerPlanes& planes, const DropShadow& shadow) {
    constexpr std::size_t RGBA = 4;
    constexpr std::uint32_t WHOLE = 256;

    for (std::int32_t y = 0; y < planes.height; ++y) {
        for (std::int32_t x = 0; x < planes.width; ++x) {
            const std::int64_t from_x = static_cast<std::int64_t>(x) - shadow.right;
            const std::int64_t from_y = static_cast<std::int64_t>(y) - shadow.down;
            const auto layer = static_cast<Layer>(planes.layer.at(offset_of(x, y, planes.width)));
            if (!shadow_falls_on(layer) || from_x < 0 || from_y < 0 || from_x >= planes.width ||
                from_y >= planes.height ||
                planes.cast.at(offset_of(static_cast<std::int32_t>(from_x), static_cast<std::int32_t>(from_y),
                                         planes.width)) == 0) {
                continue;
            }

            const std::size_t at = offset_of(x, y, planes.width) * RGBA;

            for (std::size_t channel = 0; channel < 3; ++channel) {
                std::uint8_t& value = image.pixels.at(at + channel);
                value = static_cast<std::uint8_t>((value * std::min(shadow.kept, WHOLE)) / WHOLE);
            }
        }
    }
}

}  // namespace

LayerPlanes::LayerPlanes(std::int32_t columns, std::int32_t rows)
    : width(std::max(columns, 0))
    , height(std::max(rows, 0))
    , layer(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
    , cast(layer.size()) {}

void LayerPlanes::wrote(std::int32_t x, std::int32_t y, Layer written) {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }

    const std::size_t at = offset_of(x, y, width);
    layer.at(at) = std::to_underlying(written);

    if (casts_shadow(written)) {
        cast.at(at) = 1;
    }
}

void LayerPlanes::new_frame() { std::ranges::fill(cast, std::uint8_t{0}); }

RgbaImage resolved(const IndexedSurface& target, const LayerPlanes& planes, const Palette& palette,
                   const Style& style) {
    RgbaImage image = to_rgba(target.view(), palette);

    if (planes.width == target.width() && planes.height == target.height()) {
        if (style.drop_shadow) {
            shade(image, planes, *style.drop_shadow);
        }

        if (style.bloom) {
            bloom(image, planes, *style.bloom);
        }
    }

    return image;
}

}  // namespace wh::renderer::gpu
