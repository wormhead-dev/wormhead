// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/sky_grid.hh>

#include <packing.hh>
#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/sdl/messages.hh>

#include <algorithm>
#include <limits>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::SkyTerrain;
using wh::sdl::last_error;

// The pass's uniform block, the shader's cbuffer as rows of four words.
struct SkyUniforms {
    std::array<std::int32_t, 4> grid{};    // cells across, cells down, cell side, 0
    std::array<std::int32_t, 4> map{};     // terrain map width, height, 0, 0
    std::array<std::int32_t, 4> anchor{};  // first map cell column, row, 0, 0
    std::array<std::int32_t, 4> tiles{};   // 4x4 tiles across, down, 16x16 tiles across, down
    std::array<std::int32_t, 4> flags{};   // whether the tile hierarchies are usable, 0, 0, 0
};

// The sky's visibility grid: an R8_UINT open-ray count (0..16) per cell.
constexpr SDL_GPUTextureFormat SKY_FORMAT = SDL_GPU_TEXTUREFORMAT_R8_UINT;
constexpr SDL_GPUTextureUsageFlags SKY_USAGE = GAME_IMAGE_USAGE;
// The sky visibility grid's cells in pixels. Four-pixel cells keep diagonal
// edges and thin roofs sharp enough that the resolve pass's smooth cubic
// reconstruction shows no 8-pixel blocks. Caves, overhangs and pits dim the
// ambient of land and objects, never below the lighting's ambient floor.
constexpr std::int32_t SKY_CELL = 4;
// A sky grid wider or taller than this many cells is too large to cache for
// the whole map, so the cache holds only the viewport's cells instead.
constexpr std::int32_t MOST_SKY_SIDE = 2048;

}  // namespace

SkyGrid::SkyGrid(SDL_GPUDevice* device) : device_(device), terrain_(device), cache_(std::make_shared<Cache>(device)) {}

std::expected<void, std::string> SkyGrid::ensure() {
    if (pipeline_) {
        return {};
    }

    pipeline_ = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_SKY_PS, SKY_FORMAT);
    if (!pipeline_) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::string> SkyGrid::prepare(const wh::sdl::CommandBuffer& commands, std::int32_t width,
                                                  std::int32_t height, const SkyTerrain& sky, TextureMaker make) {
    // The sky's terrain mask: the frame's map terrain when provided, else
    // the renderer's view casts so fixtures without a map still shade.
    view_ = View{.map_terrain = has_sky_terrain(sky)};
    if (view_.map_terrain) {
        auto change = terrain_.update(commands, sky, make);
        if (!change) {
            return std::unexpected(std::move(change.error()));
        }

        view_.terrain = *change;
    }

    return fit(width, height, sky, make);
}

std::expected<void, std::string> SkyGrid::fit(std::int32_t width, std::int32_t height, const SkyTerrain& sky,
                                              TextureMaker make) {
    // The sky grid is aligned to map pixels. The whole map's cells are
    // preferred, so its result stays cached across camera movement; a map
    // too large for one texture falls back to the view's interpolated cell
    // range from one before it to two after it (-1/+2). Moving the camera
    // leaves the terrain's cells fixed. The grid texture is made before the
    // picture's lighting is decided, so a failure here still leaves the
    // full-colour path with the ordinary lighting.
    const bool map_terrain = view_.map_terrain;
    const std::int32_t cell = SKY_CELL;
    view_.left = map_terrain ? sky.left : 0;
    view_.top = map_terrain ? sky.top : 0;
    const auto as_int = [](std::int64_t value) {
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(value, std::numeric_limits<std::int32_t>::min(),
                                                                  std::numeric_limits<std::int32_t>::max()));
    };
    // The interpolated cell nearest a map pixel at `map_pixel`: the same
    // fixed-point cell coordinate the resolve shader uses.
    const auto cell_coordinate = [&](std::int64_t map_pixel) {
        const std::int64_t fixed = floor_div((map_pixel * 256) - (static_cast<std::int64_t>(cell - 1) * 128), cell);
        return floor_div(fixed, 256);
    };
    view_.map_width = map_terrain ? terrain_.width() : width;
    view_.map_height = map_terrain ? terrain_.height() : height;
    view_.last_map_column = std::max(view_.map_width - 1, 0) / cell;
    view_.last_map_row = std::max(view_.map_height - 1, 0) / cell;
    const std::int64_t whole_columns = view_.last_map_column + 1;
    const std::int64_t whole_rows = view_.last_map_row + 1;
    const bool whole_map = whole_columns <= MOST_SKY_SIDE && whole_rows <= MOST_SKY_SIDE;
    std::int64_t first_column = 0;
    std::int64_t last_column = view_.last_map_column;
    std::int64_t first_row = 0;
    std::int64_t last_row = view_.last_map_row;
    if (!whole_map) {
        // Resolve clamps every sampled map cell to the map's own cells, so
        // the grid holds only those clamped cells; a view outside the map
        // keeps sampling the map's edge cells instead of an open out-of-map
        // cell.
        first_column = std::clamp(cell_coordinate(view_.left) - 1, std::int64_t{0}, view_.last_map_column);
        last_column = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_.left) + width - 1) + 2,
                                 std::int64_t{0}, view_.last_map_column);
        first_row = std::clamp(cell_coordinate(view_.top) - 1, std::int64_t{0}, view_.last_map_row);
        last_row = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_.top) + height - 1) + 2, std::int64_t{0},
                              view_.last_map_row);
    }

    view_.columns = as_int(last_column - first_column + 1);
    view_.rows = as_int(last_row - first_row + 1);
    view_.anchor_column = as_int(first_column);
    view_.anchor_row = as_int(first_row);
    Cache& cache = *cache_;
    if (cache.texture == nullptr || cache.columns != view_.columns || cache.rows != view_.rows) {
        auto made = make_texture(device_, make, SKY_FORMAT, SKY_USAGE, view_.columns, view_.rows);
        if (!made) {
            return std::unexpected(std::move(made.error()));
        }

        cache.texture = std::move(*made);
        cache.columns = view_.columns;
        cache.rows = view_.rows;
        cache.valid = false;
    }

    return {};
}

