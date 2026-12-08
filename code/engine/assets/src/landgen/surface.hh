// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's surface: the theme's texture over the filled shape
// and the grass along its tops and undersides. Private to wh-assets.
#pragma once

#include <landgen/generator.hh>

#include <cstdint>

namespace wh::assets::landgen {

// The texture's rows as the game reads them: 256 bytes apart from its first
// pixel, whatever its own stride.
inline constexpr std::int32_t TEXTURE_PERIOD = 256;

// Whether text.img holds every byte the texture pass reads.
[[nodiscard]] bool texture_readable(const Image& texture);

// Each art pixel that is not 0 takes the texture's byte at row y mod 256,
// column x mod 256, in runs of 256 columns of which only whole groups of 8
// are copied.
void apply_texture(Generator& generator);

// grass.img's left 64 columns are the tops' edge, the next 64 the
// undersides'. Each art column, scanned upward run by run of land, gets
// the top edge over the upper half of the run and the underside's over the
// lower half, transparent where the edge's column has nothing yet. An
// `edge` below -1 (maps of terrain versions -1 and -2) keeps the edges
// where grass.img has them; otherwise they are moved to its top and bottom.
void apply_grass(Generator& generator, std::int32_t edge);

}  // namespace wh::assets::landgen
