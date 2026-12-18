// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's drawing of the match's objects, each from its
// message-3 handler: the oil drum, the gravestone, the mine, the crate (and its
// off-screen pointer) and the fire. The entities among them are drawn at their
// place between steps, which their handler works out before drawing and puts
// back after; a scene holds that place.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/sim/state/crate_kind.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

struct OilDrumScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;        // its draw order among the objects (the handle registry's)
    std::int32_t push_damage = 0;   // oildrum1..4.spr by its share of the limit
    std::int32_t push_damage_limit = 0;
    bool drowned = false;
    std::int32_t frame_count = 0;   // its sprite turns with it
};

// An oil drum.
[[nodiscard]] std::expected<void, ObjectDrawError> draw_oil_drum(const OilDrumScene& drum, renderer::DrawList& list);

// A team's own gravestone picture (two a team: dry and drowned) and its size.
struct GravePicture {
    renderer::ImageId image{};
    std::int32_t width = 0;
    std::int32_t height = 0;
};

struct GravestoneScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;
    // The team's gravestone (from the team's record in the settings): 0 when it
    // brings its own picture.
    std::int32_t team_sprite = 0;
    std::int32_t spin = 0;         // positive flips the sprite
    bool has_drowned = false;
    std::int32_t sprite_spin = 0;  // the sprite's phase
    std::array<GravePicture, 2> pictures{};
};

// A gravestone, message RENDER.
void draw_gravestone(const GravestoneScene& grave, renderer::DrawList& list);

struct MineScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t angle = 0;
    std::int32_t spin = 0;         // ahead by the frame's fraction
    std::int32_t handle = 0;
    bool drowned = false;          // drawn upright
    bool halve_impulse = false;
    bool set_off = false;          // mineon.spr blinking four times a second
    std::int32_t fuse_ms = 0;
    bool dud = false;
    // Its launch's last word: non-negative with the scheme's placed mines' fuse
    // shows a resting fuse in whole seconds.
    std::int32_t launch_last = 0;
    std::int8_t placed_mine_fuse = 0;
    // A negative fuse is read from the match's mine registry (its second list)
    // at the mine's place there, when it has one.
    std::optional<std::int32_t> registry_fuse{};
    std::int32_t between_frames = 0;
    ObjectLabels labels{};
};

// A mine.
[[nodiscard]] std::expected<void, ObjectDrawError> draw_mine(const MineScene& mine, ObjectPictures& pictures,
                                                             renderer::DrawList& list);

// The fuse's text: "Dud", "?", whole seconds or seconds to two places.
[[nodiscard]] std::string mine_fuse_text(const MineScene& mine);

// Which target a mission's crate shows.
enum class CrateTarget : std::int32_t {
    PLAIN = 0,  // targets*.spr
    WORM = 1,   // targetw*.spr
};

struct CrateScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;
    // Wcrate*.spr, mcrate*.spr, targets*.spr or targetw*.spr, ucrate*.spr, or
    // donor.spr for a team's last worm's weapons.
    sim::CrateKind look = sim::CrateKind::NONE;
    sim::CrateState state{};  // none of its states until the crate sets one
    CrateTarget target = CrateTarget::PLAIN;            // a timed crate's
    bool ends_match = false;         // the *v.spr pictures
    // What it holds, 0 for unknown: its own, or the crate registry's (its first
    // list) while the contents are hidden until spied; and that weapon's name
    // (the weapon table's).
    ids::Weapon weapon = ids::Weapon::NONE;
    std::string_view weapon_name{};
    bool select_worm_flashes = false;
    std::int32_t sway = 0;           // the sprite's phase
    std::int32_t parachute_wait = 0;
    std::int32_t fuse_ms = 0;
    bool drowned = false;
    ObjectLabels labels{};
};

// The contents over a weapon or utility crate, the crate and its fuse.
[[nodiscard]] std::expected<void, ObjectDrawError> draw_crate(const CrateScene& crate, ObjectPictures& pictures,
                                                              renderer::DrawList& list);

// The crate's sprite and phase.
struct CrateSprite {
    std::uint32_t sprite = 0;
    std::int32_t phase = 0;

    friend constexpr bool operator==(const CrateSprite&, const CrateSprite&) = default;
};

[[nodiscard]] CrateSprite crate_sprite(const CrateScene& crate);

// The weapons whose name blinks over a crate; Select Worm by the match's flag.
[[nodiscard]] bool weapon_name_blinks(ids::Weapon weapon, bool select_worm_flashes);

struct CratePointerScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;
    bool counted = false;          // a mission's crate, always pointed at
    bool every_crate = false;
    math::Fixed view_x{};          // the view's centre
    math::Fixed view_y{};
    std::int32_t view_width = 0;
    std::int32_t view_height = 0;
    std::int32_t logic_version = 0;  // the distance's
    std::int32_t background = 0;
    std::int32_t border = 0;
};

// A crate past the view's edge, less 128 pixels, is pointed at from that edge
// (cmarker.spr) with its distance in tens of pixels.
[[nodiscard]] std::expected<void, ObjectDrawError> draw_crate_pointer(const CratePointerScene& crate,
                                                                      ObjectPictures& pictures,
                                                                      renderer::DrawList& list);

struct FireScene {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t heat = 0;         // petrol1..6.spr as it cools
    std::int32_t flicker = 0;
    math::Fixed jitter_x{};
    math::Fixed jitter_y{};
    bool blown = false;            // petrol-4..1.spr by its speed, turned to its way
    std::int32_t key = 0;          // its place among the fires
    math::Fixed wind{};
    math::Fixed gravity{};
    std::int32_t between_frames = 0;
};

// Where a fire is drawn for its frame's `between_frames`, in 16.16: its place
// ahead by its speed and the wind (or twice the gravity), slowed and settled,
// and a resting fire's jitter eased toward it.
struct FirePlace {
    math::Fixed x{};
    math::Fixed y{};
};

[[nodiscard]] FirePlace fire_place(const FireScene& fire);

// What a blown fire keeps between frames: the way it last flew.
struct FireLook {
    std::int32_t angle = 0;
};

// A fire, message RENDER.
void draw_fire(const FireScene& fire, FireLook& look, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
