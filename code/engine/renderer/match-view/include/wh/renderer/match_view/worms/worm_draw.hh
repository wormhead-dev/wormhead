// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's worm drawing, the sprites of its message-3
// handler: the body (its sprite chosen as the game chooses it), the jet pack's
// flames, the cloud a locked position shows and the arrow over the worm whose
// turn it is, each pushing its records into a frame's draw list in WA.exe's
// order.
//
// Each reads a WormScene: the worm's fields and the few of the match's it
// needs; the caller gathers them.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/sim/state/worm_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace wh::renderer::match_view {

// The match's handle registry has 1024 slots.
inline constexpr std::size_t HANDLE_SLOTS = 1024;

// The handle a worm's records sort by (worked out in each drawing): its own
// handle while it holds a slot of the registry (handle_to_slot), otherwise the
// registry's capacity when it is above 0x100, else its next handle.
[[nodiscard]] std::int32_t draw_handle(std::int32_t handle_slot,
                                       std::span<const std::uint32_t, HANDLE_SLOTS> handle_to_slot,
                                       std::uint32_t capacity, std::uint32_t next_handle);

struct WormScene {
    sim::WormState state = sim::WormState::IDLE;
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t angle = 0;          // 0x10000 to a turn
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t roll_factor = 0;     // how much its speed spins it; 0 for no roll
    std::int32_t team_colour = 0;     // its team's colour (and voice)
    bool poisoned = false;            // drawn sick
    std::int32_t handle = 0;          // draw_handle() of the worm's handle
    std::int32_t teleport_progress = 0;
    std::int32_t facing = 0;             // -1 left, 1 right
    sim::SlopeStance slope_direction = sim::SlopeStance::LEVEL;
    sim::PositionLock lock_state = sim::PositionLock::OFF;
    std::int32_t lock_progress = 0;
    math::Fixed lock_x{};
    math::Fixed lock_y{};
    std::uint32_t walk_phase = 0;
    math::Fixed walk_start_x{};
    std::int32_t jet_pack_lean = 0;
    std::int32_t thrust_x = 0;           // the flames' sizes
    std::int32_t thrust_y = 0;
    std::int32_t aim_angle = 0;
    std::int32_t walk_direction = 0;
    // The body's animation: its glyph and value, as the animation gives them.
    std::int32_t animation_glyph = 0;
    std::int32_t animation_value = 0;
    // The arrow over the worm (not in the stream): its height factor, 0 for no
    // arrow, and what it eases toward.
    std::int32_t arrow_factor = 0;
    std::int32_t arrow_target = 0;

    // Its turn (its turn is on, and ending), a held charge and the jet pack's
    // fuel (16.16).
    bool has_turn = false;
    bool turn_ending = false;
    bool charge_held = false;
    std::int32_t jet_pack_fuel = 0;
    // The damage figure: showing and how far it has risen.
    bool damage_showing = false;
    std::int32_t damage_progress = 0;
    // Its texts as drawn: its name, its team's, its health and the damage
    // figure.
    std::string_view name{};
    std::string_view team_name{};
    std::string_view health{};
    std::string_view damage{};
    // The tags' height factor, 0 for no tags (not in the stream), and what it
    // eases toward.
    std::int32_t tag_factor = 0;
    std::int32_t tag_target = 0;

    // The match's for the tags: the map's sides and top; the tags' background,
    // border and a sick worm's border; tags see-through, how many of them are
    // left off (from 1 the team's name, from 2 the name, from 3 the health) and
    // the compact ones; its team's names hidden or passive (the roster's
    // passive flag); the [Options] rows' spacing and the names hidden from the
    // others (name_hiding: 1 also draws them in slot 7).
    math::Fixed map_left{};
    math::Fixed map_right{};
    math::Fixed map_top{};
    std::int32_t tag_background = 0;
    std::int32_t tag_border = 0;
    std::int32_t sick_border = 0;
    bool tags_see_through = false;
    std::int32_t tags_left_off = 0;
    bool compact_tags = false;
    bool team_names_hidden = false;
    bool team_passive = false;
    bool wide_tag_rows = false;
    std::int8_t names_hidden = 0;

    // The match's: its team is invisible (its flags' bit 3), the logic version,
    // the step's elapsed fraction and the display's place between steps, the
    // frame counter the arrow animates by and the shadowed arrows.
    bool invisible = false;
    std::int32_t logic_version = 0;
    std::int32_t step_fraction = 0;
    std::int32_t between_steps = 0;
    std::int32_t frame_count = 0;
    bool shadowed_arrows = false;
};

// The body's sprite as the game chooses it: its glyph with the flip (0x40000)
// and the variant for the aim or the slope, where it is drawn, and its phase
// (the animation value, or a spin for some states).
struct BodySprite {
    std::uint32_t glyph = 0;
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t phase = 0;

    friend constexpr bool operator==(const BodySprite&, const BodySprite&) = default;
};

enum class WormDrawError : std::uint8_t {
    // A knocked or flying worm (sim::WormState KNOCKED, FLYING) with no roll
    // factor: the game's roll is unset there.
    ROLL_WITHOUT_FACTOR,
    // The roll's division overflows (a speed far beyond the roll factor's
    // circumference).
    ROLL_DIVIDE_FAULT,
    // A tag's text picture refused it (TextImageError).
    TEXT_FONT_OUT_OF_TABLE,
    TEXT_NO_FONT,
};

// The body's sprite.
[[nodiscard]] std::expected<BodySprite, WormDrawError> body_sprite(const WormScene& worm);

// The body, with the invisible team's flag (0x200000) and the sick one.
[[nodiscard]] std::expected<void, WormDrawError> draw_body(const WormScene& worm, renderer::DrawList& list);

// On the jet pack, its two flames.
void draw_jet_pack_flames(const WormScene& worm, renderer::DrawList& list);

// While a position is locked, the cloud over the worm, or over the locked
// position once it holds.
void draw_lock_cloud(const WormScene& worm, renderer::DrawList& list);

// The arrow over the worm, its height easing toward its target between steps.
void draw_turn_arrow(const WormScene& worm, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
