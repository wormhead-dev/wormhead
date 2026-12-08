// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::SortKey -- the depth key every WA.exe render record carries at
// +4. The drain sorts by it ascending and draws from the last record to the
// first, so the largest key is drawn first, furthest back.
#pragma once

#include <cstdint>
#include <utility>

namespace wh::renderer {

enum class SortKey : std::int32_t {
};

// A's key minus b's, as a 32-bit subtract computes it. The difference wraps, so
// two keys more than 2^31 apart compare the wrong way round, as they do in
// WA.exe.
[[nodiscard]] constexpr std::int32_t compare_keys(SortKey a, SortKey b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(std::to_underlying(a)) -
                                     static_cast<std::uint32_t>(std::to_underlying(b)));
}

}  // namespace wh::renderer
