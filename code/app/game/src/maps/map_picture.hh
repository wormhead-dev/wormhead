// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/replays/replay_map.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace wh::game {

// The picture of the land `land_dat` holds, as WA.exe writes data\land.dat;
// none when it doesn't read.
[[nodiscard]] std::optional<MapPicture> map_picture(std::span<const std::uint8_t> land_dat);

}  // namespace wh::game
