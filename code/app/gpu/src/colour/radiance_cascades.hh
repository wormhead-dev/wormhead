// SPDX-License-Identifier: GPL-3.0-or-later
// Global illumination of the full-colour picture: radiance cascades for the
// frame's lights and a grid of sky visibility over the map.
#pragma once

#include <colour/colour_pass.hh>
#include <colour/light_words.hh>
#include <colour/terrain_mask.hh>

#include <wh/renderer/gpu/effects.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// The cascades: the nearest covers [0, 4) pixels, each further one four times
// the interval and twice the probe spacing.
inline constexpr std::int32_t RADIANCE_CASCADES = 5;

// One cascade's derived shape: its interval, probe spacing, grid and atlas.
struct RadianceCascade {
    std::int32_t spacing = 0;
    std::int32_t start = 0;
    std::int32_t end = 0;
    std::int32_t rays = 0;
    std::int32_t probes_x = 0;
    std::int32_t probes_y = 0;
    std::int32_t atlas_width = 0;
    std::int32_t atlas_height = 0;
    std::int32_t total = 0;
};

// What a frame's cascades read. The textures and buffers are borrowed.
struct RadianceFrame {
    // The resolved game image, without lighting or particles, and the
    // renderer's planes of its pixels' layers and casters.
    SDL_GPUTexture* image = nullptr;
    SDL_GPUTexture* layers = nullptr;
    SDL_GPUTexture* casts = nullptr;
    // The frame's lights and the storage buffer that holds them.
    LightWords lights{};
    SDL_GPUBuffer* light_words = nullptr;
    // The particles' uniform row and the storage buffer that holds them.
    std::array<std::int32_t, 4> particles{};
    SDL_GPUBuffer* particle_words = nullptr;
    // The lighting whose ambient light the cascades add to.
    renderer::gpu::Lighting lighting{};
    // The palette fade's uniform row.
    std::array<std::uint32_t, 4> fade{};
    // Whether the bloom follows, for which the lit image keeps its 16-bit
    // range.
    bool bloom = false;
};

// Global illumination by radiance cascades, which takes the place of a
// style's lighting: the frame's lights are traced through the casters' pixels
// over five cascades of probes, the sky's light through the map's terrain
// mask, and both light the resolved game image into a lit one. Once they
// cannot be prepared they stay off, and error() says why.
class RadianceCascades {
public:
    explicit RadianceCascades(SDL_GPUDevice* device);

    [[nodiscard]] const std::optional<std::string>& error() const { return error_; }

    // Gets ready for a frame of a `width` by `height` picture: the passes,
    // their targets, the terrain mask brought up to `sky` in a copy pass of
    // `commands`, and the sky grid. False when something could not be made:
    // everything is released then, and no later frame tries again.
    [[nodiscard]] bool prepare(const wh::sdl::CommandBuffer& commands, std::int32_t width, std::int32_t height,
                               const renderer::gpu::SkyTerrain& sky, TextureMaker make);

    // Records the frame's passes into `commands`, after a prepare() that
    // gave true. Gives the lit game image.
    [[nodiscard]] std::expected<SDL_GPUTexture*, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                                   const RadianceFrame& frame);

    // Releases the passes, the targets, the terrain mask and the sky grid.
    void reset();

