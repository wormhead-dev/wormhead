// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/cpu/backend.hh>

#include <utility>

namespace wh::renderer::cpu {

Backend::Backend(std::int32_t width, std::int32_t height, const SpriteSource& sprites, const ImageSource& images)
    : Backend(IndexedSurface(width, height), sprites, images) {}

Backend::Backend(IndexedSurface surface, const SpriteSource& sprites, const ImageSource& images)
    : Backend(std::move(surface), sprites, images, nullptr) {}

Backend::Backend(std::int32_t width, std::int32_t height, const SpriteSource& sprites, const ImageSource& images,
                 Raster* copy)
    : Backend(IndexedSurface(width, height), sprites, images, copy) {}

Backend::Backend(IndexedSurface surface, const SpriteSource& sprites, const ImageSource& images, Raster* copy)
    : surface_(std::move(surface))
    , tee_(copy != nullptr ? std::optional<TeeRaster>(std::in_place, raster_, *copy) : std::nullopt)
    , driver_(tee_ ? static_cast<Raster&>(*tee_) : raster_, sprites, images) {}

}  // namespace wh::renderer::cpu
