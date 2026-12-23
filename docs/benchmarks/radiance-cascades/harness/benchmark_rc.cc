// SPDX-License-Identifier: GPL-3.0-or-later
// Temporary benchmark for the radiance cascades GI path (isolated rc-perf
// worktree only). Runs the presenter with synthetic match-like scenes and
// records CPU wall time around SDL GPU submission and fence waits.
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/lighting.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::gpu {
// Defined in presenter.cc in this isolated worktree.
extern int benchmark_stop_stage;
extern int benchmark_rays_limit;
extern int benchmark_merge_limit;
}  // namespace wh::gpu

namespace {

using wh::gpu::CPUPicture;
using wh::gpu::FrameEffects;
using wh::gpu::GPURenderer;
using wh::gpu::Presenter;
using wh::gpu::RADIANCE_CASCADES;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::target_texture;
using wh::renderer::ClipRect;
using wh::renderer::Palette;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::EffectInputs;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::renderer::gpu::Light;
using wh::renderer::gpu::Lighting;
using wh::renderer::gpu::Style;
using wh::sdl::CommandBuffer;
using wh::sdl::SwapchainTexture;

constexpr SDL_GPUTextureFormat SCREEN_FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::int32_t RC_PROBE_SPACING = 4;
constexpr std::int32_t RC_INTERVAL = 4;
constexpr std::int32_t RC_RAYS = 8;
constexpr std::int32_t RC_ATLAS_WIDTH = 1024;
constexpr std::int32_t RC_MOST_TEXTURE_SIDE = 16384;
constexpr std::int32_t RC_SKY_CELL = 4;

std::ofstream g_file;

void emit(const std::string& line) {
    if (g_file) {
        g_file << line << '\n';
        g_file.flush();
    }

    std::cout << line << '\n';
}

std::string environment(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return {};
    }

    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
#endif
}

using Clock = std::chrono::steady_clock;

double milliseconds(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

struct Range {
    double median = 0.0;
    double p95 = 0.0;
    double mean = 0.0;
    double least = 0.0;
    double most = 0.0;
};

Range range_of(std::vector<double> values) {
    if (values.empty()) {
        return {};
    }

    std::sort(values.begin(), values.end());
    const std::size_t count = values.size();
    const std::size_t p95_index = std::min(count - 1, static_cast<std::size_t>(std::ceil(count * 0.95)) - 1);
    double sum = 0.0;
    for (const double value : values) {
        sum += value;
    }

    return {.median = values.at(count / 2),
            .p95 = values.at(p95_index),
            .mean = sum / static_cast<double>(count),
            .least = values.front(),
            .most = values.back()};
}

struct SkyMap {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> terrain{};
    std::uint64_t revision = 1;
};

void map_rect(SkyMap& map, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom,
              std::uint8_t value) {
    const std::int32_t x0 = std::max(left, 0);
    const std::int32_t y0 = std::max(top, 0);
    const std::int32_t x1 = std::min(right, map.width);
    const std::int32_t y1 = std::min(bottom, map.height);
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            map.terrain.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(map.width) +
                           static_cast<std::size_t>(x)) = value;
        }
    }
}

void map_fraction(SkyMap& map, int x0, int y0, int x1, int y1, std::uint8_t value) {
    const auto left = static_cast<std::int32_t>((static_cast<std::int64_t>(map.width) * x0) / 100);
    const auto top = static_cast<std::int32_t>((static_cast<std::int64_t>(map.height) * y0) / 100);
    const auto right = static_cast<std::int32_t>((static_cast<std::int64_t>(map.width) * x1) / 100);
    const auto bottom = static_cast<std::int32_t>((static_cast<std::int64_t>(map.height) * y1) / 100);
    map_rect(map, left, top, right, bottom, value);
}

SkyMap make_map(std::int32_t width, std::int32_t height) {
    SkyMap map{.width = width,
               .height = height,
               .terrain = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height),
                                                    0),
               .revision = 1};
    // A match-like side view: sky above, land below with hills, ledges and
    // an overhang for occlusion.
    map_fraction(map, 0, 72, 100, 100, 1);
    map_fraction(map, 14, 68, 24, 72, 1);
    map_fraction(map, 18, 63, 22, 72, 1);
    map_fraction(map, 64, 68, 74, 72, 1);
    map_fraction(map, 68, 62, 72, 72, 1);
    map_fraction(map, 8, 52, 28, 55, 1);
    map_fraction(map, 40, 45, 56, 48, 1);
    map_fraction(map, 68, 55, 90, 58, 1);
    map_fraction(map, 48, 28, 51, 45, 1);
    map_fraction(map, 30, 20, 42, 23, 1);
    return map;
}

