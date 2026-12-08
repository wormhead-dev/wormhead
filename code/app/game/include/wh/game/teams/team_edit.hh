// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/match_setup/quick_options.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The names a team has: its own, then its eight worms'.
inline constexpr std::size_t TEAM_NAME_COUNT = 1 + assets::TEAM_WORM_COUNT;
// The most characters a name holds, as the team file keeps it.
inline constexpr std::size_t MOST_NAME_CHARACTERS = assets::TEAM_NAME_SIZE - 1;
// The game's own graves, grave1.spr to grave6.spr.
inline constexpr std::int8_t BUILT_IN_GRAVES = 6;

// A saved team as the Team editor changes it: its names as typed in, its
// special weapon and its grave, one of the game's or one of User\Graves's.
// Everything else it keeps as it was read, its CPU level too: WORMHEAD makes
// no computer team (computer_team).
class TeamEdit {
public:
    // The team at `place` in the team file, as it was read.
    TeamEdit(const assets::Team& team, std::size_t place);
    // A new team, `team` as the editor starts it (game::new_team), which goes
    // in the team file at `place` once saved (TeamSlots::new_place).
    [[nodiscard]] static TeamEdit new_team(const assets::Team& team, std::size_t place);

    [[nodiscard]] std::size_t place() const { return place_; }

    // Whether the team isn't in the team file yet.
    [[nodiscard]] bool is_new() const { return new_; }

    [[nodiscard]] const assets::Team& was() const { return was_; }

    [[nodiscard]] const assets::Team& team() const { return team_; }

    // The team's name as the team file holds it, in UTF-8.
    [[nodiscard]] std::string saved_name() const;

    // The name at `index`, the team's first, as typed in, in UTF-8.
    [[nodiscard]] const std::string& name(std::size_t index) const { return names_.at(index); }

    // The name at `index` typed in as `text`: the team takes it when the
    // game can keep it.
    void type_name(std::size_t index, std::string_view text);
    // The eight special weapons, going round; a team with none starts on
    // the first.
    void step_weapon(match_setup::StepWay way);
    // The game's six graves, then the listed graves of User\Graves, going
    // round. On one of the game's, the team holds the own grave its record
    // held as the editor opened, none for a new team, as the game's record
    // keeps it (assets::Team::custom_grave).
    void step_grave(match_setup::StepWay way);
    // The graves of User\Graves the grave steps round after the game's
    // (game::own_graves). As the game's editor does, the team's own grave
    // takes its file's picture, which it keeps when saved; when its file
    // isn't listed, the team takes Gravestone 1 in its place instead, and
    // keeps the own grave's picture, without its name, as step_grave keeps
    // an own grave. Whether the team lost its own grave.
    bool list_own_graves(std::vector<OwnGrave>&& graves);

    // The own grave the team's record held as the editor opened, none for a new
    // team, whose picture the editor's save leaves as it is when it can't read
    // the grave's file.
    [[nodiscard]] const std::optional<assets::CustomGrave>& record_grave() const { return record_grave_; }

    // The flags the editor lists (game::flags), which the team's flag is looked
    // up in as the editor looks it up as it opens: the item of that exact name,
    // case included, in the folder its location byte names. When none is, the
    // team's flag becomes DEFAULT_FLAG of User\Flags\Default, the old name's
    // bytes cleared and its picture kept, and is looked up again. Whether the
    // team's flag changed.
    bool list_flags(const std::vector<ListedFlag>& flags);

    // Whether no listed flag is the team's, not even once it took DEFAULT_FLAG:
    // the editor then saves its location byte as 0xFF.
    [[nodiscard]] bool flag_unlisted() const { return flag_unlisted_; }

    // The speech banks and the fanfares the editor lists (game::speech_banks,
    // game::fanfares), each lit as the editor lights its list: the first, then
    // the default bank or fanfare, then a saved team's own, each where the list
    // first has that exact name, case included. The team takes the lit ones as
    // the editor's save writes them, the name and whether it is built in: a
    // team's own name that the installed data lists is built in from now on,
    // and a name not listed gives way to the one lit. With none listed, the
    // team keeps its name, and it isn't built in.
    void list_sounds(std::vector<TeamSound>&& banks, std::vector<TeamSound>&& fanfares);

    // The listed speech banks, going round.
    void step_speech_bank(match_setup::StepWay way);

    // The listed fanfares, going round.
    void step_fanfare(match_setup::StepWay way);

    // Why the team can't be saved as it is, or empty when it can: a name
    // left empty, or one with a character the game doesn't have.
    [[nodiscard]] std::string problem() const;

    bool operator==(const TeamEdit&) const = default;

private:
    std::size_t place_ = 0;
    bool new_ = false;
    assets::Team was_;
    assets::Team team_;
    std::array<std::string, TEAM_NAME_COUNT> names_;
    std::vector<OwnGrave> own_graves_;

    // A list of speech banks or fanfares, and the one lit, none in an empty
    // list.
    struct SoundList {
        std::vector<TeamSound> sounds;
        std::optional<std::size_t> lit;

        bool operator==(const SoundList&) const = default;
    };

    // The lit one of `list` stepped `way`, going round.
    static void step_sound(SoundList& list, match_setup::StepWay way);
    // The team takes the lit speech bank and fanfare (list_sounds).
    void take_sounds();

    SoundList speech_banks_;
    SoundList fanfares_;
    bool flag_unlisted_ = false;
    // The own grave the team's record holds, which the editor's save leaves as
    // it is for one of the game's graves.
    std::optional<assets::CustomGrave> record_grave_;
};

}  // namespace wh::game
