// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/recorder.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

namespace wh::renderer::gpu {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t TABLE_SIDE = 256;

std::int64_t pixel_count(const ClipRect& area) {
    return static_cast<std::int64_t>(area.right - area.left) * (area.bottom - area.top);
}

// The blend table as a picture: the index drawn over destination d from
// source s at column s of row d.
ImageView table_picture(const BlendTable& table) {
    return {.width = TABLE_SIDE, .height = TABLE_SIDE, .stride = TABLE_SIDE, .pixels = table};
}

}  // namespace

Recorder::Recorder(std::int32_t width, std::int32_t height)
    : width_(width)
    , height_(height)
    , clip_{.left = 0, .top = 0, .right = width, .bottom = height} {}

void Recorder::put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) {
    if (x < clip_.left || x >= clip_.right || y < clip_.top || y >= clip_.bottom) {
        return;
    }

    const Pixel pixel{.x = x, .y = y, .colour = static_cast<std::uint8_t>(colour)};

    // A line's or a dot's pixels, plotted one after another, share an op,
    // unless a new op was started between them.
    const bool started = std::exchange(op_started_, false);
    if (!frame_.ops.empty() && !started) {
        if (auto* pixels = std::get_if<Pixels>(&frame_.ops.back())) {
            pixels->pixels.push_back(pixel);
            return;
        }
    }

    frame_.ops.emplace_back(Pixels{.pixels = {pixel}});
}

std::size_t Recorder::start_op() {
    op_started_ = true;
    return frame_.ops.size();
}

void Recorder::fill(const ClipRect& area, std::int32_t colour) {
    if (area.right <= area.left || area.bottom <= area.top) {
        return;
    }

    frame_.ops.emplace_back(Fill{.area = area, .colour = static_cast<std::uint8_t>(colour)});
}

std::expected<void, BlitFault> Recorder::blit(const BlitRequest& request) {
    const std::optional<BlitPlan> plan = plan_blit(clip_, request);
    if (!plan) {
        return {};
    }

    const std::int64_t written = plan->written.value_or(pixel_count(plan->area));
    if (written > 0) {
        const TextureId source = texture(request.source);

        // Only the keyed rules blend; the others leave the table unread.
        std::optional<TextureId> table;
        if (request.table != nullptr && (plan->rule == BlitRule::KEYED || plan->rule == BlitRule::GROUPED)) {
            table = texture(table_picture(*request.table));
        }

        frame_.ops.emplace_back(Blit{.area = plan->area,
                                     .source = source,
                                     .origin_x = plan->origin_x,
                                     .origin_y = plan->origin_y,
                                     .read_x = plan->read_x,
                                     .read_y = plan->read_y,
                                     .rule = plan->rule,
                                     .table = table,
                                     .written = written});
    }

    if (plan->written) {
        return std::unexpected(BlitFault::SOURCE_OUTSIDE);
    }

    return {};
}

void Recorder::dither(const BlitRequest& request, std::uint32_t parity) {
    if (request.width <= 0 || request.height <= 0) {
        return;
    }

    // The rectangle's pixels inside the clip rectangle: its ends cannot wrap
    // into it, which lies at or right of 0.
    const std::int64_t left = std::max<std::int64_t>(request.x, clip_.left);
    const std::int64_t top = std::max<std::int64_t>(request.y, clip_.top);
    const std::int64_t right =
        std::min<std::int64_t>(static_cast<std::int64_t>(request.x) + request.width, clip_.right);
    const std::int64_t bottom =
        std::min<std::int64_t>(static_cast<std::int64_t>(request.y) + request.height, clip_.bottom);
    if (right <= left || bottom <= top) {
        return;
    }

    const ClipRect area{.left = static_cast<std::int32_t>(left),
                        .top = static_cast<std::int32_t>(top),
                        .right = static_cast<std::int32_t>(right),
                        .bottom = static_cast<std::int32_t>(bottom)};
    frame_.ops.emplace_back(Dither{.area = area,
                                   .source = texture(request.source),
                                   .origin_x = wrapping_add(request.source_x, wrapping_sub(area.left, request.x)),
                                   .origin_y = wrapping_add(request.source_y, wrapping_sub(area.top, request.y)),
                                   .parity = parity});
}

