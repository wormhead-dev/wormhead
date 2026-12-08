// SPDX-License-Identifier: GPL-3.0-or-later
// The records of WA.exe's render queue, one struct per record type that WA.exe
// 3.8.1 pushes, with the fields its pushers take. Like wh-protocol's command
// records they share one header, because together they are one format: the
// alternatives of `Record`.
//
// Types 3, 7, 0xA and 0xC have cases in the drain but no pusher anywhere in
// WA.exe 3.8.1 (every writer of the queue's pointer slots is one of the eleven
// pushers below), so no record can have them and they are not modelled. Fields
// a pusher always writes as a constant are not fields here either: the drain
// uses the constant.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/list/sort_key.hh>

#include <cstdint>
#include <variant>
#include <vector>

namespace wh::renderer {

// WA.exe's number for each record type, the word at +0.
enum class RecordType : std::int32_t {
    FILL_AREA = 0x0,
    SCREEN_IMAGE = 0x1,
    WORLD_IMAGE = 0x2,
    SCREEN_SPRITE = 0x4,
    WORLD_SPRITE = 0x5,
    LAYER_SPRITE = 0x6,
    POLYLINE = 0x8,
    TWO_COLOUR_POLYLINE = 0x9,
    OUTLINED_DOT = 0xB,
    TILED_BACKGROUND = 0xD,
    LANDSCAPE = 0xE,
};

// A filled rectangle between two world corners at one depth (type 0). A left or
// top of exactly 0x80000000, or a right or bottom of 0x7FFF0000 after the
// pusher's rounding, is an edge at infinity: the drain keeps it unbounded
// instead of projecting it.
struct FillArea {
    SortKey key{};
    std::int32_t colour = 0;
    math::Fixed left{};
    math::Fixed top{};
    math::Fixed right{};
    math::Fixed bottom{};
    math::Fixed depth{};

    friend bool operator==(const FillArea&, const FillArea&) = default;
};

// A picture drawn at a screen position (type 1): the turn clock, the countdown
// icon, the kill feed. The source rectangle's left edge is always 0.
struct ScreenImage {
    SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    ImageId image{};
    std::int32_t source_top = 0;
    std::int32_t source_right = 0;
    std::int32_t source_bottom = 0;
    std::uint32_t blit_flags = 0;

    friend bool operator==(const ScreenImage&, const ScreenImage&) = default;
};

// A picture drawn at a world position at depth 0 (type 2): name tags, damage
// numbers, world text. Its source rectangle starts at (0, 0).
struct WorldImage {
    SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    ImageId image{};
    std::int32_t source_right = 0;
    std::int32_t source_bottom = 0;
    std::uint32_t blit_flags = 0;

    friend bool operator==(const WorldImage&, const WorldImage&) = default;
};

// A sprite at a view-relative position, not moved by the camera (type 4): the
// instant replay's "R".
struct ScreenSprite {
    SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t sprite = 0;  // the sprite id and its draw flags, as the driver reads them
    std::int32_t phase = 0;    // the animation phase, 16.16, passed whole

    friend bool operator==(const ScreenSprite&, const ScreenSprite&) = default;
};

// A sprite at a world position (type 5): worms, weapons, effects.
struct WorldSprite {
    SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t sprite = 0;
    std::int32_t phase = 0;

    friend bool operator==(const WorldSprite&, const WorldSprite&) = default;
};

// A sprite on a background or water layer (type 6). With `projection` zero it
// is projected once at depth 0; otherwise twice, at depth 0 and at
// `override_depth`, with the second projection replacing x (bit 0) and y (bit
// 1), and bit 2 choosing the parallax projection for both.
struct LayerSprite {
    static constexpr std::uint32_t OVERRIDE_X = 1;
    static constexpr std::uint32_t OVERRIDE_Y = 2;
    static constexpr std::uint32_t PARALLAX = 4;

    SortKey key{};
    std::uint32_t projection = 0;
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed override_depth{};
    std::uint32_t sprite = 0;
    std::int32_t phase = 0;

    friend bool operator==(const LayerSprite&, const LayerSprite&) = default;
};

// One corner of a polyline, stored whole (the pushers copy the vertices).
struct PolylineVertex {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed depth{};

    friend constexpr bool operator==(const PolylineVertex&, const PolylineVertex&) = default;
};

// Line segments in one colour, always at sort key 0xE0000 (type 8).
struct Polyline {
    std::int32_t colour = 0;
    std::vector<PolylineVertex> vertices{};

    friend bool operator==(const Polyline&, const Polyline&) = default;
};

// Line segments in two colours, always at sort key 0xE0000 (type 9): the aiming
// beam, a weapon's arc.
struct TwoColourPolyline {
    std::int32_t colour_a = 0;
    std::int32_t colour_b = 0;
    std::vector<PolylineVertex> vertices{};

    friend bool operator==(const TwoColourPolyline&, const TwoColourPolyline&) = default;
};

// A 2x2 dot ringed by an outline, at a world position at depth 0 (type 0xB; a
// worm's aim marker writes it too).
struct OutlinedDot {
    SortKey key{};
    std::int32_t fill_colour = 0;
    std::int32_t outline_colour = 0;
    math::Fixed x{};
    math::Fixed y{};

    friend bool operator==(const OutlinedDot&, const OutlinedDot&) = default;
};

// The sky gradient strips (type 0xD), always at sort key 0x1B0000 and world y
// -256: they scroll vertically at `depth`, and horizontally only when not
// `screen_anchored`.
struct TiledBackground {
    math::Fixed depth{};
    ImageId image{};
    bool screen_anchored = false;

    friend bool operator==(const TiledBackground&, const TiledBackground&) = default;
};

// The landscape's save-rect grid (type 0xE), always at sort key 0x180000 and
// depth 0, drawn down to `max_height` (the water line).
struct Landscape {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t max_height = 0;

    friend bool operator==(const Landscape&, const Landscape&) = default;
};

using Record = std::variant<FillArea, ScreenImage, WorldImage, ScreenSprite, WorldSprite, LayerSprite, Polyline,
                            TwoColourPolyline, OutlinedDot, TiledBackground, Landscape>;

// WA.exe's type number for a record.
[[nodiscard]] RecordType record_type(const Record& record);

// Whether a record of the type is placed on the screen, where the camera
// never moves it (types 1 and 4: the HUD's pictures and sprites), rather
// than in the world.
[[nodiscard]] constexpr bool on_screen(RecordType type) {
    return type == RecordType::SCREEN_IMAGE || type == RecordType::SCREEN_SPRITE;
}

// The sort key the record's pusher writes at +4.
[[nodiscard]] SortKey sort_key(const Record& record);

// What a record draws: the world the camera shows (fill areas, the sprites
// in the world and on its layers, the sky, the landscape) or what is drawn
// over it to be read (pictures at screen positions, name tags and damage
// numbers, the instant replay's "R", aiming lines and dots).
enum class RecordPart : std::uint8_t {
    WORLD,
    UI,
};

[[nodiscard]] RecordPart record_part(const Record& record);

// The bytes the record's pusher reserves in the queue's 64 KiB pool: 32, 40,
// 52, 24, 24 and 36 for types 0, 1, 2, 4, 5 and 6; 28 and 32 plus 12 per
// vertex for the polylines; 28, 24 and 36 for types 0xB, 0xD and 0xE.
[[nodiscard]] std::int64_t record_size(const Record& record);

}  // namespace wh::renderer
