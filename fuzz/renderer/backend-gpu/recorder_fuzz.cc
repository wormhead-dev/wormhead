// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::renderer::gpu's recorder. The input sets a small
// picture, then makes raster writes (pixels, fills, blits under every
// transform with and without a blend table, dithers, surface blits) on the
// recorder and on the CPU backend's SurfaceRaster, with clip changes, changes
// to the picture's bytes, frames taken between them and frames the GPU never
// draws, after which the recorder forgets its textures. Invariants: the
// recorder answers every write as SurfaceRaster does (but a mode 5 blit's,
// recorder.hh), every op lies inside the clip rectangle it was recorded
// under, every op reads a texture the GPU holds (one its frame or an earlier
// one uploaded and no frame retired yet), and the OpRaster running each frame
// on a second surface draws what SurfaceRaster drew.
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <support/op_raster.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <set>
#include <span>
#include <variant>
#include <vector>

namespace {

using wh::renderer::BlendTable;
using wh::renderer::BlitRequest;
using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::SurfaceBlit;
using wh::renderer::cpu::SurfaceRaster;
using wh::renderer::gpu::Blit;
using wh::renderer::gpu::Dither;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Op;
using wh::renderer::gpu::Pixel;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::Recorder;
using wh::renderer::gpu::TextureId;
using wh::renderer::gpu::testing::OpRaster;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    std::uint8_t byte() {
        if (bytes_.empty()) {
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

    // Mostly small coordinates around the target, sometimes anything.
    std::int32_t coordinate() {
        constexpr std::int32_t SPAN = 48;
        constexpr std::int32_t BELOW = 16;
        return (byte() & 7U) == 0 ? word() : static_cast<std::int32_t>(byte() % SPAN) - BELOW;
    }

private:
    std::span<const std::uint8_t> bytes_;
};

constexpr std::int32_t TARGET_SIZE = 16;
constexpr std::int32_t PICTURE_WIDTH = 5;
constexpr std::int32_t PICTURE_HEIGHT = 4;
constexpr std::int32_t PICTURE_STRIDE = 6;
constexpr std::uint32_t ROTATIONS = 18;  // -1 to 16: every rotation id and one each side
constexpr std::uint32_t MODES = 7;       // every mode and one past them
constexpr std::int32_t COLLIDE = 5;
constexpr std::int32_t ROTATION_SHIFT = 16;

BlendTable make_table() {
    BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index * 7) ^ (index >> 8U));
    }

    return table;
}

bool inside(std::int32_t x, std::int32_t y, const ClipRect& clip) {
    return x >= clip.left && x < clip.right && y >= clip.top && y < clip.bottom;
}

bool inside(const ClipRect& area, const ClipRect& clip) {
    return area.left >= clip.left && area.left < area.right && area.right <= clip.right && area.top >= clip.top &&
           area.top < area.bottom && area.bottom <= clip.bottom;
}

// The textures a GPU running the frames would hold.
class Held {
public:
    // The frame as the GPU runs it: its textures uploaded, its ops drawn,
    // then its retired textures let go. Each op lies inside `clip`.
    void run(const FrameOps& frame, const ClipRect& clip) {
        for (const auto& texture : frame.textures) {
            require(held_.insert(texture.id).second);
        }

        for (const Op& op : frame.ops) {
            require(valid(op, clip));
        }

        for (const TextureId id : frame.retired) {
            require(held_.erase(id) == 1 || lost_.erase(id) == 1);
        }
    }

    // A frame the GPU never drew, after which it holds no texture.
    void lose(const FrameOps& frame) {
        lost_.insert(held_.begin(), held_.end());
        for (const auto& texture : frame.textures) {
            lost_.insert(texture.id);
        }

        held_.clear();
    }

private:
    [[nodiscard]] bool valid(const Op& op, const ClipRect& clip) const {
        if (const auto* fill = std::get_if<Fill>(&op)) {
            return inside(fill->area, clip);
        }

        if (const auto* pixels = std::get_if<Pixels>(&op)) {
            return !pixels->pixels.empty() && std::ranges::all_of(pixels->pixels, [&](const Pixel& pixel) {
                return inside(pixel.x, pixel.y, clip);
            });
        }

        if (const auto* blit = std::get_if<Blit>(&op)) {
            const std::int64_t area =
                static_cast<std::int64_t>(blit->area.right - blit->area.left) * (blit->area.bottom - blit->area.top);
            return inside(blit->area, clip) && blit->written > 0 && blit->written <= area &&
                   held_.contains(blit->source) && (!blit->table || held_.contains(*blit->table));
        }

        const auto& dither = std::get<Dither>(op);
        return inside(dither.area, clip) && held_.contains(dither.source);
    }

