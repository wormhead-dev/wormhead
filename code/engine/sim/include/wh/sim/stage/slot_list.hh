// SPDX-License-Identifier: GPL-3.0-or-later
// A list of objects as the game keeps them: an object's own
// children, and the world's lists of entities. An object leaves by having its
// slot emptied (the game's walk and the broadcast skip it), so
// a walk over the list keeps its place, and the empty slots are squeezed out
// later, keeping the order of the rest. An index into the list counts the
// empty slots too, which is why the lists are kept with them: an entity's
// index is part of the sync stream.
#pragma once

#include <wh/sim/stage/object_id.hh>

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace wh::sim {

class SlotList {
public:
    void append(ObjectId id);
    // Empties the first slot holding `id`; false when none does.
    bool empty_slot(ObjectId id);
    // Squeezes out the empty slots, if one was emptied since the last time.
    void compact();
    // Puts `id` in slot `index`, adding empty slots up to it, and leaves an
    // occupied slot alone: the reload puts each entity back where it was.
    // The list is not marked dirty.
    bool place_at(std::size_t index, ObjectId id);

    [[nodiscard]] std::size_t size() const { return slots_.size(); }

    // The object in a slot, or no_object when the slot is empty.
    [[nodiscard]] ObjectId operator[](std::size_t index) const { return slots_[index]; }

    [[nodiscard]] std::span<const ObjectId> slots() const { return slots_; }

    // The index of the first slot holding `id`, empty slots counted.
    [[nodiscard]] std::optional<std::size_t> index_of(ObjectId id) const;

    [[nodiscard]] bool dirty() const { return dirty_; }

    friend bool operator==(const SlotList&, const SlotList&) = default;

private:
    std::vector<ObjectId> slots_;
    bool dirty_ = false;
};

}  // namespace wh::sim
