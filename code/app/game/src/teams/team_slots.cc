// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_slots.hh>

#include <wh/assets/game_files/team.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>

namespace wh::game {

void TeamSlots::read(std::size_t count) {
    slots_.resize(count);
    for (std::size_t place = 0; place < count; ++place) {
        slots_[place] = static_cast<std::int8_t>(place);
    }
}

std::int8_t TeamSlots::slot(std::size_t place) const {
    return place < slots_.size() ? slots_[place] : static_cast<std::int8_t>(place);
}

std::optional<std::size_t> TeamSlots::place(std::int8_t slot) const {
    const auto found = std::ranges::find(slots_, slot);
    if (found == slots_.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(std::distance(slots_.begin(), found));
}

std::optional<std::int8_t> TeamSlots::lowest_free() const {
    for (std::size_t slot = 0; slot < assets::MAX_STORED_TEAMS; ++slot) {
        if (!std::ranges::contains(slots_, static_cast<std::int8_t>(slot))) {
            return static_cast<std::int8_t>(slot);
        }
    }

    return std::nullopt;
}

std::optional<std::size_t> TeamSlots::new_place() const {
    const auto free = lowest_free();
    if (!free) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(std::ranges::count_if(slots_, [&free](std::int8_t slot) { return slot < *free; }));
}

void TeamSlots::deleted(std::size_t place) {
    if (place < slots_.size()) {
        slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(place));
    }
}

void TeamSlots::added() {
    const auto free = lowest_free();
    const auto place = new_place();
    if (free && place) {
        slots_.insert(slots_.begin() + static_cast<std::ptrdiff_t>(*place), *free);
    }
}

}  // namespace wh::game
