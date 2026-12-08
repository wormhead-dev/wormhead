// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of the match's objects from a wh-sim
// match: what the oil drum's, the gravestone's and the mine's drawings take
// from the object's state, the match's handle registry and the settings block,
// and from the place the object is drawn at (`drawn`: its entity block as the
// draw-time advance leaves it, wh::sim::LookAhead). What the display, the
// player's keys and the team's pictures decide comes in apart.
#pragma once

#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/objects/objects.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/gravestone.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/oil_drum.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace wh::renderer::match_view {

// The labels' switches the player's keys flip, not the match.
struct LabelSwitches {
    // The worms' tags left off, cycled by a key from 1
    std::int32_t tags_left_off = 1;
    // Toggled by a key, from the frontend's InfoTransparency: the tags drawn
    // through the second blend table.
    bool tags_see_through = false;
    // Every crate's contents shown, as the match's flag shows them; the match's
    // own (the Crate Spy) MatchView keeps from wh-sim's events.
    bool contents_shown = false;
};

// The handle an object's records sort by (draw_handle over the match's
// registry).
[[nodiscard]] std::int32_t object_handle(const sim::MatchState& match, std::int32_t handle_slot);

// What the labels over objects read.
[[nodiscard]] ObjectLabels object_labels(const sim::MatchState& match, const sim::SettingsBlock& settings,
                                         const HudLook& look, const LabelSwitches& switches);

// What an oil drum's drawing reads.
[[nodiscard]] OilDrumScene oil_drum_scene(const sim::MatchState& match, const sim::OilDrum& drum,
                                          const sim::EntityBlock& drawn, const HudLook& look);

// The team's own gravestone sprite (its roster record's, the gravestone picked
// plus one): 0 when the team brings its own picture.
[[nodiscard]] std::int32_t team_grave_sprite(const sim::SettingsBlock& settings, std::int32_t team);

// What a gravestone's drawing reads; `pictures` are the team's own.
[[nodiscard]] GravestoneScene gravestone_scene(const sim::MatchState& match, const sim::Gravestone& grave,
                                               const sim::EntityBlock& drawn, const sim::SettingsBlock& settings,
                                               const std::array<GravePicture, 2>& pictures);

// What a mine's drawing reads. `registry_fuse` is the fuse the match's mine
// registry (the drawing's copy) holds at the mine's place.
[[nodiscard]] MineScene mine_scene(const sim::MatchState& match, const sim::Mine& mine, const sim::EntityBlock& drawn,
                                   const sim::SettingsBlock& settings, const HudLook& look, const ObjectLabels& labels,
                                   std::optional<std::int32_t> registry_fuse);

// The crate's sway (the view's own): its step at each display tick (message PRESENTATION):
// 1310 while it parachutes or sinks, while it falls 655 for a donor card and
// 2621 for the rest; 0 in the other states.
[[nodiscard]] std::int32_t crate_sway_step(const sim::Crate& crate);

// Whether a crate's new state starts its sway again: entering the parachute,
// sinking, blowing up or falling.
[[nodiscard]] bool crate_sway_restarts(sim::CrateState state);

// What a crate's drawing reads. A crate whose contents are hidden reads its
// weapon from the match's crate registry, which is not kept yet: it shows
// "???". `weapon_names` are the weapons' names by kind (the weapon table's);
// `sway` is the view's.
[[nodiscard]] CrateScene crate_scene(const sim::MatchState& match, const sim::Crate& crate,
                                     const sim::EntityBlock& drawn, const ObjectLabels& labels,
                                     std::span<const std::string_view> weapon_names, std::int32_t sway);

// What a crate's off-screen pointer reads: the camera's centre and the
// display's size.
[[nodiscard]] CratePointerScene crate_pointer_scene(const sim::MatchState& match, const sim::Crate& crate,
                                                    const sim::EntityBlock& drawn, const HudLook& look,
                                                    const renderer::Camera& camera);

// What a fire's drawing reads.
[[nodiscard]] FireScene fire_scene(const sim::MatchState& match, const sim::Fire& fire, const HudLook& look);

}  // namespace wh::renderer::match_view
