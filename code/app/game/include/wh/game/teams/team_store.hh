// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's team store for a run of the app: the saved teams read once from
// the game folder, held in memory, and written whole on each save.
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/teams/team_slots.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::game {

// WA.exe reads User\Teams\WG.WGT once, as it starts, and keeps the teams in
// memory. Each save writes all of them from there, so a change made in memory
// and not saved, such as the Team editor's as it opens, goes in the file with
// the next save of any team.
//
// The file is written whole under another name first, then put in the old
// one's place, so a save cut short leaves the old file. A save is refused
// while the file holds bytes the game itself drops as it saves, and once
// another program has changed the file since it was read or written, which
// the store then says (stale).
class TeamStore {
public:
    // The teams in `game_folder`'s User\Teams\WG.WGT, in its order; none
    // when there is no such file. Why not, for a file WA can't read.
    [[nodiscard]] static std::expected<TeamStore, std::string> read(const std::filesystem::path& game_folder);

    [[nodiscard]] std::span<const assets::Team> teams() const { return file_.teams; }

    [[nodiscard]] const TeamSlots& slots() const { return slots_; }

    // Whether the file can be saved: not while it holds bytes the game
    // itself drops as it saves.
    [[nodiscard]] bool can_save() const { return can_save_; }

    // Whether the file was there. WA.exe writes its default file as it starts
    // when there is none, which WORMHEAD doesn't have, so without one nothing
    // is saved.
    [[nodiscard]] bool found() const { return bytes_.has_value(); }

    // Whether a save was refused because another program changed the file
    // since the store read or wrote it. WA.exe reads its store only once, so
    // nothing in the store says which of its teams the file's now are.
    [[nodiscard]] bool stale() const { return stale_; }

    // The team at `place` changed in memory only, until the next save.
    void hold(std::size_t place, const assets::Team& team);

    // The team at `place` saved as `team`.
    [[nodiscard]] std::expected<void, std::string> save(std::size_t place, const assets::Team& team);
    // `team`, a new team from the Team editor, saved in the lowest free slot,
    // at the place that slot gives it. Why not, as save, or once the store
    // holds the 32 teams the game keeps.
    [[nodiscard]] std::expected<void, std::string> add(const assets::Team& team);
    // The team at `place` deleted and the file saved at once, as the game's
    // editor clears its slot and saves.
    [[nodiscard]] std::expected<void, std::string> remove(std::size_t place);
    // The match's statistics added to its teams once `last`, its last round,
    // ended it (count_match_statistics, with the wins its scheme needs), each
    // team counted in the slot it names, and the file saved, as WA.exe saves
    // its teams after the match's results on the end screens.
    [[nodiscard]] std::expected<void, std::string> count_match(const PlayedRound& last, const MatchTotals& totals);

    bool operator==(const TeamStore&) const = default;

private:
    TeamStore(const std::filesystem::path& game_folder, assets::TeamFile&& file,
              std::optional<std::vector<std::uint8_t>>&& bytes, bool can_save);

    // `file` and `slots` written, and held once written.
    [[nodiscard]] std::expected<void, std::string> write(assets::TeamFile&& file, TeamSlots&& slots);

    std::filesystem::path folder_;
    assets::TeamFile file_;
    TeamSlots slots_;
    // The file's bytes as last read or written, none while there is no file.
    std::optional<std::vector<std::uint8_t>> bytes_;
    bool can_save_ = true;
    bool stale_ = false;
};

}  // namespace wh::game
