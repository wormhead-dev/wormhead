// SPDX-License-Identifier: GPL-3.0-or-later
// Values fixed when the match is set up that the simulation reads but the
// stream does not carry: the match's data fields outside the serialized regions,
// and what the game data gives the simulation (the collision shapes, the
// animation timings, the weapons). The instant replay does not need them
// because they never change. Each is added with the first port that reads it.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/weapon_def.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim {

// How the worms are placed: by hand, the scheme's choice for any byte above 0
// (kept as it is); on the spawn keys; or on them even when there are too few,
// when a team has no player. It is read by its sign.
enum class PlacementRule : std::int32_t {
    SPAWN_KEYS_ONLY = -1,
    SPAWN_KEYS = 0,
    BY_HAND = 1,
};

// How one sprite animates: its value moves by
// speed * delta / divisor a frame, and while wraps is clear the
// animation stops at the end of its sequence.
struct GlyphTiming {
    std::int32_t speed = 0;
    std::int32_t wraps = 0;
    std::int32_t divisor = 0;

    friend bool operator==(const GlyphTiming&, const GlyphTiming&) = default;
};

// Sprites are numbered 1..0x3FF; the timing of an unloaded one is empty.
inline constexpr std::size_t GLYPH_COUNT = 0x400;

// The glyph numbers the checksum hashes (the checksum step-
// Decision): WA.exe's own, a pre-33 recording's log of checksums instead, or
// those of 3.6.22..3.6.25.
enum class ChecksumGlyphs : std::int8_t {
    CURRENT = -1,
    LOGGED = 0,
    WA_3_6_22 = 1,
};

// One collision shape: a one-bit mask with its
// hotspot. Entity shapes are cut from masks.img and the aim-arrow
// sprites; the landscape's shape has no mask of its own and tests the
// landscape's collision mask.
struct CollisionShape {
    bool landscape = false;
    std::int32_t hot_x = 0;
    std::int32_t hot_y = 0;
    CollisionMask mask;  // rows of 4-byte-aligned bits, LSB first

    friend bool operator==(const CollisionShape&, const CollisionShape&) = default;
};

// The bytes of the copy of the Sheep's definition the match's data keeps: from
// its parameter to 0x1C bytes before its end, copied as 0x5E four-byte words.
inline constexpr std::size_t SHEEP_COPY_SIZE = 0x178;

// The shapes by entity subtype, 1..41.
inline constexpr std::size_t SHAPE_COUNT = 42;
inline constexpr std::size_t LANDSCAPE_SHAPE = 1;

// The shapes some weapons cut out of the landscape, by type 1..15.
inline constexpr std::size_t LANDSCAPE_CUT_COUNT = 16;

// The cursor's target images by handle (the stop sign, then the short and
// the long girder at nine angles).
inline constexpr std::size_t TARGET_IMAGE_COUNT = 19;
// The aim-arrow pictures arrow00.img..arrow31.img, one for each 32nd of
// a turn.
inline constexpr std::size_t ARROW_IMAGE_COUNT = 32;

// Where each of a table of pictures is not 0. Held apart, so a MatchSetup
// stays small enough to pass by value.
using ImageMasks = std::vector<std::optional<CollisionMask>>;

struct MatchSetup {
    math::Fixed map_left;  // The decor wraps 128 px outside it
    math::Fixed map_right;
    math::Fixed map_top;
    std::int32_t map_width = 0;  // in pixels
    // How far from the map's middle, in pixels, a projectile may
    // fly before it is gone.
    std::int32_t side_limit = 0;
    // How far above the map's top, in pixels, a rain of projectiles
    // starts, and how far its shots' starts lean: the map's height, and from
    // logic version 51 696 pixels.
    std::int32_t rain_height = 0;
    // How the worms are placed, from SettingsBlock::worm_placement: by hand
    // each waits above the map; the setup's last pass makes it SPAWN_KEYS_ONLY when
    // a team has no player, and the object seeding hands the others over to the
    // players when the keys are too few.
    PlacementRule worm_placement = PlacementRule::SPAWN_KEYS;
    // Land.dat's border flag, set too when the scheme gives the map
    // an indestructible border.
    bool has_border = false;
    // The share of the map's height under the water, in percent
    // (land.dat's); the setup's last pass places the water from it.
    std::uint32_t water_bottom_percent = 0;
    // The map's height in pixels (the art's).
    std::int32_t map_height = 0;
    // SettingsBlock::control_rules, less one for some older peers.
    // Several worm rules switch on it: it is 0 for the plain rules, and
    // from 5, 7, 9 and 10 the worm keeps control in more states.
    std::uint8_t control_rules = 0;
    // Set for some older peers; a worm that has taken damage still
    // picks crates up after its turn.
    std::uint8_t pickups_after_damage = 0;
    std::array<std::optional<GlyphTiming>, GLYPH_COUNT> glyphs{};
    std::array<std::optional<CollisionShape>, SHAPE_COUNT> shapes{};
    // The landscape's cut shapes, each with a clear border of 5 pixels.
    std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> landscape_cuts{};
    // Where each target image is not 0; a girder fits, and lands, by its
    // handle's.
    ImageMasks target_images = ImageMasks(TARGET_IMAGE_COUNT);
    // The aim-arrow pictures, whole; a Longbow arrow that sticks lands its
    // direction's as landscape.
    ImageMasks arrow_images = ImageMasks(ARROW_IMAGE_COUNT);
    std::array<WeaponDef, WEAPON_COUNT> weapons{};
    // The Sheep's definition from its parameter to its second shot's end, its
    // first shot hitting layers 126 and not detonating; launches projectiles
    // with it.
    std::array<std::uint8_t, SHEEP_COPY_SIZE> sheep_copy{};
    // The match is drawn. Without a display, a played recording whose
    // physics settles ends the round.
    bool has_display = false;
    // The match has the network's event sink (HostSwitches::network).
    bool network = false;
    // HostSwitches::recorded_over_network.
    std::optional<bool> recorded_over_network{};
    // The logic version the weapon rules follow.
    std::int32_t weapon_rules_version = 0;
    // The player this machine plays, for the engine's counts of the
    // teams in play.
    std::int32_t local_player = 0;
    // A shuffled worm order may draw a worm past the team's count.
    std::uint8_t loose_worm_order = 0;
    // Rules that follow the oldest build in the match
    // (it and its neighbours). Here: the standings sort by eight times
    // the health.
    std::uint8_t standings_weigh_health = 0;
    // Earthquakes and rains of projectiles are announced.
    std::uint8_t announce_events = 0;
    // A team losing several shots at once hears a plural line,
    // which does not clear the line queue.
    std::uint8_t plural_speech = 0;
    // A team whose name starts with '!' speaks as any other.
    std::uint8_t plain_team_names = 0;
    // The Select Worm counts among the super weapons (set for
    // some older peers).
    std::uint8_t select_worm_super = 0;