void scene_fraction(FrameOps& frame, std::vector<LayerMark>& marks, std::int32_t width, std::int32_t height, int x0,
                    int y0, int x1, int y1, std::uint8_t colour, std::optional<Layer> layer) {
    const auto left = static_cast<std::int32_t>((static_cast<std::int64_t>(width) * x0) / 100);
    const auto top = static_cast<std::int32_t>((static_cast<std::int64_t>(height) * y0) / 100);
    const auto right = static_cast<std::int32_t>((static_cast<std::int64_t>(width) * x1) / 100);
    const auto bottom = static_cast<std::int32_t>((static_cast<std::int64_t>(height) * y1) / 100);
    if (right <= left || bottom <= top) {
        return;
    }

    frame.ops.emplace_back(Fill{.area = ClipRect{.left = left, .top = top, .right = right, .bottom = bottom},
                                .colour = colour});
    if (layer) {
        marks.push_back({.first_op = frame.ops.size() - 1, .layer = *layer});
    }
}

FrameOps make_frame(std::int32_t width, std::int32_t height, std::vector<LayerMark>& marks) {
    FrameOps frame;
    // Background (BACK by default).
    frame.ops.emplace_back(Fill{.area = ClipRect{.left = 0, .top = 0, .right = width, .bottom = height}, .colour = 1});
    // Land.
    scene_fraction(frame, marks, width, height, 0, 72, 100, 100, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 14, 68, 24, 72, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 18, 63, 22, 72, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 64, 68, 74, 72, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 68, 62, 72, 72, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 8, 52, 28, 55, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 40, 45, 56, 48, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 68, 55, 90, 58, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 48, 28, 51, 45, 2, Layer::LAND);
    scene_fraction(frame, marks, width, height, 30, 20, 42, 23, 2, Layer::LAND);
    // Objects on the ground and ledges.
    scene_fraction(frame, marks, width, height, 12, 69, 14, 72, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 26, 69, 28, 72, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 38, 70, 40, 72, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 58, 69, 60, 72, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 78, 69, 80, 72, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 14, 49, 16, 52, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 44, 42, 46, 45, 3, Layer::OBJECT);
    scene_fraction(frame, marks, width, height, 76, 52, 78, 55, 3, Layer::OBJECT);
    return frame;
}

Palette make_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const auto n = static_cast<std::uint8_t>(index);
        palette.at(index) = {.red = static_cast<std::uint8_t>(60 + ((static_cast<int>(n) * 37) % 196)),
                             .green = static_cast<std::uint8_t>(60 + ((static_cast<int>(n) * 73) % 196)),
                             .blue = static_cast<std::uint8_t>(60 + ((static_cast<int>(n) * 109) % 196))};
    }

    palette.at(1) = {.red = 88, .green = 152, .blue = 222};   // sky
    palette.at(2) = {.red = 132, .green = 96, .blue = 62};    // land
    palette.at(3) = {.red = 250, .green = 236, .blue = 178};  // bright objects
    return palette;
}

std::vector<Light> make_lights(std::size_t count, std::int32_t width, std::int32_t height) {
    std::vector<Light> lights;
    lights.reserve(count);
    const auto radius = std::max<std::int32_t>(32, height / 6);
    for (std::size_t index = 0; index < count; ++index) {
        const double fx = std::fmod(0.5 + static_cast<double>(index) * 0.6180339887498949, 1.0);
        const double fy = std::fmod(0.5 + static_cast<double>(index) * 0.7548776662466927, 1.0);
        const auto x = static_cast<std::int32_t>(fx * static_cast<double>(width));
        const auto y = static_cast<std::int32_t>((0.12 + (0.78 * fy)) * static_cast<double>(height));
        const std::uint8_t warm = static_cast<std::uint8_t>(index % 3 == 0 ? 255 : 230);
        lights.push_back(Light{.x = x,
                               .y = y,
                               .radius = radius,
                               .colour = {.red = 255, .green = warm, .blue = static_cast<std::uint8_t>(120 + (index % 4) * 25)},
                               .strength = 256});
    }

    return lights;
}