std::expected<void, std::string> SkyGrid::draw(const wh::sdl::CommandBuffer& commands, SDL_GPUTexture* casts) {
    const bool map_terrain = view_.map_terrain;
    const std::int32_t cell = SKY_CELL;
    const std::int32_t sky_columns = view_.columns;
    const std::int32_t sky_rows = view_.rows;
    const std::int32_t map_width = view_.map_width;
    const std::int32_t map_height = view_.map_height;
    const std::int32_t anchor_column = view_.anchor_column;
    const std::int32_t anchor_row = view_.anchor_row;
    const std::uint64_t content_revision = map_terrain ? view_.terrain.content_revision : std::uint64_t{0};
    auto sky_cache = cache_;
    const bool sky_grid_matches =
        map_terrain && sky_cache->valid && sky_cache->texture != nullptr && sky_cache->columns == sky_columns &&
        sky_cache->rows == sky_rows && sky_cache->map_width == map_width && sky_cache->map_height == map_height &&
        sky_cache->anchor_column == anchor_column && sky_cache->anchor_row == anchor_row &&
        sky_cache->grid_columns == sky_columns && sky_cache->grid_rows == sky_rows && sky_cache->cell == cell;
    if (sky_grid_matches && sky_cache->content_revision == content_revision) {
        return {};
    }

    const SkyUniforms uniforms{
        .grid = {sky_columns, sky_rows, cell, 0},
        .map = {map_width, map_height, 0, 0},
        .anchor = {anchor_column, anchor_row, 0, 0},
        .tiles = {map_terrain ? terrain_.fine_width() : 0, map_terrain ? terrain_.fine_height() : 0,
                  map_terrain ? terrain_.coarse_width() : 0, map_terrain ? terrain_.coarse_height() : 0},
        .flags = {map_terrain ? 1 : 0, 0, 0, 0}};
    const std::array<SDL_GPUTexture*, 3> textures{map_terrain ? terrain_.texture() : casts,
                                                  map_terrain ? terrain_.fine() : casts,
                                                  map_terrain ? terrain_.coarse() : casts};
    bool scheduled = false;
    bool pass_ran = false;
    std::uint64_t pass_cells = 0;
    if (map_terrain && sky_cache->texture != nullptr && sky_cache->columns == sky_columns &&
        sky_cache->rows == sky_rows) {
        // An edited terrain changes only the sky cells whose rays can reach
        // the dirty pixels: starting columns within 256 pixels horizontally
        // and starting rows between the dirty rows and 256 pixels below them.
        const TerrainMask::Rect& dirty = view_.terrain.dirty;
        const std::int64_t reach = 256 + (2 * static_cast<std::int64_t>(cell));
        const std::int64_t affected_left = std::max<std::int64_t>(0, floor_div(dirty.left - reach, cell));
        const std::int64_t affected_right =
            std::min<std::int64_t>(view_.last_map_column, floor_div(dirty.right + reach, cell));
        const std::int64_t affected_top =
            std::max<std::int64_t>(0, floor_div(dirty.top - (2 * static_cast<std::int64_t>(cell)), cell));
        const std::int64_t affected_bottom =
            std::min<std::int64_t>(view_.last_map_row, floor_div(dirty.bottom + reach, cell));
        const std::int64_t cached_last_column = anchor_column + sky_columns - 1;
        const std::int64_t cached_last_row = anchor_row + sky_rows - 1;
        const std::int64_t update_left = std::max(affected_left, static_cast<std::int64_t>(anchor_column));
        const std::int64_t update_top = std::max(affected_top, static_cast<std::int64_t>(anchor_row));
        const std::int64_t update_right = std::min(affected_right, cached_last_column);
        const std::int64_t update_bottom = std::min(affected_bottom, cached_last_row);
        if (view_.terrain.content && sky_grid_matches && update_right >= update_left && update_bottom >= update_top) {
            const auto local_left = static_cast<std::int32_t>(update_left - anchor_column);
            const auto local_top = static_cast<std::int32_t>(update_top - anchor_row);
            const auto local_width = static_cast<std::int32_t>(update_right - update_left + 1);
            const auto local_height = static_cast<std::int32_t>(update_bottom - update_top + 1);
            const SDL_GPUViewport viewport{.x = static_cast<float>(local_left),
                                           .y = static_cast<float>(local_top),
                                           .w = static_cast<float>(local_width),
                                           .h = static_cast<float>(local_height),
                                           .min_depth = 0.0F,
                                           .max_depth = 1.0F};
            if (auto done = draw_full(commands.get(),
                                      {.target = sky_cache->texture.get(),
                                       .pipeline = pipeline_.get(),
                                       .width = local_width,
                                       .height = local_height,
                                       .textures = textures,
                                       .cycle = false,
                                       .load = true,
                                       .viewport = &viewport},
                                      uniforms);
                !done) {
                return done;
            }

            pass_ran = true;
            pass_cells = static_cast<std::uint64_t>(local_width) * static_cast<std::uint64_t>(local_height);
            scheduled = true;
        } else if (view_.terrain.content && sky_grid_matches) {
            // The edit cannot affect any cell in the cached viewport grid;
            // only the content revision advances.
            scheduled = true;
        }
    }

    if (!scheduled) {
        // Cycling the sky grid invalidates its old contents until this frame
        // is submitted.
        sky_cache->valid = false;
        if (auto done = draw_full(commands.get(),
                                  {.target = sky_cache->texture.get(),
                                   .pipeline = pipeline_.get(),
                                   .width = sky_columns,
                                   .height = sky_rows,
                                   .textures = textures},
                                  uniforms);
            !done) {
            return done;
        }

        pass_ran = true;
        pass_cells = static_cast<std::uint64_t>(sky_columns) * static_cast<std::uint64_t>(sky_rows);
    }

    if (!map_terrain) {
        sky_cache->valid = false;
        return {};
    }

    const std::uint64_t generation = ++sky_cache->generation;
    commands.after_submit([sky_cache, generation, map_width, map_height, content_revision, anchor_column, anchor_row,
                           sky_columns, sky_rows, pass_ran, pass_cells] {
        if (sky_cache->generation != generation) {
            return;
        }

        sky_cache->valid = true;
        sky_cache->map_width = map_width;
        sky_cache->map_height = map_height;
        sky_cache->content_revision = content_revision;
        sky_cache->anchor_column = anchor_column;
        sky_cache->anchor_row = anchor_row;
        sky_cache->grid_columns = sky_columns;
        sky_cache->grid_rows = sky_rows;
        sky_cache->cell = SKY_CELL;
        if (pass_ran) {
            ++sky_cache->builds;
            sky_cache->cells_updated += pass_cells;
        }
    });
    return {};
}

SkyGridRows SkyGrid::rows() const {
    return {.grid = {view_.columns, view_.rows, SKY_CELL, 0},
            .anchor = {view_.left, view_.top, view_.anchor_column, view_.anchor_row},
            .map = {view_.map_width, view_.map_height, 0, 0}};
}

void SkyGrid::reset() {
    pipeline_.reset();
    terrain_ = TerrainMask(device_);
    cache_ = std::make_shared<Cache>(device_);
}

}  // namespace wh::gpu
