// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/radiance_cascades.hh>

#include <packing.hh>
#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_rect.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::SkyTerrain;
using wh::sdl::GPUPipeline;
using wh::sdl::GPUTexture;
using wh::sdl::last_error;

// The passes' uniform blocks, each a shader's cbuffer as rows of four words,
// as resolve.hlsl's are.
struct EmissionUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::uint32_t, 4> light_limits{};
};

struct SkyUniforms {
    std::array<std::int32_t, 4> grid{};    // cells across, cells down, cell side, 0
    std::array<std::int32_t, 4> map{};     // terrain map width, height, 0, 0
    std::array<std::int32_t, 4> anchor{};  // first map cell column, row, 0, 0
    std::array<std::int32_t, 4> tiles{};   // 4x4 tiles across, down, 16x16 tiles across, down
    std::array<std::int32_t, 4> flags{};   // whether the tile hierarchies are usable, 0, 0, 0
};

struct FloodUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> jump{};
};

struct OccupancyUniforms {
    std::array<std::int32_t, 4> source{};
};

struct RaysUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> cascade{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> layout{};
    std::array<std::int32_t, 4> clip{};
};

struct MergeUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> lower{};
    std::array<std::int32_t, 4> upper{};
    std::array<std::int32_t, 4> spacing{};
};

struct GatherUniforms {
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> layout{};
};

struct CascadeResolveUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> probes{};
    std::array<std::uint32_t, 4> light_rig{};
    std::array<std::uint32_t, 4> light_limits{};
    std::array<std::int32_t, 4> particle_count{};
    std::array<std::uint32_t, 4> fade{};
    std::array<std::int32_t, 4> sky_grid{};    // cells across, cells down, cell side, 0
    std::array<std::int32_t, 4> sky_anchor{};  // map left, top at picture 0, first map cell column, row
    std::array<std::int32_t, 4> sky_map{};     // terrain map width, height, 0, 0
};

// The cascades' targets: half-precision floats, drawn and read as storage
// textures.
constexpr SDL_GPUTextureFormat TARGET_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
constexpr SDL_GPUTextureUsageFlags TARGET_USAGE = GAME_IMAGE_USAGE;
// The sky's visibility grid: an R8_UINT open-ray count (0..16) per cell.
constexpr SDL_GPUTextureFormat SKY_FORMAT = SDL_GPU_TEXTUREFORMAT_R8_UINT;
constexpr SDL_GPUTextureUsageFlags SKY_USAGE = GAME_IMAGE_USAGE;
// The cascades' fixed quality: probes every 4 pixels in the nearest cascade,
// 8 rays a probe, and intervals of 4, 16, 64, 256 and 1024 pixels, each
// starting where the one before ends. The probes halve in each direction and
// the rays quadruple per cascade, so each cascade's atlas is the same size.
// The deepest interval reaches 1364 pixels, past the longest light's radius
// (MOST_LIGHT_RADIUS, 1024). All coordinates are the renderer target's pixels
// (the view or zoomed world picture) and its lights are in them too; running
// over a whole map needs map-sized index, layer and cast planes and map-space
// lights, with the resolve sampling each view pixel at the camera's map
// offset.
constexpr std::int32_t PROBE_SPACING = 4;
constexpr std::int32_t INTERVAL = 4;
constexpr std::int32_t RAYS = 8;
constexpr std::int32_t ATLAS_WIDTH = 1024;
constexpr std::int32_t MOST_TEXTURE_SIDE = 16384;
// The cascades' own lighting rig: let lights rise past the ordinary rig's
// ceiling, and give the background at least this base share of them (the
// exposed backdrop opens further in rc_resolve), so the effect reads clearly
// against the ambient while the open world stays under the same sky.
// MOST_CASCADE_LIGHT is the cascades' fixed channel ceiling, independent of
// the ordinary lighting's `most`.
constexpr std::uint32_t BACK_SHARE = 192;
constexpr std::uint32_t MOST_CASCADE_LIGHT = 768;
// The sky visibility grid's cells in pixels. Four-pixel cells keep diagonal
// edges and thin roofs sharp enough that the resolve pass's smooth cubic
// reconstruction shows no 8-pixel blocks. Caves, overhangs and pits dim the
// ambient of land and objects, never below the lighting's ambient floor.
constexpr std::int32_t SKY_CELL = 4;
// A sky grid wider or taller than this many cells is too large to cache for
// the whole map, so the cache holds only the viewport's cells instead.
constexpr std::int32_t MOST_SKY_SIDE = 2048;

