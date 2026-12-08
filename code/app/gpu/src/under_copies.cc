// SPDX-License-Identifier: GPL-3.0-or-later
#include <under_copies.hh>

#include <wh/renderer/raster/blit.hh>

#include <algorithm>
#include <variant>

namespace wh::gpu {

namespace {

using renderer::gpu::Blit;
using renderer::gpu::Dither;
using renderer::gpu::Fill;
using renderer::gpu::Op;
using renderer::gpu::Pixel;
using renderer::gpu::Pixels;

// Ops are followed by square tiles of this many pixels a side: an op that
// draws into a tile counts as drawing over all of it.
constexpr std::int32_t TILE = 16;

std::int32_t tile_count(std::int32_t pixels) { return (std::max(pixels, 1) + TILE - 1) / TILE; }

bool empty(const renderer::ClipRect& area) { return area.right <= area.left || area.bottom <= area.top; }

}  // namespace

bool reads_under(const Blit& blit) {
    const bool blends = blit.rule == renderer::BlitRule::KEYED || blit.rule == renderer::BlitRule::GROUPED;
    return (blends && blit.table.has_value()) || blit.rule == renderer::BlitRule::OVER_OPAQUE ||
           blit.rule == renderer::BlitRule::OVER_BACKGROUND;
}

std::vector<UnderCopy> plan_under_copies(const std::vector<Op>& ops, std::int32_t width, std::int32_t height) {
    const std::int32_t columns = tile_count(width);
    const std::int32_t rows = tile_count(height);
    // Each tile holds the number of the last copy an op drew into it after;
    // copies count from 1.
    std::vector<std::size_t> drawn(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), 0);
    std::vector<UnderCopy> copies;

    // The tiles under `area`, cut to the target, each visited until `visit`
    // answers true; whether one did.
    const auto any_tile = [&](const renderer::ClipRect& area, const auto& visit) {
        if (empty(area)) {
            return false;
        }

        const std::int32_t left = std::clamp(area.left / TILE, 0, columns - 1);
        const std::int32_t right = std::clamp((area.right - 1) / TILE, 0, columns - 1);
        const std::int32_t top = std::clamp(area.top / TILE, 0, rows - 1);
        const std::int32_t bottom = std::clamp((area.bottom - 1) / TILE, 0, rows - 1);
        for (std::int32_t row = top; row <= bottom; ++row) {
            for (std::int32_t column = left; column <= right; ++column) {
                if (visit(drawn[(static_cast<std::size_t>(row) * static_cast<std::size_t>(columns)) +
                                static_cast<std::size_t>(column)])) {
                    return true;
                }
            }
        }

        return false;
    };
    const auto draw_into = [&](const renderer::ClipRect& area) {
        any_tile(area, [&](std::size_t& tile) {
            tile = copies.size();
            return false;
        });
    };

    for (std::size_t index = 0; index < ops.size(); ++index) {
        const Op& op = ops[index];
        if (const auto* run = std::get_if<Pixels>(&op)) {
            for (const Pixel& pixel : run->pixels) {
                draw_into({.left = pixel.x, .top = pixel.y, .right = pixel.x + 1, .bottom = pixel.y + 1});
            }

            continue;
        }

        const auto* blit = std::get_if<Blit>(&op);
        if (blit != nullptr && reads_under(*blit) && !empty(blit->area)) {
            const bool drawn_since = any_tile(blit->area, [&](std::size_t& tile) { return tile == copies.size(); });
            if (copies.empty() || drawn_since) {
                copies.push_back({.before = index, .areas = {}});
            }

            copies.back().areas.push_back(blit->area);
        }

        if (const auto* fill = std::get_if<Fill>(&op)) {
            draw_into(fill->area);
        } else if (blit != nullptr) {
            draw_into(blit->area);
        } else {
            draw_into(std::get<Dither>(op).area);
        }
    }

    return copies;
}

}  // namespace wh::gpu
