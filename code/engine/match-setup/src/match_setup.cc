// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/match_setup.hh>

#include <wh/assets/landgen/random_terrain.hh>
#include <wh/match_setup/team_speech.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/setup/finalize.hh>
#include <wh/sim/setup/land_limits.hh>
#include <wh/sim/setup/match_objects.hh>
#include <wh/sim/setup/match_world.hh>
#include <wh/sim/setup/prepare_settings.hh>
#include <wh/sim/setup/settings_finish.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <cstdint>
#include <memory>
#include <utility>
#include <variant>

namespace wh::match_setup {

namespace {

namespace setup = sim::setup;

constexpr std::uint8_t SEEDED_SETTINGS_LOW_BYTE = 0xF8;

constexpr setup::SetupStop NAMED_MAP_MISSING{.blocker = setup::SetupBlocker::NAMED_MAP,
                                             .detail = "the named map's picture does not open"};

setup::SetupStop game_data_stop(GameDataError error) {
    switch (error) {
    case GameDataError::ARCHIVE_MISSING:
        return {.blocker = setup::SetupBlocker::UNPORTED, .detail = "a Gfx, water or theme archive does not open"};
    case GameDataError::SPRITE_UNREADABLE:
        return {.blocker = setup::SetupBlocker::UNPORTED, .detail = "a sprite the match registers does not read"};
    case GameDataError::TARGETS_UNREADABLE:
        return {.blocker = setup::SetupBlocker::UNPORTED, .detail = "stopsign.img or a girder picture does not read"};
    default:
        return {.blocker = setup::SetupBlocker::UNPORTED, .detail = "masks.img or an aim arrow does not read"};
    }
}

// S1 to S2 with the world on the heap: the caller's frame holds no match
// state.
std::expected<std::unique_ptr<setup::BuiltMatch>, setup::SetupStop> world_on_heap(const setup::PreMatch& launched,
                                                                                  const setup::LandFacts& land,
                                                                                  const setup::GameData& data,
                                                                                  const setup::HostSwitches& host) {
    auto world = setup::init_match_world(launched.settings, land, data, host);
    if (!world) {
        return std::unexpected(world.error());
    }

    return std::make_unique<setup::BuiltMatch>(std::move(*world));
}

// The land of `request`'s map, with what the replay reader stores in
// `prepared` on the way.
std::expected<BuiltLand, setup::SetupStop> land_of(const sim::setup::MatchRequest& request,
                                                   const assets::LandSource& source,
                                                   const filesystem::GameFolder& folder, setup::PreMatch& prepared) {
    // Before a map of kind -1 to -4 WA.exe sets the rolling seed to the
    // descriptor's seed, whatever the pre-match left there. A seeded map is
    // rolled from it, and WA.exe keeps its settings argument's low byte on the
    // way there.
    assets::LandSource land_source = source;
    if (auto* seeded = std::get_if<assets::SeededMap>(&land_source)) {
        seeded->rolling_seed = prepared.settings.map_seed;
        seeded->logic_version = prepared.settings.logic_version;
        prepared.rolling_seed = assets::seeded_terrain(*seeded).rolling_seed;
        prepared.settings.map_flag = SEEDED_SETTINGS_LOW_BYTE;
    }

    // A named map's picture is the map library's file, built from that seed,
    // which it rolls once; the replay reader keeps the cavern test's result in
    // the same byte.
    if (auto* named = std::get_if<assets::NamedMap>(&land_source)) {
        auto read = read_named_map(folder, named->name, prepared.settings.map_seed);
        if (!read) {
            return std::unexpected(NAMED_MAP_MISSING);
        }

        *named = std::move(*read);
        prepared.rolling_seed = assets::roll_seed(named->rolling_seed);
        prepared.settings.map_flag = assets::named_map_cavern(named->name) ? 1 : 0;
    }

    return build_land(land_source, setup::land_limits(request, prepared), folder);
}

}  // namespace

std::expected<BuiltLand, sim::setup::SetupStop> set_up_land(const sim::setup::MatchRequest& request,
                                                            const assets::LandSource& source,
                                                            const filesystem::GameFolder& folder) {
    auto prepared = setup::prepare_settings(request);
    if (!prepared) {
        return std::unexpected(prepared.error());
    }

    return land_of(request, source, folder, *prepared);
}

std::expected<SetUpMatch, sim::setup::SetupStop> set_up_match(const sim::setup::MatchRequest& request,
                                                              const assets::LandSource& source,
                                                              const filesystem::GameFolder& folder, GfxArchive archive,
                                                              SetupTrace* trace) {
    // A constructed request's rule state is checked before the setup builds
    // anything; valid rules are applied after WA's setup below.
    if (request.wormhead_rules) {
        if (const auto stop = unplayable_wormhead_rules(*request.wormhead_rules)) {
            return std::unexpected(*stop);
        }
    }

    auto prepared = setup::prepare_settings(request);
    if (!prepared) {
        return std::unexpected(prepared.error());
    }

    if (trace != nullptr) {
        trace->prepared = std::make_unique<const setup::PreMatch>(*prepared);
    }

    auto land = land_of(request, source, folder, *prepared);
    if (!land) {
        return std::unexpected(land.error());
    }

    if (trace != nullptr) {
        trace->land = std::make_unique<const BuiltLand>(*land);
    }

    setup::finish_settings(
        land->map.value_or(setup::MapChoice{.indestructible_border = prepared->settings.indestructible_border != 0}),
        *prepared);

    if (trace != nullptr) {
        trace->launched = std::make_unique<const setup::PreMatch>(*prepared);
    }

    const auto data = load_game_data(folder, archive, land->read.level_directory, prepared->settings.logic_version);
    if (!data) {
        return std::unexpected(game_data_stop(data.error()));
    }

    auto world = world_on_heap(*prepared, land->read.facts, *data, request.host);
    if (!world) {
        return std::unexpected(world.error());
    }

    setup::BuiltMatch& built = **world;

    if (trace != nullptr) {
        trace->world = std::make_unique<const setup::BuiltMatch>(built);
    }

    setup::finalize_match_data(built);

    if (trace != nullptr) {
        trace->finalized = std::make_unique<const setup::BuiltMatch>(built);
    }

    if (const auto constructed = setup::construct_objects(built); !constructed) {
        return std::unexpected(constructed.error());
    }

    built.state.setup.russian_speech = russian_speech(request, folder);
    // WORMHEAD's own rules are applied after WA's setup has run at its logic
    // version: the setup itself stays WA's, then the match moves to WORMHEAD's
    // logic version and keeps its rules for the first frame and the checksum.
    if (request.wormhead_rules && sim::any_rule(*request.wormhead_rules)) {
        built.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
        built.state.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
        built.state.wormhead_rules = *request.wormhead_rules;
    }

    const std::uint32_t checksum = sim::match_checksum(built.state);
    return SetUpMatch{.built = std::move(*world), .start_checksum = checksum, .land_dat = std::move(land->land_dat)};
}

}  // namespace wh::match_setup
