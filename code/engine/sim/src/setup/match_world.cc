// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/match_world.hh>

#include <wh/sim/setup/landscape_setup.hh>
#include <wh/sim/setup/participant_rules.hh>

namespace wh::sim::setup {

namespace {

// The local player of a recording played back.
constexpr std::int8_t PLAYBACK_LOCAL_PLAYER = 12;

// The block's only store.
void open_landscape_or_recording(SettingsBlock& settings) {
    if (settings.plays_recording != 0) {
        settings.local_player = PLAYBACK_LOCAL_PLAYER;
    }
}

// The landscape's own shape (the landscape's construction, fetched back): not
// shifted, its hotspot at 0, the landscape's mask.
CollisionShape landscape_own_shape() {
    CollisionShape shape;
    shape.landscape = true;
    return shape;
}

}  // namespace

std::expected<BuiltMatch, SetupStop> init_match_world(const SettingsBlock& launch, const LandFacts& land,
                                                      const GameData& data, const HostSwitches& host) {
    // The match's start gives the rules' legacy manager a legacy object
    // (logic version -2).
    if (Rules{launch.logic_version}.legacy_manager()) {
        return std::unexpected(
            SetupStop{.blocker = SetupBlocker::LEGACY_MANAGER, .detail = "logic version -2's legacy object"});
    }

    BuiltMatch built;
    built.settings = launch;
    open_landscape_or_recording(built.settings);

    MatchState& state = built.state;
    state.settings = settings_of(built.settings);
    MatchSetup& setup = state.setup;
    setup.has_display = host.has_display;
    setup.network = host.network;
    setup.recorded_over_network = host.recorded_over_network;
    apply_version_compat_flags(built.settings, setup);
    state.landscape = landscape_from_land(land);

    if (state.settings.pixel_bug) {
        state.landscape.built_mask = state.landscape.mask;
    }

    setup.has_border = land.border != 0;
    setup.map_width = land.width;
    setup.map_height = land.height;
    setup.water_bottom_percent = land.water_bottom_percent;
    setup.glyphs = data.glyphs;
    setup.shapes = data.shapes;
    setup.landscape_cuts = data.landscape_cuts;
    setup.target_images = data.target_images;
    setup.arrow_images = data.arrow_images;
    setup.shapes[LANDSCAPE_SHAPE] = landscape_own_shape();
    state.spawn_keys = spawn_keys_from_land(land.spawn_points);
    return built;
}

}  // namespace wh::sim::setup
