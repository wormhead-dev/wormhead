// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::renumbering -- the same objects of a match under new numbers.
// A state read back from WA.exe or a recording holds WA.exe's own objects
// but numbers them anew; a director that keeps slots and followed sounds by
// object (ClassicDirector::renumber) is told each object's new number,
// matched by the order WA.exe works through them and their kinds.
#pragma once

#include <wh/sim/stage/object_id.hh>

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace wh::sim {
struct MatchState;
}

namespace wh::audio {

// An object in the match's order of work, and its kind (the index of its
// alternative in sim::Kind).
struct OrderedObject {
    sim::ObjectId id{};
    std::size_t kind = 0;
    friend bool operator==(const OrderedObject&, const OrderedObject&) = default;
};

// The live objects, each owner before its children in their slots: the
// order WA.exe works through them and writes them out, which a state read
// back keeps.
[[nodiscard]] std::vector<OrderedObject> objects_in_order(const sim::MatchState& match);

// Each object of `before` to the object in the same place of `after`, when
// both hold the same kinds in the same order; nothing when they differ.
[[nodiscard]] std::optional<std::map<sim::ObjectId, sim::ObjectId>> renumbering(std::span<const OrderedObject> before,
                                                                                std::span<const OrderedObject> after);
// The same between two states of the match.
[[nodiscard]] std::optional<std::map<sim::ObjectId, sim::ObjectId>> renumbering(const sim::MatchState& before,
                                                                                const sim::MatchState& after);

}  // namespace wh::audio