// The cascade `index`'s shape for a `width` by `height` picture, or none when
// its atlas would not fit a GPU texture.
std::optional<RadianceCascade> cascade_shape(std::int32_t width, std::int32_t height, std::int32_t index) {
    if (width <= 0 || height <= 0 || index < 0 || index >= RADIANCE_CASCADES) {
        return std::nullopt;
    }

    std::int64_t start = 0;
    std::int64_t length = INTERVAL;
    for (std::int32_t step = 0; step < index; ++step) {
        start += length;
        length *= 4;
    }

    const std::int64_t spacing = static_cast<std::int64_t>(PROBE_SPACING) << index;
    const std::int64_t rays = static_cast<std::int64_t>(RAYS) << (index * 2);
    const std::int64_t probes_x = (static_cast<std::int64_t>(width) + spacing - 1) / spacing;
    const std::int64_t probes_y = (static_cast<std::int64_t>(height) + spacing - 1) / spacing;
    const std::int64_t total = probes_x * probes_y * rays;
    if (total <= 0 || total > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }

    constexpr std::int64_t WIDE_ATLAS_WIDTH = ATLAS_WIDTH;
    const std::int64_t atlas_height = (total + WIDE_ATLAS_WIDTH - 1) / WIDE_ATLAS_WIDTH;
    if (atlas_height > MOST_TEXTURE_SIDE) {
        return std::nullopt;
    }

    return RadianceCascade{.spacing = static_cast<std::int32_t>(spacing),
                           .start = static_cast<std::int32_t>(start),
                           .end = static_cast<std::int32_t>(start + length),
                           .rays = static_cast<std::int32_t>(rays),
                           .probes_x = static_cast<std::int32_t>(probes_x),
                           .probes_y = static_cast<std::int32_t>(probes_y),
                           .atlas_width = static_cast<std::int32_t>(WIDE_ATLAS_WIDTH),
                           .atlas_height = static_cast<std::int32_t>(atlas_height),
                           .total = static_cast<std::int32_t>(total)};
}

// A cascades' target `width` by `height` pixels.
std::expected<GPUTexture, std::string> make_target(SDL_GPUDevice* device, TextureMaker make, std::int32_t width,
                                                   std::int32_t height) {
    return make_texture(device, make, TARGET_FORMAT, TARGET_USAGE, width, height);
}

}  // namespace

RadianceCascades::RadianceCascades(SDL_GPUDevice* device)
    : device_(device)
    , terrain_(device)
    , sky_cache_(std::make_shared<SkyCache>(device)) {}

bool RadianceCascades::prepare(const wh::sdl::CommandBuffer& commands, std::int32_t width, std::int32_t height,
                               const SkyTerrain& sky, TextureMaker make) {
    if (error_) {
        return false;
    }

    if (auto ready = ensure(); !ready) {
        fail(std::move(ready.error()));
        return false;
    }

    if (auto fitted = fit(width, height, make); !fitted) {
        fail(std::move(fitted.error()));
        return false;
    }

    // The sky's terrain mask: the frame's map terrain when provided, else
    // the renderer's view casts so fixtures without a map still shade.
    view_ = SkyView{.map_terrain = has_sky_terrain(sky)};
    if (view_.map_terrain) {
        auto change = terrain_.update(commands, sky, make);
        if (!change) {
            fail(std::move(change.error()));
            return false;
        }

        view_.terrain = *change;
    }

    if (auto fitted = fit_sky(sky, make); !fitted) {
        fail(std::move(fitted.error()));
        return false;
    }

    return true;
}

