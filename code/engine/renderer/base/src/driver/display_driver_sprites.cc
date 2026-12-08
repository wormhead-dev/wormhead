// SPDX-License-Identifier: GPL-3.0-or-later
// The display driver's picture calls, one for sprites and one for pictures, and
// what they draw with: the centred blits, the dithered blit and the horizontal
// tiling, through the raster.
#include <wh/math/wrapping.hh>
#include <wh/renderer/driver/display_driver.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace wh::renderer {

namespace {

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The flags in a sprite handle's or a picture call's high half.
enum class Flag : std::uint32_t {
    TILED = 0x10000,              // repeated across the clip rectangle's width
    MIRROR_X = 0x40000,           // rotation id bit 0
    MIRROR_Y = 0x80000,           // rotation id bit 1
    COPY = 0x100000,              // pictures: copied, index 0 drawn (blit mode 0)
    GAMMA_BLEND = 0x200000,       // through the first blend table
    MASKED = 0x400000,            // recoloured through a row of the first blend table
    REVERSED_PHASE = 0x800000,    // the phase runs from the end
    QUARTER_TURNS = 0x1000000,    // the phase's quarter picks a quarter turn
    BOUNCED_PHASE = 0x2000000,    // the phase squeezed into WA.exe's back-and-forth range
    LINEAR_BLEND = 0x4000000,     // through the second blend table
    DITHER_EVEN = 0x8000000,      // every other pixel
    DITHER_ODD = 0x10000000,      // the other half
};

constexpr std::uint32_t ID_MASK = 0xFFFF;
constexpr std::int32_t PHASE_WHOLE = 0x10000;
constexpr std::int32_t PHASE_LAST = 0xFFFF;
constexpr std::int32_t PHASE_HALF = 0x8000;
constexpr std::int32_t KEYED_MODE = 1;

bool has(std::uint32_t flags, Flag flag) { return (flags & std::to_underlying(flag)) != 0; }

// The phase as the sprite call hands it on.
std::int32_t handle_phase(std::uint32_t handle, std::int32_t phase) {
    // Sprites 469 to 471 run their reversed phase at 4/9 of the speed.
    constexpr std::uint32_t SLOW_FIRST = 469;
    constexpr std::uint32_t SLOW_COUNT = 3;
    constexpr std::int32_t SLOW_SCALE = 8;
    constexpr std::int32_t SLOW_DIVISOR = 18;

    if (has(handle, Flag::REVERSED_PHASE)) {
        phase = wrapping_sub(PHASE_WHOLE, phase);

        if ((handle & ID_MASK) - SLOW_FIRST < SLOW_COUNT) {
            phase = wrapping_mul(phase, SLOW_SCALE) / SLOW_DIVISOR;
        }
    }

    if (has(handle, Flag::BOUNCED_PHASE)) {
        constexpr std::int32_t SQUEEZE = 31;
        constexpr std::int32_t SQUEEZE_DIVISOR = 32;
        constexpr std::int32_t OFFSET = 0x400;
        constexpr std::int32_t RANGE = 0xF800;
        constexpr std::int32_t MOVED_BIT = 0x400;
        constexpr std::int32_t MOVED_TO = 0x8000;
        std::int32_t folded = (wrapping_add(wrapping_mul(phase, SQUEEZE) / SQUEEZE_DIVISOR, OFFSET) & PHASE_LAST);
        folded = (folded % RANGE) / 2;

        if ((folded & MOVED_BIT) != 0) {
            folded = (folded & ~MOVED_BIT) | MOVED_TO;
        }

        phase = folded;
    }

    return phase;
}

// Where tiling starts: the last tile edge at or left of the clip's left edge.
// Nothing when the tile is not wider than 0 and WA.exe would loop for ever.
std::optional<std::int32_t> first_tile(std::int32_t x, std::int32_t width, std::int32_t left) {
    if (x != left && width <= 0) {
        return std::nullopt;
    }
    while (x < left) {
        x = wrapping_add(x, width);
    }
    while (x > left) {
        x = wrapping_sub(x, width);
    }

    return x;
}

}  // namespace

struct DisplayDriver::SpriteDraw {
    std::uint32_t flags;
    std::int32_t phase;
    std::int32_t x;  // the call's whole pixels
    std::int32_t y;
};

// The sprite call.
std::expected<void, RasterError> DisplayDriver::draw_sprite(const driver::DrawSprite& call) {
    const std::uint32_t id = call.sprite & ID_MASK;
    if (id == 0) {
        return {};
    }

    if (id >= SPRITE_ID_LIMIT) {
        return std::unexpected(RasterError::SPRITE_ID_OUT_OF_RANGE);
    }

    const SpriteDraw draw{.flags = call.sprite & ~ID_MASK,
                          .phase = handle_phase(call.sprite, call.phase),
                          .x = call.x.whole(),
                          .y = call.y.whole()};
    const SpriteKind kind = sprites_.kind(id);
    if (kind == SpriteKind::STATIC) {
        return draw_static_sprite(id, draw);
    }

    if (kind == SpriteKind::DEVICE) {
        return draw_device_sprite(id, draw);
    }

    return {};
}

