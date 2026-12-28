// SPDX-License-Identifier: GPL-3.0-or-later
// The rows of a uniform block that the palette shaders share: the palette's
// colours and the drop shadow.
#pragma once

#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/palette/palette.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>

namespace wh::gpu {

// present.hlsl's and resolve.hlsl's uniform blocks, as std140 and HLSL both
// lay them out: rows of four words.
inline constexpr std::size_t COLOURS_A_ROW = 4;
inline constexpr std::size_t PALETTE_ROWS = std::tuple_size_v<renderer::Palette> / COLOURS_A_ROW;
static_assert(PALETTE_ROWS * COLOURS_A_ROW == std::tuple_size_v<renderer::Palette>);

using PaletteRows = std::array<std::array<std::uint32_t, COLOURS_A_ROW>, PALETTE_ROWS>;

[[nodiscard]] PaletteRows palette_rows(const renderer::Palette& palette);

// The drop shadow's row: how far right and down it falls, the 256ths of a
// colour it keeps, and that there is one. All zero without a shadow.
[[nodiscard]] std::array<std::int32_t, 4> shadow_row(const std::optional<renderer::gpu::DropShadow>& shadow);

}  // namespace wh::gpu