struct Stats {
    Range total{};
    Range record{};
    Range wait{};
    double batch_ms = 0.0;
    double batch_record_ms = 0.0;
    double batch_fps = 0.0;
    double latency_fps = 0.0;
    double record_overhead_fraction = 0.0;
};

struct Measured {
    Presenter* presenter = nullptr;
    GPURenderer* renderer = nullptr;
    Palette* palette = nullptr;
    SDL_GPUTexture* screen = nullptr;
    std::int32_t width = 0;
    std::int32_t height = 0;
    EffectInputs* inputs = nullptr;
    std::optional<Bloom> bloom{};
    Lighting lighting{};
    bool global_illumination = false;
    bool vary_revision = false;
    std::uint64_t* map_revision = nullptr;
};

FrameEffects effects_for(const Measured& config) {
    Style style{.lighting = config.lighting};
    if (config.bloom) {
        style.bloom = *config.bloom;
    }

    return FrameEffects{.style = style,
                        .inputs = config.inputs,
                        .global_illumination = config.global_illumination,
                        .global_lighting = config.lighting};
}

bool draw_one(const Measured& config, const CommandBuffer& commands) {
    if (config.vary_revision) {
        ++*config.map_revision;
        config.inputs->sky.revision = *config.map_revision;
    }

    const ClipRect place{.left = 0, .top = 0, .right = config.width, .bottom = config.height};
    const SwapchainTexture screen{.texture = config.screen,
                                  .width = static_cast<std::uint32_t>(config.width),
                                  .height = static_cast<std::uint32_t>(config.height)};
    const FrameEffects effects = effects_for(config);
    const auto result =
        config.presenter->draw(commands, screen, place, *config.renderer, *config.palette, effects);
    if (!result) {
        emit(std::format("ERROR: presenter.draw failed: {}", result.error()));
        return false;
    }

    return true;
}

Stats measure(const Measured& config, const wh::sdl::GpuDevice& device, int latency_frames, int batch_frames,
              int warmup) {
    SDL_GPUDevice* gpu = device.get();
    for (int frame = 0; frame < warmup; ++frame) {
        std::expected<CommandBuffer, std::string> acquired = CommandBuffer::acquire(device);
        if (!acquired) {
            emit(std::format("ERROR: CommandBuffer::acquire failed in warmup: {}", acquired.error()));
            return {};
        }

        CommandBuffer commands = std::move(*acquired);
        if (!draw_one(config, commands)) {
            return {};
        }

        SDL_GPUFence* fence = commands.submit_and_acquire_fence();
        if (fence == nullptr) {
            emit("ERROR: submit_and_acquire_fence failed in warmup");
            return {};
        }

        SDL_WaitForGPUFences(gpu, true, &fence, 1);
        SDL_ReleaseGPUFence(gpu, fence);
    }

    Stats stats;
    std::vector<double> totals;
    std::vector<double> records;
    std::vector<double> waits;
    totals.reserve(static_cast<std::size_t>(latency_frames));
    records.reserve(static_cast<std::size_t>(latency_frames));
    waits.reserve(static_cast<std::size_t>(latency_frames));

    for (int frame = 0; frame < latency_frames; ++frame) {
        const auto t0 = Clock::now();
        std::expected<CommandBuffer, std::string> acquired = CommandBuffer::acquire(device);
        if (!acquired) {
            emit(std::format("ERROR: CommandBuffer::acquire failed: {}", acquired.error()));
            return stats;
        }

        CommandBuffer commands = std::move(*acquired);
        if (!draw_one(config, commands)) {
            return stats;
        }

        const auto t1 = Clock::now();
        SDL_GPUFence* fence = commands.submit_and_acquire_fence();
        if (fence == nullptr) {
            emit("ERROR: submit_and_acquire_fence failed");
            return stats;
        }

        if (!SDL_WaitForGPUFences(gpu, true, &fence, 1)) {
            emit("ERROR: SDL_WaitForGPUFences failed");
        }

        const auto t2 = Clock::now();
        SDL_ReleaseGPUFence(gpu, fence);
        records.push_back(milliseconds(t0, t1));
        waits.push_back(milliseconds(t1, t2));
        totals.push_back(milliseconds(t0, t2));
    }

    stats.total = range_of(std::move(totals));
    stats.record = range_of(std::move(records));
    stats.wait = range_of(std::move(waits));
    stats.latency_fps = stats.total.median > 0.0 ? 1000.0 / stats.total.median : 0.0;
    stats.record_overhead_fraction = stats.total.median > 0.0 ? stats.record.median / stats.total.median : 0.0;

    if (batch_frames > 0) {
        const auto start = Clock::now();
        double record_sum = 0.0;
        SDL_GPUFence* last = nullptr;
        bool failed = false;
        for (int frame = 0; frame < batch_frames; ++frame) {
            const auto r0 = Clock::now();
            std::expected<CommandBuffer, std::string> acquired = CommandBuffer::acquire(device);
            if (!acquired) {
                emit(std::format("ERROR: CommandBuffer::acquire failed in batch: {}", acquired.error()));
                failed = true;
                break;
            }

            CommandBuffer commands = std::move(*acquired);
            if (!draw_one(config, commands)) {
                failed = true;
                break;
            }

            const auto r1 = Clock::now();
            record_sum += milliseconds(r0, r1);
            if (frame + 1 == batch_frames) {
                last = commands.submit_and_acquire_fence();
                if (last == nullptr) {
                    emit("ERROR: submit_and_acquire_fence failed in batch");
                    failed = true;
                    break;
                }
            } else {
                const std::expected<void, std::string> submitted = commands.submit();
                if (!submitted) {
                    emit(std::format("ERROR: CommandBuffer::submit failed in batch: {}", submitted.error()));
                    failed = true;
                    break;
                }
            }
        }

        if (!failed && last != nullptr) {
            SDL_WaitForGPUFences(gpu, true, &last, 1);
            const auto end = Clock::now();
            const double wall = milliseconds(start, end);
            SDL_ReleaseGPUFence(gpu, last);
            stats.batch_ms = wall / static_cast<double>(batch_frames);
            stats.batch_record_ms = record_sum / static_cast<double>(batch_frames);
            stats.batch_fps = stats.batch_ms > 0.0 ? 1000.0 / stats.batch_ms : 0.0;
        }
    }

    return stats;
}

