// SPDX-License-Identifier: GPL-3.0-or-later
// A step of a match's loading as WA.exe counts them for its loading screen:
// the loaders call it once for each part they are done with, where WA.exe's
// loaders count one.
#pragma once

#include <functional>

namespace wh::assets {

// None for a loader whose steps nobody counts.
using LoadStep = std::function<void()>;

}  // namespace wh::assets
