// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/lobby_start.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/protocol/lobby/messages.hh>

#include <cstdint>
#include <string_view>

namespace wh::app {

namespace lobby = protocol::lobby;

lobby::HostedMap hosted_library_map(std::string_view name) {
    return lobby::HostedMap{.named = lobby::named_map(name, assets::named_map_cavern(name)),
                            .file = {},
                            .oldest_version = NAMED_MAP_OLDEST_VERSION,
                            .fallback = {}};
}

lobby::HostOptions lobby_start(const lobby::SchemeSource& schemes, std::uint32_t pick) {
    lobby::HostOptions options;
    if (const auto body = schemes.builtin(INTERMEDIATE_SCHEME)) {
        options.scheme.builtin = INTERMEDIATE_SCHEME;
        options.scheme.body = *body;
    }

    const auto landscapes = assets::image_landscapes();
    options.map = hosted_library_map(landscapes[pick % landscapes.size()].name);
    return options;
}

}  // namespace wh::app
