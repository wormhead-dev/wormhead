// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/stage/slot_list.hh>

#include <algorithm>
#include <cassert>

namespace wh::sim {

void SlotList::append(ObjectId id) { slots_.push_back(id); }

bool SlotList::empty_slot(ObjectId id) {
    assert(id != NO_OBJECT);
    const auto slot = std::ranges::find(slots_, id);
    if (slot == slots_.end()) {
        return false;
    }

    *slot = NO_OBJECT;
    dirty_ = true;
    return true;
}

// Only a dirty list is squeezed: slots left empty by a reload (which places
// entities at their saved indices) stay until something leaves the list.
void SlotList::compact() {
    if (!dirty_) {
        return;
    }

    std::erase(slots_, NO_OBJECT);
    dirty_ = false;
}

bool SlotList::place_at(std::size_t index, ObjectId id) {
    assert(id != NO_OBJECT);

    if (slots_.size() <= index) {
        slots_.resize(index + 1, NO_OBJECT);
    }

    if (slots_[index] != NO_OBJECT) {
        return false;
    }

    slots_[index] = id;
    return true;
}

std::optional<std::size_t> SlotList::index_of(ObjectId id) const {
    const auto slot = std::ranges::find(slots_, id);
    if (slot == slots_.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(slot - slots_.begin());
}

}  // namespace wh::sim
