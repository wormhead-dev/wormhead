// SPDX-License-Identifier: GPL-3.0-or-later
// The bloom of the full-colour picture: the look a frame draws it with and
// its passes.
#pragma once

#include <colour/colour_pass.hh>

#include <wh/renderer/gpu/bloom.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace wh::gpu {

// The bloom a frame draws for the one its style asks for: held to the
// specification's limits, and none where the style has none or its strength
// is 0.
[[nodiscard]] std::optional<renderer::gpu::Bloom> bloom_look(const std::optional<renderer::gpu::Bloom>& asked);

// What a frame's bloom reads: the lit game image, `width` by `height`
// pixels, and the layer of each of its pixels.
struct BloomSource {
    SDL_GPUTexture* picture = nullptr;
    SDL_GPUTexture* layers = nullptr;
    std::int32_t width = 0;
    std::int32_t height = 0;
    // Whether the radiance cascades lit the picture, whose light the source
    // pass then measures as they do.
    bool radiometric = false;
};

// The bloom of the full-colour picture: the bright part of the game image is
// summed into a coarse grid, blurred there across and down, and added back
// into a copy of the image.
class BloomPass {
public:
    explicit BloomPass(SDL_GPUDevice* device);

    // The bloomed copy of a `width` by `height` game image, the passes, and
    // the grid of `look`'s cells: each is made when it is missing, and the
    // grid again when it was another size.
    [[nodiscard]] std::expected<void, std::string> prepare(std::int32_t width, std::int32_t height,
                                                           const renderer::gpu::Bloom& look, TextureMaker make);

    // Records the bloom of `source` with `look` into `commands`. Gives the
    // bloomed copy, which prepare() made for this image and this look.
    [[nodiscard]] std::expected<SDL_GPUTexture*, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                                   const BloomSource& source,
                                                                   const renderer::gpu::Bloom& look) const;

    // The game image was made again, so the bloomed copy is not its size.
    void forget_image() { bloomed_.reset(); }

    // Releases the passes and the textures.
    void reset();

private:
    [[nodiscard]] std::expected<void, std::string> ensure();
    [[nodiscard]] std::expected<void, std::string> fit_grid(std::int32_t columns, std::int32_t rows, TextureMaker make);

    SDL_GPUDevice* device_ = nullptr;
    wh::sdl::GPUPipeline source_;
    wh::sdl::GPUPipeline blur_;
    wh::sdl::GPUPipeline add_;
    // The game image with the bloom added: R16G16B16A16_UINT, as the image.
    wh::sdl::GPUTexture bloomed_;
    // The grid: R32G32B32A32_UINT, its bright source and blurred result in
    // `grid_`, the blur's first pass in `grid_other_`.
    wh::sdl::GPUTexture grid_;
    wh::sdl::GPUTexture grid_other_;
    std::int32_t grid_width_ = 0;
    std::int32_t grid_height_ = 0;
};

}  // namespace wh::gpu
