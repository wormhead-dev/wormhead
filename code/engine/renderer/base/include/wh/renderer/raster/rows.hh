// SPDX-License-Identifier: GPL-3.0-or-later
// Whole-row pixel work shared by the blitters: the keyed copy that WA.exe's
// sprite and landscape blits do a pixel at a time, here eight source bytes at a
// time.
#pragma once

#include <cstdint>
#include <span>

namespace wh::renderer {

// Each non-zero source byte over the target's byte at the same place; a zero
// leaves the target's. The spans are the same length.
void key_row(std::span<const std::uint8_t> source, std::span<std::uint8_t> target);

}  // namespace wh::renderer
