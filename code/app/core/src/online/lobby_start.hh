// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>

#include <cstdint>
#include <string_view>

namespace wh::app {

// The built-in scheme WA.exe's host screen opens its lobby on.
inline constexpr std::int32_t INTERMEDIATE_SCHEME = 2;
// The oldest logic version that plays a map of the map library: WA.exe gives -7
// for a named map, which every version takes.
inline constexpr std::int32_t NAMED_MAP_OLDEST_VERSION = -7;

// The map library's map `name` as the host's lobby plays it: sent by its
// name, a cavern or not by its name, for every version.
[[nodiscard]] protocol::lobby::HostedMap hosted_library_map(std::string_view name);

// The lobby as WA.exe's host screen opens it: on the built-in Intermediate
// of `schemes`, and the image landscape of the map library that `pick`
// chooses, a cavern or not by its name.
[[nodiscard]] protocol::lobby::HostOptions lobby_start(const protocol::lobby::SchemeSource& schemes,
                                                       std::uint32_t pick);

}  // namespace wh::app