std::expected<void, RasterError> DisplayDriver::draw_static_sprite(std::uint32_t id, const SpriteDraw& draw) {
    std::int32_t phase = draw.phase;
    std::int32_t rotation = 0;

    if (has(draw.flags, Flag::QUARTER_TURNS)) {
        // Each quarter of the phase is a quarter turn.
        constexpr std::array<std::int32_t, 4> TURNS{8, 12, 0, 4};
        const std::int32_t turned = wrapping_add(wrapping_mul(phase, 4), PHASE_HALF);
        phase = turned & PHASE_LAST;
        const std::int32_t quarter = (turned >> 16) % 4;
        rotation = quarter < 0 ? 0 : TURNS[static_cast<std::size_t>(quarter)];
    }

    const std::optional<StaticFrame> frame = sprites_.static_frame(id, phase);
    if (!frame) {
        return std::unexpected(RasterError::SPRITE_FRAME_MISSING);
    }

    const std::int32_t left = frame->left;
    const std::int32_t top = frame->top;
    const std::int32_t right = frame->right;
    const std::int32_t bottom = frame->bottom;
    if (left >= right || top >= bottom) {
        return {};
    }

    ImageView source = frame->pixels;
    const std::int32_t width = right - left;
    const std::int32_t height = bottom - top;

    if (has(draw.flags, Flag::MASKED)) {
        // Copied into the mask buffer and the whole buffer recoloured through
        // the mask row, its entry 0 held at 0 meanwhile. The frame's own
        // pixels: the copy cannot read past them.
        [[maybe_unused]] const auto copied = blit_rect(mask_, {.x = 0,
                                                               .y = 0,
                                                               .width = width,
                                                               .height = height,
                                                               .source = source,
                                                               .source_x = 0,
                                                               .source_y = 0,
                                                               .table = nullptr,
                                                               .transform = 0});
        assert(copied.has_value());
        std::array<std::uint8_t, 256> row{};
        std::ranges::copy_n(tables_[0].begin() + (static_cast<std::ptrdiff_t>(mask_row_) << 8U), std::ssize(row),
                            row.begin());
        row[0] = 0;
        mask_.recolour(row);
        source = mask_.view();
    }

    if (has(draw.flags, Flag::MIRROR_X)) {
        rotation |= 1;
    }

    if (has(draw.flags, Flag::MIRROR_Y)) {
        rotation |= 2;
    }

    // Where the frame lands for each rotation: the sprite's width and height
    // centred on the call, the frame inside it.
    const std::int32_t full_width = frame->full_width;
    const std::int32_t full_height = frame->full_height;
    const std::int32_t centre_x = wrapping_add(centre_x_, draw.x);
    const std::int32_t centre_y = wrapping_add(centre_y_, draw.y);
    const auto from_start = [](std::int32_t centre, std::int32_t full, std::int32_t start) {
        return wrapping_add(wrapping_sub(centre, full / 2), start);
    };
    const auto from_end = [](std::int32_t centre, std::int32_t full, std::int32_t end) {
        return wrapping_sub(wrapping_add(centre, full / 2), end);
    };
    BlitRequest request{.x = 0,
                        .y = 0,
                        .width = width,
                        .height = height,
                        .source = source,
                        .source_x = 0,
                        .source_y = 0,
                        .table = nullptr,
                        .transform = (rotation << 16) | KEYED_MODE};

    switch (rotation) {
    case 1:
    case 10:
        request.x = from_end(centre_x, full_width, right);
        request.y = from_start(centre_y, full_height, top);
        break;
    case 2:
    case 9:
        request.x = from_start(centre_x, full_width, left);
        request.y = from_end(centre_y, full_height, bottom);
        break;
    case 3:
    case 8:
        request.x = from_end(centre_x, full_width, right);
        request.y = from_end(centre_y, full_height, bottom);
        break;
    case 4:
    case 15:
        request.x = from_start(centre_x, full_height, top);
        request.y = from_end(centre_y, full_width, right);
        break;
    case 5:
    case 14:
        request.x = from_end(centre_x, full_height, bottom);
        request.y = from_end(centre_y, full_width, right);
        break;
    case 6:
    case 13:
        request.x = from_start(centre_x, full_height, top);
        request.y = from_start(centre_y, full_width, left);
        break;
    case 7:
    case 12:
        request.x = from_end(centre_x, full_height, bottom);
        request.y = from_start(centre_y, full_width, left);
        break;
    default:
        request.x = from_start(centre_x, full_width, left);
        request.y = from_start(centre_y, full_height, top);
        break;
    }

    // The quarter turns draw a rectangle on its side.
    if (rotation >= 4 && rotation != 8 && rotation != 9 && rotation != 10 && rotation != 11) {
        std::swap(request.width, request.height);
    }

    if (has(draw.flags, Flag::GAMMA_BLEND) || has(draw.flags, Flag::LINEAR_BLEND)) {
        request.table = &tables_[has(draw.flags, Flag::GAMMA_BLEND) ? 0 : 1];
        return blit(request);
    }

    if (has(draw.flags, Flag::DITHER_EVEN) || has(draw.flags, Flag::DITHER_ODD)) {
        raster_.dither(request, frame_toggle_ ^ (has(draw.flags, Flag::DITHER_EVEN) ? 0U : 1U));
        return {};
    }

    if (has(draw.flags, Flag::TILED)) {
        return blit_tiled(request);
    }

    return blit(request);
}