    std::set<TextureId> held_;
    std::set<TextureId> lost_;
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const BlendTable TABLE = make_table();
    Input input(std::span<const std::uint8_t>(data, size));

    // A picture whose bytes may stop short of its last row.
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(PICTURE_STRIDE * PICTURE_HEIGHT));
    for (std::uint8_t& pixel : bytes) {
        pixel = (input.byte() & 1U) != 0 ? input.byte() : 0;
    }

    bytes.resize(bytes.size() - (input.byte() % 4U));
    const ImageView picture{
        .width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .stride = PICTURE_STRIDE, .pixels = bytes};

    IndexedSurface surface(TARGET_SIZE, TARGET_SIZE);
    SurfaceRaster raster(surface);
    Recorder recorder(TARGET_SIZE, TARGET_SIZE);
    Held held;
    IndexedSurface replayed(TARGET_SIZE, TARGET_SIZE);
    OpRaster replay;
    ClipRect clip = raster.clip();

    const auto take = [&] {
        const FrameOps frame = recorder.take();
        held.run(frame, clip);
        replay.run(frame, replayed);
        require(std::ranges::equal(surface.pixels(), replayed.pixels()));
    };

    const auto request = [&] {
        const std::uint32_t rotation = input.byte() % ROTATIONS;
        const std::uint32_t mode = input.byte() % MODES;
        return BlitRequest{.x = input.coordinate(),
                           .y = input.coordinate(),
                           .width = input.coordinate(),
                           .height = input.coordinate(),
                           .source = picture,
                           .source_x = input.coordinate(),
                           .source_y = input.coordinate(),
                           .table = (input.byte() & 1U) != 0 ? &TABLE : nullptr,
                           .transform = static_cast<std::int32_t>(((rotation - 1U) << ROTATION_SHIFT) | mode)};
    };

    while (!input.empty()) {
        constexpr std::uint8_t KINDS = 9;

        switch (input.byte() % KINDS) {
        case 0: {
            const std::int32_t x = input.coordinate();
            const std::int32_t y = input.coordinate();
            const std::int32_t colour = input.word();
            raster.put_pixel(x, y, colour);
            recorder.put_pixel(x, y, colour);
            break;
        }
        case 1: {
            // The driver clips a fill itself: an area inside the clip.
            const ClipRect area{.left = clip.left + (input.byte() % 4),
                                .top = clip.top + (input.byte() % 4),
                                .right = clip.right - (input.byte() % 4),
                                .bottom = clip.bottom - (input.byte() % 4)};
            const std::uint8_t colour = input.byte();
            if (area.right >= area.left) {
                raster.fill(area, colour);
                recorder.fill(area, colour);
            }

            break;
        }
        case 2: {
            const BlitRequest blit = request();
            const auto drawn = raster.blit(blit);
            const auto recorded = recorder.blit(blit);
            if ((blit.transform & 0xFFFF) != COLLIDE) {
                require(drawn.has_value() == recorded.has_value());
            }

            break;
        }
        case 3: {
            const BlitRequest blit = request();
            const std::uint32_t parity = input.byte();
            raster.dither(blit, parity);
            recorder.dither(blit, parity);
            break;
        }
        case 4: {
            const SurfaceBlit blit{.source = picture,
                                   .x = input.coordinate(),
                                   .y = input.coordinate(),
                                   .width = input.coordinate(),
                                   .height = input.coordinate(),
                                   .keyed = (input.byte() & 1U) != 0};
            require(raster.blit_surface(blit) == recorder.blit_surface(blit));
            break;
        }
        case 5:
            // A new clip starts a frame, so each frame's ops share one.
            take();
            clip = {.left = input.byte() % 6,
                    .top = input.byte() % 6,
                    .right = TARGET_SIZE - (input.byte() % 6),
                    .bottom = TARGET_SIZE - (input.byte() % 6)};
            raster.set_clip(clip);
            recorder.set_clip(clip);
            require(recorder.clip() == raster.clip());
            break;
        case 6:
            if (!bytes.empty()) {
                bytes[input.byte() % bytes.size()] = input.byte();
            }

            break;
        case 7:
            // A frame the GPU never drew: what it shows is the CPU's again,
            // and it holds no texture.
            held.lose(recorder.take());
            recorder.forget();
            replay = OpRaster();
            std::ranges::copy(surface.pixels(), replayed.bytes().begin());
            break;
        default:
            take();
            break;
        }
    }

    take();
    return 0;
}
