// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandscapeView -- the landscape entity's drawing
// state and the work that keeps it moving: its setup, its presentation tick
// between steps (its message PRESENTATION) and the push its debris takes from an
// explosion. None of it is simulation state: WA.exe's stream does not hold it,
// its generator is its own, and the simulation reads none of it back. The
// landscape's drawing (draw_landscape, draw_debris, draw_wind_bar) reads it.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/world/debris_draw.hh>
#include <wh/renderer/match_view/world/landscape_draw.hh>
#include <wh/renderer/resolve/camera.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace wh::renderer::match_view {

// The landscape entity has room for 200 particles; a map with a border gets 66.
inline constexpr std::size_t MAX_DEBRIS = 200;
inline constexpr std::int32_t DEBRIS_WITH_BORDER = 66;

// The landscape entity's drawing fields.
struct LandscapeView {
    std::array<DebrisParticle, MAX_DEBRIS> debris{};
    std::int32_t debris_count = 0;
    std::array<std::int32_t, MAX_SKY_BANDS> sky_bands{};
    std::int32_t sky_band_count = 0;
    // The generator the debris and the bubbles draw from (the match's own LCG,
    // seeded 0x87654321).
    std::uint32_t random = 0;
    std::int32_t steps = 0;          // presentation ticks so far
    std::int32_t wave_phase = 0;     // 0..0xFFFF
    std::int32_t arrow_phase = 0;    // the wind bar's arrows' scroll
    math::Fixed wind_bar_slide{};    // 0 hidden .. 1 shown
    math::Fixed wind_bar_target{};

    [[nodiscard]] std::span<const DebrisParticle> live_debris() const;

    friend bool operator==(const LandscapeView&, const LandscapeView&) = default;
};

struct LandscapeViewSetup {
    // The match is drawn. Without a display there are no sky bands and no
    // debris.
    bool has_display = false;
    // The map has a border: 66 particles instead of 200.
    bool has_border = false;
    // The map's left and right, 16.16; the particles start spread evenly
    // between them.
    math::Fixed map_left{};
    math::Fixed map_right{};
    // The water line, whole pixels; the particles start at most 256 pixels
    // above the top and above it.
    std::int32_t water_line = 0;
    // The sky gradient's left column, top first, as the game reads it (0
    // outside its clip rectangle): the gradient in the bank, or the sky's
    // picture when there is none. Its first 20 distinct colours become the
    // sky's bands.
    std::span<const std::uint8_t> sky_gradient_column{};
};

// The inputs of one presentation tick.
struct LandscapeTick {
    // The wind the background reacts to, 16.16.
    math::Fixed wind{};
    // The map's width, whole pixels.
    std::int32_t map_width = 0;
    // An instant replay is showing; the wind bar slides away.
    bool replaying = false;
    // The detail level; the debris moves from 4 up.
    std::int32_t detail = 0;
    // The water line; a particle that reaches it starts again at the top of the
    // sky.
    std::int32_t water_line = 0;
    // Where the bubbles rise from, whole pixels.
    std::int32_t bubble_line = 0;
    // The map's sides, which the debris wraps around.
    math::Fixed map_left{};
    math::Fixed map_right{};
};

// A bubble the tick asks the effects to add: at (x, y), not moving, of size
// 1..3. The effects refuse it when they hold 96 already or when it starts above
// the water line.
struct BubbleSpawn {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t size = 0;

    friend constexpr bool operator==(const BubbleSpawn&, const BubbleSpawn&) = default;
};

// An explosion's push on the debris, drawn at detail 3 and up.
struct DebrisBlast {
    std::int32_t radius = 0;
    math::Fixed x{};
    math::Fixed y{};
    // BackgroundDebrisParallax, the debris layer's depth; the blast's x is
    // projected into it.
    math::Fixed parallax_depth{};
    // The camera as the last frame placed it.
    renderer::Camera camera{};
    // The match's logic version, which picks its distance metric
    std::int32_t logic_version = 0;
};

enum class LandscapeViewError : std::uint8_t {
    // The water line at -256: WA.exe divides by it plus 256.
    WATER_LINE_DIVIDE_FAULT,
    // The map's width at -512: the bubble's column divides by it plus 512.
    MAP_WIDTH_DIVIDE_FAULT,
    // A debris depth whose sum with 0x1000000 is 1..512 (only a depth with a
    // fraction gets there): the projection's division overflows.
    PARALLAX_DIVIDE_FAULT,
};

// The state a landscape entity starts with.
[[nodiscard]] std::expected<LandscapeView, LandscapeViewError> start_landscape_view(const LandscapeViewSetup& setup);

// The entity's message PRESENTATION: the wind bar slides, the waves and the arrows move
// on, a bubble every eighth tick, the debris moves at detail 4 and up.
[[nodiscard]] std::expected<std::optional<BubbleSpawn>, LandscapeViewError> tick_landscape_view(
    LandscapeView& view, const LandscapeTick& tick);

// The blast pushes every particle within ten times its radius, harder the
// nearer it is.
[[nodiscard]] std::expected<void, LandscapeViewError> push_debris(LandscapeView& view, const DebrisBlast& blast);

}  // namespace wh::renderer::match_view
