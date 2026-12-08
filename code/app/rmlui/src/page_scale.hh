// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/window.hh>

#include <optional>

namespace wh::rmlui {

// The pixels a dp takes on a frame of `size`, whatever the system's display
// scale. The pages are laid out for 1280 by 720 dp, and grow with the window
// so that it shows them as that size would, 2x at 2560 by 1440. A smaller
// window shows them at 1x and scrolls, so their text never shrinks. A
// `fixed` scale is taken instead, but never so big that the frame holds less
// than 640 by 480 dp, the least the pages fit in; that cap never goes below
// 1x.
[[nodiscard]] float page_scale(const sdl::PixelSize& size, std::optional<float> fixed);

}  // namespace wh::rmlui
