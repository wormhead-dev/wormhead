// SPDX-License-Identifier: GPL-3.0-or-later
// The slots of WA.exe's team store that the saved teams are in, for a run of
// the app as for a run of the game.
#pragma once

#include <wh/assets/game_files/team.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// WA.exe reads the team file into slots 0 on. A delete frees its team's slot,
// and a new team takes the lowest free slot, while the file holds the teams in
// use in slot order. So after a delete the teams after it keep their slots
// until the game reads the file again, and a new team goes in the file where
// its slot puts it. A match records each team's slot, and its statistics go to
// it.
class TeamSlots {
public:
    // The file read with `count` teams: they take slots 0 on.
    void read(std::size_t count);

    // The slot of the team at `place` in the file. Before any read, a team's
    // slot is its place.
    [[nodiscard]] std::int8_t slot(std::size_t place) const;

    // The place in the file of the team in `slot`, none for a free slot.
    [[nodiscard]] std::optional<std::size_t> place(std::int8_t slot) const;

    // Where a new team goes in the file, the place of the lowest free slot,
    // or none when all 32 are in use.
    [[nodiscard]] std::optional<std::size_t> new_place() const;

    // The team at `place` deleted: its slot is free.
    void deleted(std::size_t place);
    // A new team saved at new_place(), in the lowest free slot.
    void added();

    bool operator==(const TeamSlots&) const = default;

private:
    [[nodiscard]] std::optional<std::int8_t> lowest_free() const;

    // By place in the file, rising.
    std::vector<std::int8_t> slots_;
};

}  // namespace wh::game
