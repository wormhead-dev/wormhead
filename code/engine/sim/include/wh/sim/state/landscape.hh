// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape the simulation collides with: the collision mask, one bit a
// pixel (land.dat's second image). Explosions cut it, the physics tests
// against it, and its rows' hashes are part of the sync checksum. The
// terrain art is drawing state and is hashed only below logic version 33.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

struct CollisionMask {
    std::int32_t width = 0;   // in pixels
    std::int32_t height = 0;
    std::size_t stride = 0;   // bytes from one row to the next
    std::vector<std::uint8_t> rows;

    friend bool operator==(const CollisionMask&, const CollisionMask&) = default;
};

struct Landscape {
    CollisionMask mask;
    // Under the pixel bug, the mask as the landscape was built, before its
    // border, which nothing changes after; empty otherwise.
    CollisionMask built_mask;
    // The part of the map explosions may cut, from (clip_left,
    // clip_top) up to but not including (clip_right, clip_bottom).
    std::int32_t clip_left = 0;
    std::int32_t clip_top = 0;
    std::int32_t clip_right = 0;
    std::int32_t clip_bottom = 0;
    // Explosions leave the landscape whole.
    bool indestructible = false;

    friend bool operator==(const Landscape&, const Landscape&) = default;
};

// What the instant replay's undo of the landscape holds. While it is armed,
// each edit of the landscape first saves the rectangle it changes, clamped to
// the map: a 24-byte header, the art's bytes and two rows of mask bytes from
// the byte holding its left edge to the byte holding its right, the display
// mask's and the collision mask's. The buffer holds 0x60000 bytes; a part that
// does not fit makes it full, and nothing more is saved. A full undo cannot put
// the landscape back, so the live engine plays no instant replay. The saved
// bytes themselves are drawing and the snapshot's landscape: only their count
// is kept here.
struct TerrainUndo {
    static constexpr std::int32_t CAPACITY = 0x60000;
    std::int32_t used = 0;
    bool armed = false;
    bool full = false;

    friend bool operator==(const TerrainUndo&, const TerrainUndo&) = default;
};

}  // namespace wh::sim
