// SPDX-License-Identifier: GPL-3.0-or-later
// The sky's light over the map, for global illumination: a grid of cells
// that each count their open rays to the sky through the map's terrain.
#pragma once

#include <colour/colour_pass.hh>
#include <colour/terrain_mask.hh>

#include <wh/renderer/gpu/effects.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// What the pass that lights the game image reads of the grid, as its uniform
// rows.
struct SkyGridRows {
    // Cells across, cells down, a cell's side, 0.
    std::array<std::int32_t, 4> grid{};
    // The picture's left and top on the map, the grid's first map cell
    // column and row.
    std::array<std::int32_t, 4> anchor{};
    // The terrain map's width and height, 0, 0.
    std::array<std::int32_t, 4> map{};
};

// The map-anchored grid of sky visibility at 4-pixel cells, and the R8_UINT
// terrain mask its rays read, which is uploaded only when its bytes change.
// The cells are kept from frame to frame. For a map whose grid fits one
// texture, moving the camera draws none again, and an edit of the terrain
// draws only those its pixels can reach.
class SkyGrid {
public:
    explicit SkyGrid(SDL_GPUDevice* device);

    // The grid's pass, made the first time.
    [[nodiscard]] std::expected<void, std::string> ensure();

    // Gets the grid ready for a frame of a `width` by `height` picture at
    // `sky`'s place on the map: the terrain mask brought up to `sky` in a
    // copy pass of `commands`, and the grid's texture.
    [[nodiscard]] std::expected<void, std::string> prepare(const wh::sdl::CommandBuffer& commands, std::int32_t width,
                                                           std::int32_t height, const renderer::gpu::SkyTerrain& sky,
                                                           TextureMaker make);

    // Records the pass for the grid's cells into `commands`, after a
    // prepare(): all of them, those an edit of the terrain can reach, or
    // none when the cached ones stand. A frame without a map's terrain reads
    // `casts`, the picture's own casters.
    [[nodiscard]] std::expected<void, std::string> draw(const wh::sdl::CommandBuffer& commands, SDL_GPUTexture* casts);

    // The grid's cells, and where the prepared frame's picture lies on them.
    [[nodiscard]] SDL_GPUTexture* texture() const { return cache_->texture.get(); }

    [[nodiscard]] SkyGridRows rows() const;

    // Releases the pass, the grid and the terrain mask.
    void reset();

private:
    friend struct testing::PresenterAccess;

    // The grid's result: the map's cells' open-ray counts in an R8_UINT texture,
    // keyed by the terrain's content and the anchored grid. Shared with a
    // submission callback, which commits the key once the pass that wrote it
    // is submitted.
    struct Cache {
        explicit Cache(SDL_GPUDevice* device) : texture(nullptr, {.device = device}) {}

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

    // The grid of the frame that prepare() got ready: where the picture
    // lies on the map, and the map's cells the grid holds.
    struct View {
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

    // The grid for a `width` by `height` picture at `sky`'s place on the map,
    // and its texture.
    [[nodiscard]] std::expected<void, std::string> fit(std::int32_t width, std::int32_t height,
                                                       const renderer::gpu::SkyTerrain& sky, TextureMaker make);

    SDL_GPUDevice* device_ = nullptr;
    wh::sdl::GPUPipeline pipeline_;
    TerrainMask terrain_;
    std::shared_ptr<Cache> cache_;
    View view_{};
};

}  // namespace wh::gpu
