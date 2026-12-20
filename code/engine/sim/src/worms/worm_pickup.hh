// SPDX-License-Identifier: GPL-3.0-or-later
// A worm taking the crates it touches (the pickup scan,
// and its repeat).
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

// While the worm may pick crates up, it takes the first crate within 32
// pixels each way, then from logic version 434 the next, until none is
// left. Returns how many it took.
std::int32_t collect_crates(Worm& worm, MatchDelivery& delivery);

// The first crate within 32 pixels each way, taken: its weapon goes to the
// team's alliance, its health to the worm, then it is gone and the manager
// hears of it. Returns what it held (WEAPON for a weapon or a utility,
// HEALTH, or WEAPONS), NONE for no crate. `double_time` is set when it held
// the Double Time.
CrateKind collect_crate(Worm& worm, MatchDelivery& delivery, bool* double_time);

// The same for the delivering entity `at` taking crates for worm `slot` of
// `team` (1-based): a walking shot takes them for the worm that fired it.
// In a hidden move, any such touch instead claims all non-timed crates in
// reach for the team and returns NONE, without revealing their contents.
CrateKind collect_crate(MatchDelivery& delivery, const EntityBlock& at, std::uint32_t team, std::uint32_t slot,
                        bool* double_time);

// WORMHEAD's hidden move (realtime.hh): crate `crate`, claimed for the worm's
// team, taken by the worm wherever it is, as the pickup scan takes a crate
// within reach. Returns what it held, NONE when the crate has gone.
[[nodiscard]] CrateKind take_claimed_crate(Worm& worm, MatchDelivery& delivery, ObjectId crate);

}  // namespace wh::sim
