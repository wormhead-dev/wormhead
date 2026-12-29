// SPDX-License-Identifier: GPL-3.0-or-later
#include <palette_rows.hh>

#include <packing.hh>

#include <algorithm>

namespace wh::gpu {

PaletteRows palette_rows(const renderer::Palette& palette) {
    PaletteRows rows{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        rows.at(index / COLOURS_A_ROW).at(index % COLOURS_A_ROW) = packed_rgb(palette[index]);
    }

    return rows;
}

std::array<std::int32_t, 4> shadow_row(const std::optional<renderer::gpu::DropShadow>& shadow) {
    if (!shadow) {
        return {};
    }

    return {shadow->right, shadow->down, static_cast<std::int32_t>(std::min(shadow->kept, WHOLE_COLOUR)), 1};
}

}  // namespace wh::gpu
