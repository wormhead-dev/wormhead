// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/bloom_pass.hh>

#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/sdl/messages.hh>

#include <algorithm>
#include <array>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::Bloom;
using wh::sdl::GPUPipeline;
using wh::sdl::GPUTexture;
using wh::sdl::last_error;

// The coarse grid: 32-bit channels, so bright sums cannot overflow.
constexpr SDL_GPUTextureFormat BLOOM_GRID_FORMAT = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT;
constexpr SDL_GPUTextureUsageFlags BLOOM_GRID_USAGE = GAME_IMAGE_USAGE;

// The passes' uniform blocks, as std140 and HLSL both lay them out: rows of
// four words.
struct BloomSourceUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::uint32_t, 4> setting{};
};

struct BlurUniforms {
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> along{};
};

struct BloomUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::uint32_t, 4> setting{};
};

// One blur pass's uniforms: the grid's shape, the radius and the axis.
BlurUniforms blur_uniforms(std::int32_t columns, std::int32_t rows, std::int32_t radius, bool across) {
    return {.grid = {columns, rows, 0, 0}, .along = {radius, across ? 1 : 0, 0, 0}};
}

}  // namespace

std::optional<Bloom> bloom_look(const std::optional<Bloom>& asked) {
    if (!asked || asked->strength == 0) {
        return std::nullopt;
    }

    return Bloom{.threshold = std::min(asked->threshold, renderer::gpu::MOST_BLOOM_THRESHOLD),
                 .cell = std::clamp(asked->cell, 1, renderer::gpu::MOST_BLOOM_CELL),
                 .radius = std::clamp(asked->radius, 0, renderer::gpu::MOST_GLOW_RADIUS),
                 .strength = std::min(asked->strength, renderer::gpu::MOST_BLOOM_STRENGTH)};
}

BloomPass::BloomPass(SDL_GPUDevice* device)
    : device_(device)
    , source_(nullptr, {.device = device})
    , blur_(nullptr, {.device = device})
    , add_(nullptr, {.device = device})
    , bloomed_(nullptr, {.device = device})
    , grid_(nullptr, {.device = device})
    , grid_other_(nullptr, {.device = device}) {}

std::expected<void, std::string> BloomPass::prepare(std::int32_t width, std::int32_t height, const Bloom& look,
                                                    TextureMaker make) {
    if (!bloomed_) {
        auto made = make_texture(device_, make, GAME_IMAGE_FORMAT, GAME_IMAGE_USAGE, width, height);
        if (!made) {
            return std::unexpected(std::move(made.error()));
        }

        bloomed_ = std::move(*made);
    }

    if (auto ready = ensure(); !ready) {
        return ready;
    }

    return fit_grid(renderer::gpu::grid_cells(width, look.cell), renderer::gpu::grid_cells(height, look.cell), make);
}

std::expected<void, std::string> BloomPass::ensure() {
    if (add_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, BLOOM_GRID_FORMAT, SDL_GPU_TEXTURETYPE_2D, BLOOM_GRID_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the bloom grid");
    }

    GPUPipeline source = make_pipeline(device_, shaders::QUAD_VS, shaders::BLOOM_SOURCE_PS, BLOOM_GRID_FORMAT);
    if (!source) {
        return std::unexpected(last_error());
    }

    GPUPipeline blur = make_pipeline(device_, shaders::QUAD_VS, shaders::BLUR_PS, BLOOM_GRID_FORMAT);
    if (!blur) {
        return std::unexpected(last_error());
    }

    GPUPipeline add = make_pipeline(device_, shaders::QUAD_VS, shaders::BLOOM_PS, GAME_IMAGE_FORMAT);
    if (!add) {
        return std::unexpected(last_error());
    }

    source_ = std::move(source);
    blur_ = std::move(blur);
    add_ = std::move(add);
    return {};
}

std::expected<void, std::string> BloomPass::fit_grid(std::int32_t columns, std::int32_t rows, TextureMaker make) {
    if (grid_ && grid_width_ == columns && grid_height_ == rows) {
        return {};
    }

    auto made_grid = make_texture(device_, make, BLOOM_GRID_FORMAT, BLOOM_GRID_USAGE, columns, rows);
    if (!made_grid) {
        return std::unexpected(std::move(made_grid.error()));
    }

    auto made_other = make_texture(device_, make, BLOOM_GRID_FORMAT, BLOOM_GRID_USAGE, columns, rows);
    if (!made_other) {
        return std::unexpected(std::move(made_other.error()));
    }

    grid_ = std::move(*made_grid);
    grid_other_ = std::move(*made_other);
    grid_width_ = columns;
    grid_height_ = rows;
    return {};
}

std::expected<SDL_GPUTexture*, std::string> BloomPass::draw(SDL_GPUCommandBuffer* commands, const BloomSource& source,
                                                            const Bloom& look) const {
    const std::int32_t columns = grid_width_;
    const std::int32_t rows = grid_height_;
    // The bright part of the picture, summed into the grid's cells.
    const std::array<SDL_GPUTexture*, 2> source_textures{source.picture, source.layers};
    if (auto done = draw_full(commands,
                              {.target = grid_.get(),
                               .pipeline = source_.get(),
                               .width = columns,
                               .height = rows,
                               .textures = source_textures},
                              BloomSourceUniforms{.image = {source.width, source.height, 0, 0},
                                                  .grid = {columns, rows, look.cell, 0},
                                                  .setting = {look.threshold, source.radiometric ? 1U : 0U, 0, 0}});
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    const std::array<SDL_GPUTexture*, 1> across_source{grid_.get()};
    if (auto done = draw_full(commands,
                              {.target = grid_other_.get(),
                               .pipeline = blur_.get(),
                               .width = columns,
                               .height = rows,
                               .textures = across_source},
                              blur_uniforms(columns, rows, look.radius, true));
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    const std::array<SDL_GPUTexture*, 1> down_source{grid_other_.get()};
    if (auto done = draw_full(
            commands,
            {.target = grid_.get(), .pipeline = blur_.get(), .width = columns, .height = rows, .textures = down_source},
            blur_uniforms(columns, rows, look.radius, false));
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    // The blurred grid added back at the look's strength.
    const std::array<SDL_GPUTexture*, 3> add_textures{source.picture, source.layers, grid_.get()};
    if (auto done = draw_full(commands,
                              {.target = bloomed_.get(),
                               .pipeline = add_.get(),
                               .width = source.width,
                               .height = source.height,
                               .textures = add_textures},
                              BloomUniforms{.image = {source.width, source.height, 0, 0},
                                            .grid = {columns, rows, look.cell, 0},
                                            .setting = {look.strength, 0, 0, 0}});
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    return bloomed_.get();
}

void BloomPass::reset() {
    source_.reset();
    blur_.reset();
    add_.reset();
    bloomed_.reset();
    grid_.reset();
    grid_other_.reset();
    grid_width_ = 0;
    grid_height_ = 0;
}

}  // namespace wh::gpu