    // The rest of what the participants' traits takes from the oldest
    // participant (setup/participant_rules.hh). Each is named after its
    // readers, which wh-sim has not ported yet. Here: per participant, its
    // build is 57..72; turns such a peer's packets into message PLAYER_QUITS.
    std::array<std::uint8_t, 13> participant_builds_57_to_72{};
    // A checksum mismatch is not resynced (the resync,
    // command 43).
    std::uint8_t no_checksum_resync = 0;
    // The glyph numbers the checksum hashes.
    ChecksumGlyphs checksum_glyph_mode = ChecksumGlyphs::LOGGED;
    // The engine's step notifies the turn control every step.
    std::uint8_t step_notifies_turn = 0;
    // The match's command dispatch checks the sizes of commands 15 and 112.
    std::uint8_t checks_command_sizes = 0;
    // The Aqua Sheep (or the Super Sheep, SettingsBlock::withholds_super_sheep)
    // is not available.
    std::uint8_t withholds_a_sheep = 0;
    // The scatter's frame mirrors its spread.
    std::uint8_t mirrored_scatter = 0;
    // Below logic 259, a team object's flag is kept and takes 1, 1
    // for two of its values.
    std::uint8_t team_state_rule = 0;
    // A cluster drop leaves the physics countdown alone.
    std::uint8_t cluster_drop_keeps_countdown = 0;
    // Which of the nine sets of reaction texts the teams
    // use.
    std::uint8_t message_set = 0;
    // The string table cache's flag: the reaction marks of a team named with
    // '!' leave out their optional parts (code 6 in the participant's message).
    std::uint8_t short_reaction_marks = 0;
    // Per participant, the one peer below build
    // 583.
    std::array<std::uint8_t, 13> participant_below_build_583{};
    // How the frame snapshot lays its
    // snapshot out: a rule and the oldest participants' build family.
    std::uint8_t snapshot_rule = 0;
    std::uint8_t snapshot_layout = 0;
    // The pre-33 checksum log's count, -1 before the first.
    std::int32_t checksum_log_count = 0;
    // By team, from team 1: its speech bank, as the match's teams and scheme
    // setup left it once it looked for the bank's folder, is "Russian" (past
    // the settings block wh-sim models). From logic version 35 its crate
    // pickups queue the chime and the line. wh::match_setup::set_up_match sets
    // it from the game's folders.
    std::array<bool, 6> russian_speech{};

    friend bool operator==(const MatchSetup&, const MatchSetup&) = default;
};

// A weapon kind's definition.
[[nodiscard]] inline const WeaponDef& weapon_def(const MatchSetup& setup, Weapon weapon) {
    return setup.weapons[static_cast<std::size_t>(weapon)];
}

[[nodiscard]] inline WeaponDef& weapon_def(MatchSetup& setup, Weapon weapon) {
    return setup.weapons[static_cast<std::size_t>(weapon)];
}

// Whether the match is played over a network or, in playback, was. WA.exe's
// recordings don't say so, and it takes one of two `players` or more for an
// online match's.
[[nodiscard]] constexpr bool over_network(const MatchSetup& setup, bool plays_recording, std::uint8_t players) {
    return plays_recording ? setup.recorded_over_network.value_or(players > 1) : setup.network;
}

}  // namespace wh::sim
