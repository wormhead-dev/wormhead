// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/replay_map.hh>

#include <wh/assets/maps/map.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace wh::match_setup {

namespace {

namespace setup = sim::setup;

constexpr std::size_t NAME_OFFSET = 8;
constexpr std::size_t NAME_CAPACITY = 0x21;  // the game refuses a name of 33 bytes or more

std::optional<std::uint32_t> dword_at(std::span<const std::uint8_t> bytes, std::size_t offset) {
    if (bytes.size() < offset + 4) {
        return std::nullopt;
    }

    std::uint32_t value = 0;

    for (std::size_t byte = 0; byte < 4; ++byte) {
        value |= static_cast<std::uint32_t>(bytes[offset + byte]) << (8 * byte);
    }

    return value;
}

std::expected<sim::MapKind, setup::SetupStop> kind_of(std::span<const std::uint8_t> descriptor) {
    const auto kind = dword_at(descriptor, 0);
    if (!kind) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED,
                                                .detail = "a map descriptor shorter than its kind"});
    }

    return static_cast<sim::MapKind>(static_cast<std::int32_t>(*kind));
}

constexpr setup::SetupStop SHORT_DESCRIPTOR{.blocker = setup::SetupBlocker::UNPORTED,
                                            .detail = "a map descriptor shorter than its seed"};

}  // namespace

std::expected<setup::MatchRequest::MapRequest, setup::SetupStop> map_request(std::span<const std::uint8_t> descriptor) {
    const auto kind = kind_of(descriptor);
    if (!kind) {
        return std::unexpected(kind.error());
    }

    setup::MatchRequest::MapRequest map;
    map.descriptor_kind = *kind;

    if (sim::theme_file(*kind)) {
        return map;
    }

    const auto seed = dword_at(descriptor, 4);
    if (!seed) {
        return std::unexpected(SHORT_DESCRIPTOR);
    }

    map.seed = *seed;

    if (*kind == sim::MapKind::NAMED) {
        const auto name = descriptor.subspan(NAME_OFFSET);
        if (name.size() >= NAME_CAPACITY) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::NAMED_MAP,
                                                    .detail = "a map name of 33 bytes or more"});
        }

        map.name.assign(name.begin(), name.end());
    } else if (sim::numbered_map(*kind)) {
        const auto number = dword_at(descriptor, NAME_OFFSET);
        if (!number) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::NAMED_MAP,
                                                    .detail = "a map descriptor shorter than its number"});
        }

        map.number = static_cast<std::int32_t>(*number);
    }

    return map;
}

std::expected<assets::LandSource, setup::SetupStop> land_source(std::span<const std::uint8_t> descriptor) {
    const auto kind = kind_of(descriptor);
    if (!kind) {
        return std::unexpected(kind.error());
    }

    if (sim::theme_file(*kind)) {
        // The game writes the theme to data/playback.thm; a theme it then
        // refuses to load stops the setup.
        auto thm = assets::read_thm(descriptor);
        if (!thm) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::REFUSED_BY_WA,
                                                    .detail = "WA.exe refuses the replay's theme file"});
        }

        return assets::LandSource{std::move(*thm)};
    }

    if (*kind == sim::MapKind::SEEDED) {
        return assets::LandSource{assets::SeededMap{}};  // the setup gives it the descriptor's seed
    }

    if (*kind == sim::MapKind::NAMED) {
        // The name up to its terminator; the setup reads its
        // picture and gives it the descriptor's seed.
        auto request = map_request(descriptor);
        if (!request) {
            return std::unexpected(request.error());
        }

        std::string name;
        for (const std::uint8_t byte : request->name) {
            if (byte == 0) {
                break;
            }

            name += static_cast<char>(byte);
        }

        return assets::LandSource{assets::NamedMap{.name = std::move(name), .picture = {}, .rolling_seed = 0}};
    }

    if (sim::numbered_map(*kind)) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::NAMED_MAP,
                                                .detail = "a mission's or training's map (map library slots 4, 5)"});
    }

    return std::unexpected(
        setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED, .detail = "a map descriptor kind of 0 or below -4"});
}

}  // namespace wh::match_setup
