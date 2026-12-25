// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/world_raster.hh>

#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <variant>

namespace wh::game {

WorldRaster::WorldRaster(DrawBackend backend, std::int32_t width, std::int32_t height)
    : target_(made(backend, width, height)) {}

WorldRaster::Target WorldRaster::made(DrawBackend backend, std::int32_t width, std::int32_t height) {
    if (backend == DrawBackend::CPU) {
        return Target(std::in_place_type<CPUTarget>, width, height);
    }

    return Target(std::in_place_type<renderer::gpu::Recorder>, width, height);
}

void WorldRaster::reset(DrawBackend backend, std::int32_t width, std::int32_t height) {
    if (backend == DrawBackend::CPU) {
        target_.emplace<CPUTarget>(width, height);
    } else {
        target_.emplace<renderer::gpu::Recorder>(width, height);
    }
}

void WorldRaster::resize(std::int32_t width, std::int32_t height) {
    if (auto* recorder = std::get_if<renderer::gpu::Recorder>(&target_)) {
        recorder->resize(width, height);
        return;
    }

    // A zoom's ease resizes the world every frame, and the HUD with it at
    // the size it had.
    auto& cpu = std::get<CPUTarget>(target_);
    if (cpu.surface.width() == width && cpu.surface.height() == height) {
        cpu.raster.set_clip({.left = 0, .top = 0, .right = width, .bottom = height});
        return;
    }

    target_.emplace<CPUTarget>(width, height);
}

void WorldRaster::forget() {
    if (auto* recorder = std::get_if<renderer::gpu::Recorder>(&target_)) {
        recorder->forget();
    }
}

std::vector<renderer::gpu::TextureId> WorldRaster::release_ids() {
    if (auto* recorder = std::get_if<renderer::gpu::Recorder>(&target_)) {
        return recorder->release_ids();
    }

    return {};
}

void WorldRaster::retire_ids(std::span<const renderer::gpu::TextureId> ids) {
    if (auto* recorder = std::get_if<renderer::gpu::Recorder>(&target_)) {
        recorder->retire_ids(ids);
    }
}

std::optional<std::size_t> WorldRaster::start_op() {
    if (auto* recorder = std::get_if<renderer::gpu::Recorder>(&target_)) {
        return recorder->start_op();
    }

    return std::nullopt;
}

WorldPixels WorldRaster::take() {
    if (const auto* cpu = std::get_if<CPUTarget>(&target_)) {
        return std::cref(cpu->surface);
    }

    return std::get<renderer::gpu::Recorder>(target_).take();
}

renderer::Raster& WorldRaster::active() {
    if (auto* cpu = std::get_if<CPUTarget>(&target_)) {
        return cpu->raster;
    }

    return std::get<renderer::gpu::Recorder>(target_);
}

const renderer::Raster& WorldRaster::active() const {
    if (const auto* cpu = std::get_if<CPUTarget>(&target_)) {
        return cpu->raster;
    }

    return std::get<renderer::gpu::Recorder>(target_);
}

}  // namespace wh::game
