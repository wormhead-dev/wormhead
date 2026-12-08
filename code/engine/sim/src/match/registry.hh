// SPDX-License-Identifier: GPL-3.0-or-later
// Reaching objects by their registry keys.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/messages/payload.hh>

#include <cstdint>

namespace wh::sim {

// The live object registered under the two keys,
// the newest when several are; no_object for none. The keys are compared
// as the stream carries them, by their low bytes.
[[nodiscard]] ObjectId find_registered(const ObjectTree<Kind>& objects, std::int32_t first, RegistryKind second);

[[nodiscard]] inline ObjectId find_team(const ObjectTree<Kind>& objects, std::int32_t team) {
    return find_registered(objects, team, RegistryKind::TEAM);
}

[[nodiscard]] inline ObjectId find_worm(const ObjectTree<Kind>& objects, std::int32_t team, std::int32_t worm) {
    return find_registered(objects, 16 * team + worm, RegistryKind::WORM);
}

}  // namespace wh::sim
