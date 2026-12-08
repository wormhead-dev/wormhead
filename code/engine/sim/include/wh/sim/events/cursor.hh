// SPDX-License-Identifier: GPL-3.0-or-later
// The cursor: where a weapon aimed at a point aims. Each
// machine has its own, outside the sync stream, and only this machine's
// player moves it; the team's handler puts it somewhere, and takes it up
// and puts it down for the team's input. The match keeps where it is
// (MatchTransient::cursor) and tells it here; the player's controls
// (wh-controls) move it between the steps.
#pragma once

#include <cstdint>

namespace wh::sim {

// A weapon aimed at a point or with a direction is chosen, and the team aims
// it with the cursor, which starts 32 pixels above the worm. While the worm
// waits to be placed the cursor stays where it was, but no lower than `y`,
// and the camera, its boxes just cleared (CameraFocusReset with every
// reason), is set on the cursor (the match's set box). Positions are 16.16.
struct CursorTaken {
    std::int32_t team = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    bool awaiting_spawn = false;
    friend bool operator==(const CursorTaken&, const CursorTaken&) = default;
};

// The team no longer aims with the cursor.
struct CursorReleased {
    std::int32_t team = 0;
    friend bool operator==(const CursorReleased&, const CursorReleased&) = default;
};

// Message AIM_POSITION, and message SET_TARGET for the Teleport: the cursor is put at a
// place, 16.16. A Teleport target without a direction fires once the
// worm can act.
struct CursorPlaced {
    std::int32_t team = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    bool place_when_ready = false;
    // Message AIM_POSITION's (the team's aim): near the map's right edge its arrow
    // turns, which message SET_TARGET's never does.
    bool from_aim = false;
    friend bool operator==(const CursorPlaced&, const CursorPlaced&) = default;
};

// A cursor's place, 16.16.
struct CursorPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const CursorPoint&, const CursorPoint&) = default;
};

// The team chooses the Girder or the Bridge kit, and the cursor, wherever it
// then is, is kept where the girder's picture fits: the limits as the choice
// found them, which wh::sim::kept_in_view (wh/sim/teams/cursor_view.hh)
// applies. The cursor's own moves keep to the same limits.
struct CursorKeptInView {
    std::int32_t team = 0;
    // The girder's picture (the team's target handle) and the map, in
    // pixels.
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t map_width = 0;
    std::int32_t map_height = 0;
    // Where the picture may lie, in pixels, from left and top to right and
    // bottom: the map, 16 below its top below logic version 42 without a
    // border, with SettingsBlock::girder_cursor_kept_close 8 below the top of a
    // bordered map and 8 inside each side of an indestructible border, and from
    // logic version 252 above the water.
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    // With SettingsBlock::girder_cursor_kept_close, the girder's reach
    // (SettingsBlock::girder_reach, pixels across plus down) holds the cursor
    // near the worm, at (worm_x, worm_y), 16.16; 0 for no reach. Below logic
    // version 31 the reach is from the picture's corner.
    std::int32_t reach = 0;
    std::int32_t worm_x = 0;
    std::int32_t worm_y = 0;
    bool reach_from_corner = false;
    friend bool operator==(const CursorKeptInView&, const CursorKeptInView&) = default;
};

// Message SET_CURSOR_WAY: the cursor's arrow turns its way, 1 or -1 (the team's
// unhashed cursor_way), even when the way is the one it had.
struct CursorTurned {
    std::int32_t team = 0;
    std::int32_t way = 0;
    friend bool operator==(const CursorTurned&, const CursorTurned&) = default;
};

}  // namespace wh::sim