std::expected<void, std::string> RadianceCascades::ensure() {
    if (resolve_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, TARGET_FORMAT, SDL_GPU_TEXTURETYPE_2D, TARGET_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' image");
    }

    GPUPipeline emission = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_EMISSION_PS, TARGET_FORMAT);
    if (!emission) {
        return std::unexpected(last_error());
    }

    GPUPipeline sky = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_SKY_PS, SKY_FORMAT);
    if (!sky) {
        return std::unexpected(last_error());
    }

    const auto supports = [&](SDL_GPUTextureFormat format) {
        return SDL_GPUTextureSupportsFormat(device_, format, SDL_GPU_TEXTURETYPE_2D, GAME_IMAGE_USAGE);
    };
    mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    if (mask_format_override_) {
        if (supports(*mask_format_override_)) {
            mask_format_ = *mask_format_override_;
        }
    } else if (supports(SDL_GPU_TEXTUREFORMAT_R16_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R16_UINT;
    } else if (supports(SDL_GPU_TEXTUREFORMAT_R32_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R32_UINT;
    } else if (supports(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
    }

    if (mask_format_ == SDL_GPU_TEXTUREFORMAT_INVALID) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' occupancy pyramid");
    }

    GPUPipeline occupancy = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_OCCUPANCY_PS, mask_format_);
    if (!occupancy) {
        return std::unexpected(last_error());
    }

    sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    if (sdf_format_override_) {
        if (supports(*sdf_format_override_)) {
            sdf_format_ = *sdf_format_override_;
        }
    } else if (supports(SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT)) {
        sdf_format_ = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
    } else if (supports(TARGET_FORMAT)) {
        sdf_format_ = TARGET_FORMAT;
    }

    if (sdf_format_ == SDL_GPU_TEXTUREFORMAT_INVALID) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' distance field");
    }

    GPUPipeline flood = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_FLOOD_PS, sdf_format_);
    if (!flood) {
        return std::unexpected(last_error());
    }

    GPUPipeline rays = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_RAYS_PS, TARGET_FORMAT);
    if (!rays) {
        return std::unexpected(last_error());
    }

    GPUPipeline merge = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_MERGE_PS, TARGET_FORMAT);
    if (!merge) {
        return std::unexpected(last_error());
    }

    GPUPipeline gather = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_GATHER_PS, TARGET_FORMAT);
    if (!gather) {
        return std::unexpected(last_error());
    }

    GPUPipeline resolve = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_RESOLVE_PS, GAME_IMAGE_FORMAT);
    if (!resolve) {
        return std::unexpected(last_error());
    }

    emission_ = std::move(emission);
    sky_ = std::move(sky);
    flood_ = std::move(flood);
    occupancy_ = std::move(occupancy);
    rays_ = std::move(rays);
    merge_ = std::move(merge);
    gather_ = std::move(gather);
    resolve_ = std::move(resolve);
    return {};
}

std::expected<void, std::string> RadianceCascades::fit(std::int32_t width, std::int32_t height, TextureMaker make) {
    const bool fits = width_ == width && height_ == height && emission_texture_ && sdf_a_ && sdf_b_ && probe_ &&
                      ping_a_ && ping_b_ && raw_scratch_ && mask_.at(0) && mask_.at(1) && mask_.at(2) && lit_image_;
    if (fits) {
        return {};
    }

    std::array<RadianceCascade, RADIANCE_CASCADES> cascades{};
    for (std::int32_t index = 0; index < RADIANCE_CASCADES; ++index) {
        const std::optional<RadianceCascade> found = cascade_shape(width, height, index);
        if (!found) {
            return std::unexpected("the radiance cascades don't fit this picture");
        }

        cascades.at(static_cast<std::size_t>(index)) = *found;
    }

    auto emission = make_target(device_, make, width, height);
    if (!emission) {
        return std::unexpected(emission.error());
    }

    auto sdf_a = make_texture(device_, make, sdf_format_, GAME_IMAGE_USAGE, width, height);
    if (!sdf_a) {
        return std::unexpected(sdf_a.error());
    }

    auto sdf_b = make_texture(device_, make, sdf_format_, GAME_IMAGE_USAGE, width, height);
    if (!sdf_b) {
        return std::unexpected(sdf_b.error());
    }

    const RadianceCascade& first = cascades.at(0);
    auto probe = make_target(device_, make, first.probes_x, first.probes_y);
    if (!probe) {
        return std::unexpected(probe.error());
    }

    std::int32_t atlas_height = 0;
    for (const RadianceCascade& cascade : cascades) {
        atlas_height = std::max(atlas_height, cascade.atlas_height);
    }

    auto ping_a = make_target(device_, make, ATLAS_WIDTH, atlas_height);
    if (!ping_a) {
        return std::unexpected(ping_a.error());
    }

    auto ping_b = make_target(device_, make, ATLAS_WIDTH, atlas_height);
    if (!ping_b) {
        return std::unexpected(ping_b.error());
    }

    auto raw_scratch = make_target(device_, make, ATLAS_WIDTH, atlas_height);
    if (!raw_scratch) {
        return std::unexpected(raw_scratch.error());
    }

    std::array<GPUTexture, 3> masks;
    std::int32_t mask_width = width;
    std::int32_t mask_height = height;
    for (GPUTexture& mask : masks) {
        mask_width = (mask_width + 3) / 4;
        mask_height = (mask_height + 3) / 4;
        auto made = make_texture(device_, make, mask_format_, GAME_IMAGE_USAGE, mask_width, mask_height);
        if (!made) {
            return std::unexpected(made.error());
        }

        mask = std::move(*made);
    }

    auto lit = make_texture(device_, make, GAME_IMAGE_FORMAT, GAME_IMAGE_USAGE, width, height);
    if (!lit) {
        return std::unexpected(lit.error());
    }

    emission_texture_ = std::move(*emission);
    sdf_a_ = std::move(*sdf_a);
    sdf_b_ = std::move(*sdf_b);
    probe_ = std::move(*probe);
    ping_a_ = std::move(*ping_a);
    ping_b_ = std::move(*ping_b);
    raw_scratch_ = std::move(*raw_scratch);
    mask_ = std::move(masks);
    lit_image_ = std::move(*lit);
    width_ = width;
    height_ = height;
    cascades_ = cascades;
    return {};
}