std::expected<void, RasterError> DisplayDriver::draw_device_sprite(std::uint32_t id, const SpriteDraw& draw) {
    const std::optional<DeviceSpriteFrame> frame = sprites_.device_frame(id, draw.phase);
    if (!frame) {
        return std::unexpected(RasterError::SPRITE_FRAME_MISSING);
    }

    const ImageView& picture = frame->pixels;
    const std::int32_t x =
        wrapping_add(wrapping_add(wrapping_sub(centre_x_, frame->sprite_width / 2), frame->left), draw.x);
    const std::int32_t y =
        wrapping_add(wrapping_add(wrapping_sub(centre_y_, frame->sprite_height / 2), frame->top), draw.y);
    // The frame is the whole surface: nothing reads past it.
    const auto frame_at = [&](std::int32_t left) {
        [[maybe_unused]] const bool inside = raster_.blit_surface(
            {.source = picture, .x = left, .y = y, .width = picture.width, .height = picture.height, .keyed = true});
        assert(inside);
    };

    if (!has(draw.flags, Flag::TILED)) {
        frame_at(x);
        return {};
    }

    const std::optional<std::int32_t> start = first_tile(x, picture.width, raster_.clip().left);
    if (!start || (picture.width <= 0 && *start < raster_.clip().right)) {
        return std::unexpected(RasterError::TILE_RUNAWAY);
    }

    for (std::int32_t tile = *start; tile < raster_.clip().right; tile = wrapping_add(tile, picture.width)) {
        frame_at(tile);
    }

    return {};
}

// The picture call.
std::expected<void, RasterError> DisplayDriver::draw_image(const driver::DrawImage& call) {
    const std::optional<ImageView> picture = images_.find(call.image);
    if (!picture) {
        return std::unexpected(RasterError::UNKNOWN_IMAGE);
    }

    const std::int32_t width = wrapping_sub(call.source_right, call.source_left);
    const std::int32_t height = wrapping_sub(call.source_bottom, call.source_top);
    BlitRequest request{.x = wrapping_sub(wrapping_add(call.x.whole(), centre_x_), width / 2),
                        .y = wrapping_sub(wrapping_add(call.y.whole(), centre_y_), height / 2),
                        .width = width,
                        .height = height,
                        .source = *picture,
                        .source_x = call.source_left,
                        .source_y = call.source_top,
                        .table = nullptr,
                        .transform = has(call.blit_flags, Flag::COPY) ? 0 : KEYED_MODE};

    if (has(call.blit_flags, Flag::GAMMA_BLEND) || has(call.blit_flags, Flag::LINEAR_BLEND)) {
        request.table = &tables_[has(call.blit_flags, Flag::GAMMA_BLEND) ? 0 : 1];
        return blit(request);
    }

    if (has(call.blit_flags, Flag::DITHER_EVEN) || has(call.blit_flags, Flag::DITHER_ODD)) {
        raster_.dither(request, frame_toggle_ ^ (has(call.blit_flags, Flag::DITHER_EVEN) ? 0U : 1U));
        return {};
    }

    return blit(request);
}

// The centred blits: nothing unless the rectangle has width and height, then
// the picture blit.
std::expected<void, RasterError> DisplayDriver::blit(const BlitRequest& request) {
    if (request.width <= 0 || request.height <= 0) {
        return {};
    }

    if (!raster_.blit(request)) {
        return std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE);
    }

    return {};
}

// The picture from its own top left, again and again across the clip rectangle,
// with no table.
std::expected<void, RasterError> DisplayDriver::blit_tiled(BlitRequest request) {
    // A static frame is never empty, so its tile always has a width.
    assert(request.width > 0);
    const std::int32_t start = first_tile(request.x, request.width, raster_.clip().left).value_or(0);
    request.source_x = 0;
    request.source_y = 0;
    request.table = nullptr;

    for (request.x = start; request.x < raster_.clip().right; request.x = wrapping_add(request.x, request.width)) {
        if (!raster_.blit(request)) {
            return std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE);
        }
    }

    return {};
}

}  // namespace wh::renderer
