// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace wh::rmlui {

// Where an element of a page lies on the screen, in whole pixels from the
// screen's top left: each of its edges at the pixel nearest it.
struct PageBox {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;

    friend bool operator==(const PageBox&, const PageBox&) = default;
};

}  // namespace wh::rmlui
