// SPDX-License-Identifier: GPL-3.0-or-later The scheme's wind field (wind
// delivery SettingsBlock::wind_delivery, the field's gravity
// SettingsBlock::field_gravity). Below delivery 2 it is plain: the world's
// gravity, scaled by the field's, pulls down and the wind pushes across. From
// delivery 2 it is radial: the field pulls toward the map's centre (or pushes
// away from it when its gravity is negative), by the same force everywhere at
// delivery 2 and by the force over the distance at delivery 3. The radial
// field's arithmetic is in wh/math/wide_float.hh.
#pragma once

#include <match/handlers.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// The field found: none (delivery 0), a plain one, or a radial one that
// pulls, or that pushes or has no pull (gravity 0 or less). At the radial
// field's centre it is PULLS or PUSHES as SettingsBlock::centre_pushes says.
enum class FieldPullKind : std::int32_t {
    NONE = -1,
    PLAIN = 0,
    PULLS = 1,
    PUSHES = 2,
};

// The field's pull on an entity,
// the speed it adds this frame.
struct FieldPull {
    std::int32_t x = 0;
    std::int32_t y = 0;
    // The radial field's distance to the entity from the map's centre, in
    // subpixels; 0 for a plain field.
    float distance = 0;
    FieldPullKind kind = FieldPullKind::PLAIN;  // WA.exe's answer
    // At the radial field's centre WA.exe writes neither speed, leaving its
    // caller's as they were.
    bool pulled = true;
};

// `full_precision` takes the plain field's down pull through the 96-bit
// division, with the entity's gravity scale, rather than the 64-bit one
// without it.
[[nodiscard]] FieldPull field_pull(MatchState& match, const EntityBlock& block, bool full_precision);

// The game's field branch (delivery 1 and up, emulation buckets other than 9): the
// field's forces on an entity. A plain field that pulls, or pushes up while the
// entity is near the map, returns the pull the plain gravity and wind, or in
// emulation bucket 10 an entity's line, take in place of the world's gravity;
// otherwise the forces are done.
[[nodiscard]] std::optional<std::int32_t> feel_field(MatchState& match, ObjectId id, EntityBase& entity);

}  // namespace wh::sim
