// SPDX-License-Identifier: GPL-3.0-or-later
// Why wh-sim stops setting a match up: a kind of match it refuses rather
// than approximates.
#pragma once

#include <cstdint>

namespace wh::sim::setup {

enum class SetupBlocker : std::uint8_t {
    MISSION,                  // header kinds 2 and 3
    COMPUTER_TEAM,            // out of scope
    BUILTIN_BEFORE_FORMAT_3,  // below header format 3 the built-in index is the process's
    STREAM_LAYOUT,            // logic below first_stream_version
    LEGACY_MANAGER,  // logic -2: the derived manager and its shim
    DRAWN_MAP,          // map type 1
    GENERATED_MAP,            // map type 2, descriptor kind -1
    NAMED_MAP,                // descriptor kinds -2..-4 (the map library)
    UNPORTED,                 // a branch not ported yet; the detail says which
    REFUSED_BY_WA,            // WA.exe's own setup refuses it too; the detail names where
    UNREADABLE_RULES,         // WORMHEAD rules bytes that do not read
    NEWER_RULES,              // WORMHEAD rules of a later version of WORMHEAD
    UNPLAYABLE_RULES,         // WORMHEAD rules that cannot make a playable game or that this build does not play
};

}  // namespace wh::sim::setup