bool Recorder::blit_surface(const SurfaceBlit& request) {
    const std::int32_t right_edge = wrapping_add(request.x, request.width);
    const std::int32_t bottom_edge = wrapping_add(request.y, request.height);
    if (request.x >= clip_.right || right_edge <= clip_.left || request.y >= clip_.bottom || bottom_edge <= clip_.top) {
        return true;
    }

    const ClipRect area{.left = std::max(request.x, clip_.left),
                        .top = std::max(request.y, clip_.top),
                        .right = std::min(right_edge, clip_.right),
                        .bottom = std::min(bottom_edge, clip_.bottom)};
    if (area.left >= area.right || area.top >= area.bottom) {
        return true;
    }

    // Row by row: the rows before the first that leaves the picture's bytes.
    const std::int32_t columns = area.right - area.left;
    const std::int32_t origin_x = wrapping_sub(area.left, request.x);
    const std::int32_t origin_y = wrapping_sub(area.top, request.y);
    std::int32_t rows = 0;
    while (rows < area.bottom - area.top &&
           request.source.row(origin_x, wrapping_add(origin_y, rows), columns).has_value()) {
        ++rows;
    }

    if (rows > 0) {
        frame_.ops.emplace_back(Blit{.area = area,
                                     .source = texture(request.source),
                                     .origin_x = origin_x,
                                     .origin_y = origin_y,
                                     .read_x = {},
                                     .read_y = {.from_rows = true, .backward = false},
                                     .rule = request.keyed ? BlitRule::KEYED : BlitRule::COPY,
                                     .table = std::nullopt,
                                     .written = static_cast<std::int64_t>(rows) * columns});
    }

    return rows == area.bottom - area.top;
}

TextureId Recorder::texture(const ImageView& picture) {
    const Key key{picture.pixels.data(), picture.pixels.size(), picture.width, picture.height, picture.stride};
    auto [found, made] = known_.try_emplace(key);
    Known& known = found->second;
    known.read = true;

    if (!made && std::ranges::equal(known.bytes, picture.pixels)) {
        return known.id;
    }

    // A version an op of this frame may still read: the GPU lets it go after
    // the frame.
    if (!made) {
        frame_.retired.push_back(known.id);
    }

    known.id = TextureId{next_id_++};
    known.bytes.assign(picture.pixels.begin(), picture.pixels.end());
    frame_.textures.push_back({.id = known.id,
                               .width = picture.width,
                               .height = picture.height,
                               .stride = picture.stride,
                               .pixels = known.bytes});
    return known.id;
}

FrameOps Recorder::take() {
    for (auto known = known_.begin(); known != known_.end();) {
        Known& kept = known->second;
        if (kept.read) {
            kept.read = false;
            kept.unread = 0;
        } else if (++kept.unread > KEPT_FRAMES) {
            frame_.retired.push_back(kept.id);
            known = known_.erase(known);
            continue;
        }

        ++known;
    }

    op_started_ = false;
    return std::exchange(frame_, {});
}

void Recorder::resize(std::int32_t width, std::int32_t height) {
    width_ = width;
    height_ = height;
    clip_ = {.left = 0, .top = 0, .right = width, .bottom = height};
}

void Recorder::forget() {
    for (const auto& [key, known] : known_) {
        frame_.retired.push_back(known.id);
    }

    known_.clear();
}

std::vector<TextureId> Recorder::release_ids() {
    FrameOps dropped = std::exchange(frame_, {});
    std::vector<TextureId> ids = std::move(dropped.retired);
    for (const auto& [key, known] : known_) {
        ids.push_back(known.id);
    }

    known_.clear();
    op_started_ = false;
    return ids;
}

void Recorder::retire_ids(std::span<const TextureId> ids) {
    for (const TextureId id : ids) {
        frame_.retired.push_back(id);
        const std::uint32_t value = std::to_underlying(id);
        if (value >= next_id_) {
            next_id_ = value + 1;
        }
    }
}

}  // namespace wh::renderer::gpu