std::expected<void, std::string> RadianceCascades::fit_sky(const SkyTerrain& sky, TextureMaker make) {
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
    view_.map_width = map_terrain ? terrain_.width() : width_;
    view_.map_height = map_terrain ? terrain_.height() : height_;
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
        last_column = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_.left) + width_ - 1) + 2,
                                 std::int64_t{0}, view_.last_map_column);
        first_row = std::clamp(cell_coordinate(view_.top) - 1, std::int64_t{0}, view_.last_map_row);
        last_row = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_.top) + height_ - 1) + 2, std::int64_t{0},
                              view_.last_map_row);
    }

    view_.columns = as_int(last_column - first_column + 1);
    view_.rows = as_int(last_row - first_row + 1);
    view_.anchor_column = as_int(first_column);
    view_.anchor_row = as_int(first_row);
    SkyCache& cache = *sky_cache_;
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

std::expected<SDL_GPUTexture*, std::string> RadianceCascades::draw(const wh::sdl::CommandBuffer& commands,
                                                                   const RadianceFrame& frame) {
    SDL_GPUCommandBuffer* recorded = commands.get();
    SDL_GPUTexture* distance_field = sdf_a_.get();
    if (frame.lights.emits) {
        auto field = draw_light_field(recorded, frame);
        if (!field) {
            return std::unexpected(std::move(field.error()));
        }

        distance_field = *field;
    }

    if (auto done = draw_sky(commands, frame.casts); !done) {
        return std::unexpected(std::move(done.error()));
    }

    if (frame.lights.emits) {
        if (auto done = draw_probes(recorded, frame, distance_field); !done) {
            return std::unexpected(std::move(done.error()));
        }
    }

    const RadianceCascade& first = cascades_.at(0);
    std::array<std::uint32_t, 4> rig = lighting_rig(frame.lighting);
    rig.at(3) = std::max(rig.at(3), BACK_SHARE);
    const CascadeResolveUniforms uniforms{.image = {width_, height_, most_channel(frame.bloom), 0},
                                          .probes = {first.spacing, first.probes_x, first.probes_y, 0},
                                          .light_rig = rig,
                                          .light_limits = {MOST_CASCADE_LIGHT, frame.lights.emits ? 1U : 0U, 0U, 0U},
                                          .particle_count = frame.particles,
                                          .fade = frame.fade,
                                          .sky_grid = {view_.columns, view_.rows, SKY_CELL, 0},
                                          .sky_anchor = {view_.left, view_.top, view_.anchor_column, view_.anchor_row},
                                          .sky_map = {view_.map_width, view_.map_height, 0, 0}};
    const std::array<SDL_GPUTexture*, 4> textures{frame.image, frame.layers, probe_.get(), sky_cache_->texture.get()};
    const std::array<SDL_GPUBuffer*, 1> buffers{frame.particle_words};
    if (auto done = draw_full(recorded,
                              {.target = lit_image_.get(),
                               .pipeline = resolve_.get(),
                               .width = width_,
                               .height = height_,
                               .textures = textures,
                               .buffers = buffers},
                              uniforms);
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    return lit_image_.get();
}

std::expected<SDL_GPUTexture*, std::string> RadianceCascades::draw_light_field(SDL_GPUCommandBuffer* commands,
                                                                               const RadianceFrame& frame) {
    const std::int32_t width = width_;
    const std::int32_t height = height_;
    const LightWords& lights = frame.lights;
    const EmissionUniforms emission{
        .image = {width, height, 0, 0},
        .light_limits = {0U, static_cast<std::uint32_t>(lights.count), 0U, lights.records_offset}};
    const std::array<SDL_GPUBuffer*, 1> emission_buffers{frame.light_words};
    const std::int32_t emission_left = std::clamp(lights.left, 0, width);
    const std::int32_t emission_top = std::clamp(lights.top, 0, height);
    const auto emission_right =
        static_cast<std::int32_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(lights.right) + 1, 0, width));
    const auto emission_bottom =
        static_cast<std::int32_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(lights.bottom) + 1, 0, height));
    if (emission_right > emission_left && emission_bottom > emission_top) {
        const SDL_Rect emission_scissor{.x = emission_left,
                                        .y = emission_top,
                                        .w = emission_right - emission_left,
                                        .h = emission_bottom - emission_top};
        if (auto done = draw_full(commands,
                                  {.target = emission_texture_.get(),
                                   .pipeline = emission_.get(),
                                   .width = width,
                                   .height = height,
                                   .buffers = emission_buffers,
                                   .scissor = &emission_scissor},
                                  emission);
            !done) {
            return std::unexpected(std::move(done.error()));
        }
    }

    // The occupancy pyramid: 4x4 pixel bitmasks, then 16x16 and 64x64
    // masks of non-empty children, built from the frame's caster mask.
    SDL_GPUTexture* mask_source = frame.casts;
    std::int32_t mask_source_width = width;
    std::int32_t mask_source_height = height;
    for (const GPUTexture& mask : mask_) {
        const std::int32_t mask_width = (mask_source_width + 3) / 4;
        const std::int32_t mask_height = (mask_source_height + 3) / 4;
        const std::array<SDL_GPUTexture*, 1> occupancy_textures{mask_source};
        if (auto done = draw_full(commands,
                                  {.target = mask.get(),
                                   .pipeline = occupancy_.get(),
                                   .width = mask_width,
                                   .height = mask_height,
                                   .textures = occupancy_textures},
                                  OccupancyUniforms{.source = {mask_source_width, mask_source_height, 0, 0}});
            !done) {
            return std::unexpected(std::move(done.error()));
        }

        mask_source = mask.get();
        mask_source_width = mask_width;
        mask_source_height = mask_height;
    }

    std::int32_t jump = 1;
    const std::int32_t limit = std::max(width, height);
    while (jump <= limit / 2) {
        jump *= 2;
    }

    // The first flood seeds from the caster mask; later passes refine the
    // nearest offset. Each ping-pong target recycles at most once per frame;
    // later writes into it reuse its backing.
    const auto flood = [&](SDL_GPUTexture* target, SDL_GPUTexture* from, std::int32_t step, bool seed, bool fresh) {
        const std::array<SDL_GPUTexture*, 2> flood_textures{from, frame.casts};
        return draw_full(commands,
                         {.target = target,
                          .pipeline = flood_.get(),
                          .width = width,
                          .height = height,
                          .textures = flood_textures,
                          .cycle = fresh},
                         FloodUniforms{.image = {width, height, 0, 0}, .jump = {step, seed ? 1 : 0, 0, 0}});
    };
    if (auto done = flood(sdf_a_.get(), sdf_b_.get(), jump, true, true); !done) {
        return std::unexpected(std::move(done.error()));
    }

    SDL_GPUTexture* sdf_from = sdf_a_.get();
    bool sdf_a_written = true;
    bool sdf_b_written = false;
    SDL_GPUTexture* sdf_to = sdf_b_.get();
    for (jump /= 2; jump >= 1; jump /= 2) {
        const bool fresh = sdf_to == sdf_b_.get() ? !sdf_b_written : !sdf_a_written;
        if (auto done = flood(sdf_to, sdf_from, jump, false, fresh); !done) {
            return std::unexpected(std::move(done.error()));
        }

        if (sdf_to == sdf_b_.get()) {
            sdf_b_written = true;
        } else {
            sdf_a_written = true;
        }

        std::swap(sdf_from, sdf_to);
    }

    return sdf_from;
}

