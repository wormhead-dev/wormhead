// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::testing::OpRaster -- a frame's ops run on an 8-bit
// surface, one pixel at a time, by the rules the GPU draws them with. With the
// Recorder it draws what the CPU backend's SurfaceRaster draws, which the
// tests and the recorder's fuzz target hold it to, and the GPU's tests hold
// the GPU to what it draws.
#pragma once

#include <wh/math/wrapping.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <variant>

namespace wh::renderer::gpu::testing {

namespace op_raster_detail {

using math::wrapping_add;
using math::wrapping_sub;

inline constexpr std::int32_t GROUP = 4;
inline constexpr std::size_t TABLE_SIDE = 256;

inline void write(IndexedSurface& target, std::int32_t x, std::int32_t y, std::uint8_t value) {
    target.row(x, y, 1)[0] = value;
}

// The texture's byte at (x, y), addressed as WA.exe's blitters address it.
// A blit's written pixels never read past the bytes.
inline std::uint8_t byte_at(const Texture& texture, std::int32_t x, std::int32_t y) {
    const std::int64_t offset = (static_cast<std::int64_t>(y) * texture.stride) + x;
    return texture.pixels.at(static_cast<std::size_t>(offset));
}

inline void draw(const Fill& fill, IndexedSurface& target) {
    for (std::int32_t y = fill.area.top; y < fill.area.bottom; ++y) {
        for (std::int32_t x = fill.area.left; x < fill.area.right; ++x) {
            write(target, x, y, fill.colour);
        }
    }
}

inline void draw(const Pixels& pixels, IndexedSurface& target) {
    for (const Pixel& pixel : pixels.pixels) {
        write(target, pixel.x, pixel.y, pixel.colour);
    }
}

inline void draw(const Blit& blit, const Texture& source, const Texture* table, IndexedSurface& target) {
    const std::int32_t columns = blit.area.right - blit.area.left;
    const std::int32_t rows = blit.area.bottom - blit.area.top;
    const std::int32_t grouped = blit.rule == BlitRule::GROUPED ? columns - (columns % GROUP) : 0;
    const auto step = [&](const BlitAxis& axis, std::int32_t i, std::int32_t j) {
        const std::int32_t count = axis.from_rows ? rows : columns;
        const std::int32_t index = axis.from_rows ? j : i;
        return axis.backward ? count - 1 - index : index;
    };
    const auto read = [&](std::int32_t i, std::int32_t j) {
        return byte_at(source, wrapping_add(blit.origin_x, step(blit.read_x, i, j)),
                       wrapping_add(blit.origin_y, step(blit.read_y, i, j)));
    };
    const auto blended = [&](std::uint8_t drawn, std::uint8_t pixel) {
        return table == nullptr ? pixel : table->pixels.at((static_cast<std::size_t>(drawn) * TABLE_SIDE) + pixel);
    };

    for (std::int32_t j = 0; j < rows; ++j) {
        for (std::int32_t i = 0; i < columns; ++i) {
            if ((static_cast<std::int64_t>(j) * columns) + i >= blit.written) {
                return;
            }

            const std::int32_t x = blit.area.left + i;
            const std::int32_t y = blit.area.top + j;
            const std::uint8_t drawn = target.at(x, y);
            const std::uint8_t pixel = read(i, j);

            if (blit.rule == BlitRule::COPY) {
                write(target, x, y, pixel);
                continue;
            }

            if (i < grouped) {
                // A group blends whole, its 0s too, unless all four are 0.
                const std::int32_t first = i - (i % GROUP);
                std::array<std::uint8_t, GROUP> lanes{};
                for (std::int32_t lane = 0; lane < GROUP; ++lane) {
                    lanes[static_cast<std::size_t>(lane)] = read(first + lane, j);
                }

                if (std::ranges::any_of(lanes, [](std::uint8_t lane) { return lane != 0; })) {
                    write(target, x, y, blended(drawn, pixel));
                }

                continue;
            }

            // Every other rule leaves the pixel under a 0 as it is. The
            // columns after a grouped blit's last whole group are keyed.
            if (pixel == 0) {
                continue;
            }

            if (blit.rule == BlitRule::KEYED || blit.rule == BlitRule::GROUPED) {
                write(target, x, y, blended(drawn, pixel));
            } else if (blit.rule == BlitRule::OVER_OPAQUE) {
                if (drawn != 0) {
                    write(target, x, y, pixel);
                }
            } else if (blit.rule == BlitRule::OVER_BACKGROUND) {
                if (drawn == 0) {
                    write(target, x, y, pixel);
                }
            } else {
                write(target, x, y, 0);  // CLEAR
            }
        }
    }
}

inline void draw(const Dither& dither, const Texture& source, IndexedSurface& target) {
    for (std::int32_t y = dither.area.top; y < dither.area.bottom; ++y) {
        for (std::int32_t x = dither.area.left; x < dither.area.right; ++x) {
            const auto bits = static_cast<std::uint32_t>(x) ^ static_cast<std::uint32_t>(y) ^ dither.parity;
            if ((bits & 1U) == 0) {
                continue;
            }

            const std::int32_t source_x = wrapping_add(dither.origin_x, wrapping_sub(x, dither.area.left));
            const std::int32_t source_y = wrapping_add(dither.origin_y, wrapping_sub(y, dither.area.top));
            if (source_x < 0 || source_x >= source.width || source_y < 0 || source_y >= source.height) {
                continue;
            }

            // Inside the width and height but past the bytes reads 0.
            const auto offset = (static_cast<std::size_t>(source_y) * static_cast<std::size_t>(source.stride)) +
                                static_cast<std::size_t>(source_x);
            const std::uint8_t pixel = offset < source.pixels.size() ? source.pixels[offset] : std::uint8_t{0};
            if (pixel != 0) {
                write(target, x, y, pixel);
            }
        }
    }
}

}  // namespace op_raster_detail

class OpRaster {
public:
    // The frame's textures taken, its ops run in order on `target`, then the
    // textures it retires let go. An op reads only textures held.
    void run(const FrameOps& frame, IndexedSurface& target) {
        using op_raster_detail::draw;
        take(frame);
        for (const Op& op : frame.ops) {
            if (const auto* fill = std::get_if<Fill>(&op)) {
                draw(*fill, target);
            } else if (const auto* pixels = std::get_if<Pixels>(&op)) {
                draw(*pixels, target);
            } else if (const auto* blit = std::get_if<Blit>(&op)) {
                const Texture* table = blit->table ? &textures_.at(*blit->table) : nullptr;
                draw(*blit, textures_.at(blit->source), table, target);
            } else {
                const auto& dither = std::get<Dither>(op);
                draw(dither, textures_.at(dither.source), target);
            }
        }

        retire(frame);
    }

    // A frame a test doesn't look at: its textures taken and the ones it
    // retires let go, as run does, but none of its ops run, so the frames
    // after it read the textures they would.
    void skip(const FrameOps& frame) {
        take(frame);
        retire(frame);
    }

    // How many textures it holds.
    [[nodiscard]] std::size_t textures() const { return textures_.size(); }

private:
    void take(const FrameOps& frame) {
        for (const Texture& texture : frame.textures) {
            textures_.insert_or_assign(texture.id, texture);
        }
    }

    void retire(const FrameOps& frame) {
        for (const TextureId id : frame.retired) {
            textures_.erase(id);
        }
    }

    std::map<TextureId, Texture> textures_;
};

}  // namespace wh::renderer::gpu::testing