private:
    friend struct testing::PresenterAccess;

    // The sky result: the map's cells' open-ray counts in an R8_UINT texture,
    // keyed by the terrain's content and the anchored grid. Shared with a
    // submission callback, which commits the key once the pass that wrote it
    // is submitted.
    struct SkyCache {
        explicit SkyCache(SDL_GPUDevice* device) : texture(nullptr, {.device = device}) {}

        wh::sdl::GPUTexture texture;
        std::int32_t columns = 0;
        std::int32_t rows = 0;
        bool valid = false;
        std::int32_t map_width = 0;
        std::int32_t map_height = 0;
        std::uint64_t content_revision = 0;
        std::int32_t anchor_column = 0;
        std::int32_t anchor_row = 0;
        std::int32_t grid_columns = 0;
        std::int32_t grid_rows = 0;
        std::int32_t cell = 0;
        std::uint64_t generation = 0;
        std::uint64_t builds = 0;
        std::uint64_t cells_updated = 0;
    };

    // The sky grid of the frame that prepare() got ready: where the picture
    // lies on the map, and the map's cells the grid holds.
    struct SkyView {
        // Whether the frame gave a map's terrain. Without one the sky's rays
        // read the picture's own casters.
        bool map_terrain = false;
        // What the frame changed of the terrain mask.
        TerrainMask::Change terrain{};
        std::int32_t left = 0;
        std::int32_t top = 0;
        std::int32_t map_width = 0;
        std::int32_t map_height = 0;
        std::int64_t last_map_column = 0;
        std::int64_t last_map_row = 0;
        std::int32_t anchor_column = 0;
        std::int32_t anchor_row = 0;
        std::int32_t columns = 0;
        std::int32_t rows = 0;
    };

    // The passes, made the first time a frame asks for global illumination.
    [[nodiscard]] std::expected<void, std::string> ensure();
    // The floating-point targets and the lit image, made again when the game
    // image was another size.
    [[nodiscard]] std::expected<void, std::string> fit(std::int32_t width, std::int32_t height, TextureMaker make);
    // The sky grid for a picture at `sky`'s place on the map, and its texture.
    [[nodiscard]] std::expected<void, std::string> fit_sky(const renderer::gpu::SkyTerrain& sky, TextureMaker make);
    // The frame's light field and the casters' distance field, which it gives.
    [[nodiscard]] std::expected<SDL_GPUTexture*, std::string> draw_light_field(SDL_GPUCommandBuffer* commands,
                                                                               const RadianceFrame& frame);
    // The sky grid's cells: all of them, those an edit of the terrain can
    // reach, or none when the cached ones stand.
    [[nodiscard]] std::expected<void, std::string> draw_sky(const wh::sdl::CommandBuffer& commands,
                                                            SDL_GPUTexture* casts);
    // The cascades' rays, merged from the furthest to the nearest, and the
    // nearest cascade's probes gathered from them.
    [[nodiscard]] std::expected<void, std::string> draw_probes(SDL_GPUCommandBuffer* commands,
                                                               const RadianceFrame& frame,
                                                               SDL_GPUTexture* distance_field);
    void fail(std::string reason);

    SDL_GPUDevice* device_ = nullptr;
    std::optional<std::string> error_;
    wh::sdl::GPUPipeline emission_;
    wh::sdl::GPUPipeline sky_;
    wh::sdl::GPUPipeline flood_;
    wh::sdl::GPUPipeline occupancy_;
    wh::sdl::GPUPipeline rays_;
    wh::sdl::GPUPipeline merge_;
    wh::sdl::GPUPipeline gather_;
    wh::sdl::GPUPipeline resolve_;
    // The floating-point targets: R16G16B16A16_FLOAT, except the
    // distance-field pair's R16G16_FLOAT (or R16G16B16A16_FLOAT when the GPU
    // does not support it). `emission_texture_` holds the frame's light
    // field, `sdf_a_` and `sdf_b_` the occluders' distance field
    // (ping-ponged), `probe_` the gathered nearest cascade's probes,
    // `raw_scratch_` the current cascade's raw ray entries, and `ping_a_` and
    // `ping_b_` the row-major atlases, run top down with separate ray and
    // merge passes writing the next lower cascade. `mask_` holds the
    // occupancy pyramid's masks in the chosen unsigned format. `lit_image_`
    // is the game image the cascades lit, R16G16B16A16_UINT as the image.
    wh::sdl::GPUTexture emission_texture_;
    wh::sdl::GPUTexture sdf_a_;
    wh::sdl::GPUTexture sdf_b_;
    wh::sdl::GPUTexture probe_;
    wh::sdl::GPUTexture ping_a_;
    wh::sdl::GPUTexture ping_b_;
    wh::sdl::GPUTexture raw_scratch_;
    std::array<wh::sdl::GPUTexture, 3> mask_;
    wh::sdl::GPUTexture lit_image_;
    SDL_GPUTextureFormat mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::optional<SDL_GPUTextureFormat> mask_format_override_;
    SDL_GPUTextureFormat sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::optional<SDL_GPUTextureFormat> sdf_format_override_;
    // The picture's size the targets were made for, and its cascades.
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
    std::array<RadianceCascade, RADIANCE_CASCADES> cascades_{};
    // The R8_UINT terrain mask, uploaded only when its bytes change, and the
    // map-anchored R8_UINT sky visibility grid at 4-pixel cells.
    TerrainMask terrain_;
    std::shared_ptr<SkyCache> sky_cache_;
    SkyView view_{};
};

}  // namespace wh::gpu