struct CascadeShape {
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

std::optional<CascadeShape> cascade_shape(std::int32_t width, std::int32_t height, std::int32_t index) {
    if (width <= 0 || height <= 0 || index < 0 || index >= RADIANCE_CASCADES) {
        return std::nullopt;
    }

    std::int64_t start = 0;
    std::int64_t length = RC_INTERVAL;
    for (std::int32_t step = 0; step < index; ++step) {
        start += length;
        length *= 4;
    }

    const std::int64_t spacing = static_cast<std::int64_t>(RC_PROBE_SPACING) << index;
    const std::int64_t rays = static_cast<std::int64_t>(RC_RAYS) << (index * 2);
    const std::int64_t probes_x = (static_cast<std::int64_t>(width) + spacing - 1) / spacing;
    const std::int64_t probes_y = (static_cast<std::int64_t>(height) + spacing - 1) / spacing;
    const std::int64_t total = probes_x * probes_y * rays;
    if (total <= 0) {
        return std::nullopt;
    }

    const std::int64_t atlas_width = std::min<std::int64_t>(total, RC_ATLAS_WIDTH);
    const std::int64_t atlas_height = (total + atlas_width - 1) / atlas_width;
    if (atlas_height > RC_MOST_TEXTURE_SIDE) {
        return std::nullopt;
    }

    return CascadeShape{.spacing = static_cast<std::int32_t>(spacing),
                     .start = static_cast<std::int32_t>(start),
                     .end = static_cast<std::int32_t>(start + length),
                     .rays = static_cast<std::int32_t>(rays),
                     .probes_x = static_cast<std::int32_t>(probes_x),
                     .probes_y = static_cast<std::int32_t>(probes_y),
                     .atlas_width = static_cast<std::int32_t>(atlas_width),
                     .atlas_height = static_cast<std::int32_t>(atlas_height),
                     .total = static_cast<std::int32_t>(total)};
}

void report_memory(std::int32_t width, std::int32_t height, std::int32_t map_width, std::int32_t map_height,
                   bool bloom, std::int32_t bloom_cell, std::size_t lights) {
    const std::uint64_t pixels = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    constexpr std::uint64_t RGBA16 = 8;
    const std::uint64_t image = pixels * RGBA16;
    const std::uint64_t lit = pixels * RGBA16;
    const std::uint64_t emission = pixels * RGBA16;
    const std::uint64_t sdf = 2 * pixels * RGBA16;
    const std::uint64_t sky_columns = (static_cast<std::uint64_t>(width) + RC_SKY_CELL - 1) / RC_SKY_CELL + 4;
    const std::uint64_t sky_rows = (static_cast<std::uint64_t>(height) + RC_SKY_CELL - 1) / RC_SKY_CELL + 4;
    const std::uint64_t sky = sky_columns * sky_rows * RGBA16;
    const auto first = cascade_shape(width, height, 0);
    const std::uint64_t probe = first ? static_cast<std::uint64_t>(first->probes_x) *
                                            static_cast<std::uint64_t>(first->probes_y) * RGBA16
                                      : 0;
    std::uint64_t raw = 0;
    std::uint64_t merged = 0;
    for (std::int32_t index = 0; index < RADIANCE_CASCADES; ++index) {
        const auto shape = cascade_shape(width, height, index);
        if (!shape) {
            continue;
        }

        const std::uint64_t bytes =
            static_cast<std::uint64_t>(shape->atlas_width) * static_cast<std::uint64_t>(shape->atlas_height) * RGBA16;
        raw += bytes;
        if (index + 1 < RADIANCE_CASCADES) {
            merged += bytes;
        }
    }

    const std::uint64_t bloomed = bloom ? pixels * RGBA16 : 0;
    std::uint64_t bloom_grids = 0;
    if (bloom) {
        const std::uint64_t columns =
            (static_cast<std::uint64_t>(width) + static_cast<std::uint64_t>(bloom_cell) - 1) /
            static_cast<std::uint64_t>(bloom_cell);
        const std::uint64_t rows =
            (static_cast<std::uint64_t>(height) + static_cast<std::uint64_t>(bloom_cell) - 1) /
            static_cast<std::uint64_t>(bloom_cell);
        bloom_grids = 2 * columns * rows * 16;
    }

    const std::uint64_t terrain_pixels =
        static_cast<std::uint64_t>(map_width) * static_cast<std::uint64_t>(map_height);
    const std::uint64_t terrain_texture = terrain_pixels;
    const std::uint64_t terrain_transfer = terrain_pixels;
    const std::uint64_t rc_total =
        emission + sdf + sky + probe + raw + merged + lit + terrain_texture + terrain_transfer;
    const std::uint64_t presenter_total = rc_total + image + bloomed + bloom_grids;

    const auto mb = [](std::uint64_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
    emit(std::format("MEM res={}x{} map={}x{} bloom_cell={} lights={} | rc_targets={:.2f}MB "
                     "(emission={:.2f}, sdf_a+b={:.2f}, sky_grid={:.2f}, probe={:.2f}, raw={:.2f}, merged={:.2f}, "
                     "lit={:.2f}) image={:.2f}MB bloomed={:.2f}MB bloom_grids={:.2f}MB "
                     "terrain_tex={:.2f}MB terrain_transfer={:.2f}MB | rc_total={:.2f}MB presenter_total={:.2f}MB",
                     width, height, map_width, map_height, bloom_cell, lights, mb(rc_total), mb(emission), mb(sdf),
                     mb(sky), mb(probe), mb(raw), mb(merged), mb(lit), mb(image), mb(bloomed), mb(bloom_grids),
                     mb(terrain_texture), mb(terrain_transfer), mb(rc_total), mb(presenter_total)));
}

struct Names {
    std::string driver;
};

void emit_stats(const std::string& name, const Names& names, std::int32_t width, std::int32_t height, bool gi,
                bool bloom, std::size_t lights, std::int32_t light_radius, std::int32_t map_width,
                std::int32_t map_height, int stop_stage, int frames, const Stats& stats) {
    emit(std::format("RUN name={} driver={} res={}x{} gi={} bloom={} lights={} light_radius={} map={}x{} "
                     "stop={} frames={} | median_ms={:.3f} p95_ms={:.3f} mean_ms={:.3f} min_ms={:.3f} max_ms={:.3f} "
                     "fps={:.1f} record_ms={:.3f} wait_ms={:.3f} record_frac={:.3f} | batch_ms={:.3f} "
                     "batch_fps={:.1f} batch_record_ms={:.3f}",
                     name, names.driver, width, height, gi, bloom, lights, light_radius, map_width, map_height,
                     stop_stage, frames, stats.total.median, stats.total.p95, stats.total.mean, stats.total.least,
                     stats.total.most, stats.latency_fps, stats.record.median, stats.wait.median,
                     stats.record_overhead_fraction, stats.batch_ms, stats.batch_fps, stats.batch_record_ms));
}

struct ResScene {
    std::int32_t width = 0;
    std::int32_t height = 0;
    SkyMap map;
    GPURenderer renderer;
    Palette palette;
    EffectInputs inputs;
    std::unique_ptr<wh::sdl::GPUTexture> screen;
    std::unique_ptr<Presenter> presenter;

    ResScene(std::int32_t w, std::int32_t h, const GPU& gpu)
        : width(w)
        , height(h)
        , map(make_map(w, h))
        , renderer(must(GPURenderer::create(gpu.device, w, h)))
        , palette(make_palette())
        , screen(std::make_unique<wh::sdl::GPUTexture>(target_texture(gpu, SCREEN_FORMAT, w, h)))
        , presenter(std::make_unique<Presenter>(must(Presenter::create(gpu.device, SCREEN_FORMAT)))) {
        std::vector<LayerMark> marks;
        FrameOps frame = make_frame(w, h, marks);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(renderer.draw(commands.get(), frame, marks));
        must(commands.submit());
        wh::gpu::testing::wait_for(gpu);
        inputs.sky = {.pixels = map.terrain,
                      .width = map.width,
                      .height = map.height,
                      .stride = map.width,
                      .revision = map.revision,
                      .left = 0,
                      .top = 0};
    }
};

void reset_bench_stops() {
    wh::gpu::benchmark_stop_stage = -1;
    wh::gpu::benchmark_rays_limit = -1;
    wh::gpu::benchmark_merge_limit = -1;
}

void run_matrix(const GPU& gpu, const Names& names) {
    const std::array<std::pair<std::int32_t, std::int32_t>, 5> resolutions{{{640, 480},
                                                                             {1280, 720},
                                                                             {1920, 1080},
                                                                             {2560, 1440},
                                                                             {3840, 2160}}};
    const Lighting lighting{.ambient = {144, 152, 176}, .back_share = 160, .most = 512};
    constexpr Bloom BLOOM{.threshold = 200, .cell = 4, .radius = 3, .strength = 224};
    for (const auto& [width, height] : resolutions) {
        ResScene scene(width, height, gpu);
        const auto radius = std::max<std::int32_t>(32, height / 6);
        scene.inputs.lights = make_lights(32, width, height);
        const int latency_frames = width * height >= 8000000 ? 12 : 30;
        const int batch_frames = width * height >= 8000000 ? 8 : 20;
        for (const bool gi : {false, true}) {
            for (const bool bloom : {false, true}) {
                Measured config{.presenter = scene.presenter.get(),
                                .renderer = &scene.renderer,
                                .palette = &scene.palette,
                                .screen = scene.screen->get(),
                                .width = width,
                                .height = height,
                                .inputs = &scene.inputs,
                                .bloom = bloom ? std::optional(BLOOM) : std::nullopt,
                                .lighting = lighting,
                                .global_illumination = gi,
                                .vary_revision = false,
                                .map_revision = &scene.map.revision};
                const Stats stats = measure(config, gpu.device, latency_frames, batch_frames, 4);
                if (gi && scene.presenter->global_illumination_fallback_reason()) {
                    emit(std::format("WARN GI fallback: {}", *scene.presenter->global_illumination_fallback_reason()));
                }
                if (scene.presenter->fallback_reason()) {
                    emit(std::format("WARN resolve fallback: {}", *scene.presenter->fallback_reason()));
                }
                emit_stats("matrix", names, width, height, gi, bloom, scene.inputs.lights.size(), radius, width,
                           height, -1, latency_frames, stats);
            }
        }

        report_memory(width, height, width, height, true, BLOOM.cell, 32);
        report_memory(width, height, width, height, false, BLOOM.cell, 32);

        if (width == 1920) {
            // Light count scaling at 1080p, GI on, bloom off.
            for (const std::size_t count : {std::size_t{0}, std::size_t{32}, std::size_t{128}, std::size_t{256}}) {
                reset_bench_stops();
                scene.inputs.lights = make_lights(count, width, height);
                Measured config{.presenter = scene.presenter.get(),
                                .renderer = &scene.renderer,
                                .palette = &scene.palette,
                                .screen = scene.screen->get(),
                                .width = width,
                                .height = height,
                                .inputs = &scene.inputs,
                                .bloom = std::nullopt,
                                .lighting = lighting,
                                .global_illumination = true,
                                .vary_revision = false,
                                .map_revision = &scene.map.revision};
                const Stats stats = measure(config, gpu.device, 30, 20, 4);
                emit_stats("lights", names, width, height, true, false, count, radius, width, height, -1, 30, stats);

                for (const int stage : {1, 2}) {
                    reset_bench_stops();
                    wh::gpu::benchmark_stop_stage = stage;
                    const Stats light_stage = measure(config, gpu.device, 20, 0, 2);
                    emit_stats("light_stage", names, width, height, true, false, count, radius, width, height, stage, 20,
                               light_stage);
                }
            }

            reset_bench_stops();

            // Pass breakdown at 1080p with 32 lights, no bloom.
            scene.inputs.lights = make_lights(32, width, height);
            for (const bool gi : {false, true}) {
                for (const bool bloom : {false, true}) {
                    std::vector<int> stages;
                    if (gi) {
                        stages = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, -1};
                    } else {
                        stages = {1, 10, -1};
                    }

                    for (const int stage : stages) {
                        reset_bench_stops();
                        wh::gpu::benchmark_stop_stage = stage;
                        Measured config{.presenter = scene.presenter.get(),
                                        .renderer = &scene.renderer,
                                        .palette = &scene.palette,
                                        .screen = scene.screen->get(),
                                        .width = width,
                                        .height = height,
                                        .inputs = &scene.inputs,
                                        .bloom = bloom ? std::optional(BLOOM) : std::nullopt,
                                        .lighting = lighting,
                                        .global_illumination = gi,
                                        .vary_revision = false,
                                        .map_revision = &scene.map.revision};
                        const Stats stats = measure(config, gpu.device, 24, 0, 3);
                        emit_stats("stage", names, width, height, gi, bloom, scene.inputs.lights.size(), radius, width,
                                   height, stage, 24, stats);
                    }
                }
            }

            reset_bench_stops();

            // Per-cascade rays and merge at 1080p with 32 lights, no bloom.
            const auto emit_cascade = [&](const std::string& name, int stop, const Stats& stats) {
                emit(std::format("RUN name={} driver={} res={}x{} gi=true bloom=false lights={} light_radius={} "
                                 "map={}x{} stop={} frames=24 | median_ms={:.3f} p95_ms={:.3f} mean_ms={:.3f} "
                                 "min_ms={:.3f} max_ms={:.3f} fps={:.1f} record_ms={:.3f} wait_ms={:.3f} "
                                 "record_frac={:.3f} | batch_ms=0.000 batch_fps=0.0 batch_record_ms=0.000",
                                 name, names.driver, width, height, scene.inputs.lights.size(), radius, width, height,
                                 stop, stats.total.median, stats.total.p95, stats.total.mean, stats.total.least,
                                 stats.total.most, stats.latency_fps, stats.record.median, stats.wait.median,
                                 stats.record_overhead_fraction));
            };
            const auto lcm_config = [&] {
                return Measured{.presenter = scene.presenter.get(),
                                .renderer = &scene.renderer,
                                .palette = &scene.palette,
                                .screen = scene.screen->get(),
                                .width = width,
                                .height = height,
                                .inputs = &scene.inputs,
                                .bloom = std::nullopt,
                                .lighting = lighting,
                                .global_illumination = true,
                                .vary_revision = false,
                                .map_revision = &scene.map.revision};
            };
            reset_bench_stops();
            wh::gpu::benchmark_stop_stage = 5;
            emit_cascade("rays_limit_0", 6, measure(lcm_config(), gpu.device, 30, 0, 3));
            for (std::int32_t limit = 1; limit <= RADIANCE_CASCADES; ++limit) {
                reset_bench_stops();
                wh::gpu::benchmark_stop_stage = 6;
                wh::gpu::benchmark_rays_limit = limit;
                emit_cascade(std::format("rays_limit_{}", limit), 6,
                             measure(lcm_config(), gpu.device, 30, 0, 3));
            }

            for (std::int32_t limit = 1; limit <= RADIANCE_CASCADES - 1; ++limit) {
                reset_bench_stops();
                wh::gpu::benchmark_stop_stage = 7;
                wh::gpu::benchmark_merge_limit = limit;
                emit_cascade(std::format("merge_limit_{}", limit), 7,
                             measure(lcm_config(), gpu.device, 30, 0, 3));
            }

            reset_bench_stops();
        }

        if (width == 3840) {
            // Key stages at 4K for scaling (32 lights, no bloom).
            scene.inputs.lights = make_lights(32, width, height);
            for (const int stage : {1, 4, 5, 6, 7, 10, -1}) {
                reset_bench_stops();
                wh::gpu::benchmark_stop_stage = stage;
                Measured config{.presenter = scene.presenter.get(),
                                .renderer = &scene.renderer,
                                .palette = &scene.palette,
                                .screen = scene.screen->get(),
                                .width = width,
                                .height = height,
                                .inputs = &scene.inputs,
                                .bloom = std::nullopt,
                                .lighting = lighting,
                                .global_illumination = true,
                                .vary_revision = false,
                                .map_revision = &scene.map.revision};
                const Stats stats = measure(config, gpu.device, 10, 0, 3);
                emit_stats("stage4k", names, width, height, true, false, scene.inputs.lights.size(), radius, width,
                           height, stage, 10, stats);
            }

            reset_bench_stops();
        }
    }
}

void run_upload(const GPU& gpu, const Names& names) {
    constexpr std::int32_t WIDTH = 1280;
    constexpr std::int32_t HEIGHT = 720;
    const Lighting lighting{.ambient = {144, 152, 176}, .back_share = 160, .most = 512};
    ResScene scene(WIDTH, HEIGHT, gpu);
    scene.inputs.lights = make_lights(32, WIDTH, HEIGHT);
    const auto radius = std::max<std::int32_t>(32, HEIGHT / 6);
    const std::array<std::pair<std::int32_t, std::int32_t>, 3> maps{{{1920, 696}, {3840, 1392}, {7680, 2784}}};
    for (const auto& [map_width, map_height] : maps) {
        SkyMap map = make_map(map_width, map_height);
        scene.inputs.sky = {.pixels = map.terrain,
                            .width = map.width,
                            .height = map.height,
                            .stride = map.width,
                            .revision = map.revision,
                            .left = 0,
                            .top = 0};
        for (const bool vary : {false, true}) {
            Measured config{.presenter = scene.presenter.get(),
                            .renderer = &scene.renderer,
                            .palette = &scene.palette,
                            .screen = scene.screen->get(),
                            .width = WIDTH,
                            .height = HEIGHT,
                            .inputs = &scene.inputs,
                            .bloom = std::nullopt,
                            .lighting = lighting,
                            .global_illumination = true,
                            .vary_revision = vary,
                            .map_revision = &map.revision};
            const Stats stats = measure(config, gpu.device, 30, 20, 4);
            emit_stats(vary ? "upload_every_frame" : "upload_cached", names, WIDTH, HEIGHT, true, false,
                       scene.inputs.lights.size(), radius, map_width, map_height, -1, 30, stats);
        }

        report_memory(WIDTH, HEIGHT, map_width, map_height, false, 4, 32);
    }
}

TEST_CASE("radiance cascades benchmark", "[.rcbench]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string out_path = environment("RC_BENCH_OUT");
    g_file.open(out_path.empty() ? std::string("rc_bench_results.txt") : out_path, std::ios::out | std::ios::trunc);
    const std::string driver = environment("RC_BENCH_DRIVER");
    GPU gpu = driver.empty() ? make_gpu() : make_gpu(driver);
    const std::string actual_driver = SDL_GetGPUDeviceDriver(gpu.device.get());
    Names names{.driver = actual_driver};
    emit(std::format("# rc-perf benchmark commit=e6b900d7bf2ef701b3bb497555889d1a651817f0 requested_driver={} "
                     "actual_driver={}",
                     driver.empty() ? "<default>" : driver, actual_driver));
    run_matrix(gpu, names);
    run_upload(gpu, names);
    reset_bench_stops();
    emit("DONE");
    g_file.close();
}

}  // namespace