std::expected<void, std::string> RadianceCascades::draw_sky(const wh::sdl::CommandBuffer& commands,
                                                            SDL_GPUTexture* casts) {
    const bool map_terrain = view_.map_terrain;
    const std::int32_t cell = SKY_CELL;
    const std::int32_t sky_columns = view_.columns;
    const std::int32_t sky_rows = view_.rows;
    const std::int32_t map_width = view_.map_width;
    const std::int32_t map_height = view_.map_height;
    const std::int32_t anchor_column = view_.anchor_column;
    const std::int32_t anchor_row = view_.anchor_row;
    const std::uint64_t content_revision = map_terrain ? view_.terrain.content_revision : std::uint64_t{0};
    auto sky_cache = sky_cache_;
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
                                       .pipeline = sky_.get(),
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
                                   .pipeline = sky_.get(),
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

std::expected<void, std::string> RadianceCascades::draw_probes(SDL_GPUCommandBuffer* commands,
                                                               const RadianceFrame& frame,
                                                               SDL_GPUTexture* distance_field) {
    const LightWords& lights = frame.lights;
    SDL_GPUTexture* raw_scratch = raw_scratch_.get();
    SDL_GPUTexture* upper_atlas = ping_a_.get();
    for (std::int32_t index = RADIANCE_CASCADES - 1; index >= 0; --index) {
        const auto lower_index = static_cast<std::size_t>(index);
        const RadianceCascade& cascade = cascades_.at(lower_index);
        const bool furthest = index == RADIANCE_CASCADES - 1;
        const RaysUniforms rays{.image = {width_, height_, 0, 0},
                                .cascade = {cascade.spacing, cascade.start, cascade.end, 0},
                                .grid = {cascade.probes_x, cascade.probes_y, cascade.rays, cascade.atlas_width},
                                .layout = {cascade.total, furthest ? 1 : 0, 0, 0},
                                .clip = {lights.left, lights.top, lights.right, lights.bottom}};
        const std::array<SDL_GPUTexture*, 5> ray_textures{emission_texture_.get(), distance_field, mask_.at(0).get(),
                                                          mask_.at(1).get(), mask_.at(2).get()};
        if (auto done = draw_full(commands,
                                  {.target = furthest ? upper_atlas : raw_scratch,
                                   .pipeline = rays_.get(),
                                   .width = cascade.atlas_width,
                                   .height = cascade.atlas_height,
                                   .textures = ray_textures},
                                  rays);
            !done) {
            return done;
        }

        if (furthest) {
            continue;
        }

        const RadianceCascade& upper = cascades_.at(lower_index + 1);
        const MergeUniforms merge{.image = {width_, height_, 0, 0},
                                  .lower = {cascade.probes_x, cascade.probes_y, cascade.rays, cascade.atlas_width},
                                  .upper = {upper.probes_x, upper.probes_y, upper.rays, upper.atlas_width},
                                  .spacing = {cascade.spacing, upper.spacing, cascade.total, upper.total}};
        const std::array<SDL_GPUTexture*, 2> merge_textures{raw_scratch, upper_atlas};
        SDL_GPUTexture* merge_target = upper_atlas == ping_a_.get() ? ping_b_.get() : ping_a_.get();
        if (auto done = draw_full(commands,
                                  {.target = merge_target,
                                   .pipeline = merge_.get(),
                                   .width = cascade.atlas_width,
                                   .height = cascade.atlas_height,
                                   .textures = merge_textures},
                                  merge);
            !done) {
            return done;
        }

        upper_atlas = merge_target;
    }

    const RadianceCascade& first = cascades_.at(0);
    const std::array<SDL_GPUTexture*, 1> gather_textures{upper_atlas};
    return draw_full(commands,
                     {.target = probe_.get(),
                      .pipeline = gather_.get(),
                      .width = first.probes_x,
                      .height = first.probes_y,
                      .textures = gather_textures},
                     GatherUniforms{.grid = {first.probes_x, first.probes_y, first.rays, first.atlas_width},
                                    .layout = {first.total, 0, 0, 0}});
}

void RadianceCascades::fail(std::string reason) {
    error_ = std::move(reason);
    reset();
}

void RadianceCascades::reset() {
    emission_.reset();
    sky_.reset();
    flood_.reset();
    occupancy_.reset();
    rays_.reset();
    merge_.reset();
    gather_.reset();
    resolve_.reset();
    emission_texture_.reset();
    sdf_a_.reset();
    sdf_b_.reset();
    probe_.reset();
    lit_image_.reset();
    ping_a_.reset();
    ping_b_.reset();
    raw_scratch_.reset();
    for (GPUTexture& mask : mask_) {
        mask.reset();
    }

    mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    width_ = 0;
    height_ = 0;
    terrain_ = TerrainMask(device_);
    sky_cache_ = std::make_shared<SkyCache>(device_);
}

}  // namespace wh::gpu
