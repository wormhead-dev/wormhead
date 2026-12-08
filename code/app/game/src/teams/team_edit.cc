// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_edit.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/sound/sound_tables.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/team_speech.hh>
#include <wh/utils/windows_1252.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// A grave below zero is the team's own picture.
constexpr std::int8_t OWN_GRAVE = -1;
// Where a team's own grave is when User\Graves doesn't list it: before the
// first grave.
constexpr int UNLISTED = -1;
// The location byte of a flag in User\Flags\Default.
constexpr std::uint8_t BUILT_IN = 1;

// The name field at `index`, the team's first.
assets::TeamName& name_field(assets::Team& team, std::size_t index) {
    return index == 0 ? team.name : team.worm_names.at(index - 1);
}

// The name's bytes up to its terminator, and no further than the most it
// holds, in UTF-8.
std::string text_of(const assets::TeamName& name) {
    const auto held = std::span(name).first(MOST_NAME_CHARACTERS);
    const auto end = std::ranges::find(held, std::uint8_t{0});
    return utils::utf8_from_windows_1252(std::span<const std::uint8_t>(held.begin(), end));
}

// The name the game keeps of `text`, none when it can't keep it all.
std::optional<assets::TeamName> kept_name(std::string_view text) {
    const auto bytes = utils::windows_1252_from_utf8(text);
    if (!bytes || bytes->size() > MOST_NAME_CHARACTERS) {
        return std::nullopt;
    }

    assets::TeamName name{};
    std::ranges::copy(*bytes, name.begin());
    return name;
}

// The listed grave the team's own is: the item of its exact name, case
// included, as the editor looks it up, although Windows names a file the same
// in any case.
std::optional<std::size_t> listed_at(const std::vector<OwnGrave>& graves, const assets::Team& team) {
    if (team.grave >= 0 || !team.custom_grave) {
        return std::nullopt;
    }

    const std::string name = assets::team_text(team.custom_grave->file);
    const auto listed = std::ranges::find_if(graves, [&name](const OwnGrave& grave) { return grave.name == name; });
    if (listed == graves.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(listed - graves.begin());
}

// Where `sounds` first has `name`, exactly, as the list's exact search finds it
// from its start.
std::optional<std::size_t> place_of(const std::vector<TeamSound>& sounds, std::string_view name) {
    const auto found = std::ranges::find(sounds, name, &TeamSound::name);
    if (found == sounds.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(found - sounds.begin());
}

// Whether `flags` lists `team`'s flag: an item of its exact name whose location
// is the team's, as the editor looks it up.
bool flag_listed(const std::vector<ListedFlag>& flags, const assets::Team& team) {
    const std::string name = assets::team_text(team.flag_file);
    return std::ranges::any_of(flags, [&name, &team](const ListedFlag& flag) {
        return flag.name == name && (flag.built_in ? BUILT_IN : std::uint8_t{0}) == team.flag_built_in;
    });
}

// `field` holding `name` as the list copies its text into it: the name and
// its terminator, when there is room for it, over what the field held.
void write_name(assets::TeamPath& field, std::string_view name) {
    const std::size_t count = std::min(name.size(), field.size());
    std::ranges::transform(name.substr(0, count), field.begin(),
                           [](char unit) { return static_cast<std::uint8_t>(unit); });
    if (count < field.size()) {
        field.at(count) = 0;
    }
}

int stepped(int value, match_setup::StepWay way, int least, int most) {
    const int next = value + (way == match_setup::StepWay::UP ? 1 : -1);
    if (next > most) {
        return least;
    }

    return next < least ? most : next;
}

}  // namespace

TeamEdit::TeamEdit(const assets::Team& team, std::size_t place)
    : place_(place)
    , was_(team)
    , team_(team)
    , record_grave_(team.custom_grave) {
    for (std::size_t index = 0; index < TEAM_NAME_COUNT; ++index) {
        names_.at(index) = text_of(name_field(team_, index));
    }
}

TeamEdit TeamEdit::new_team(const assets::Team& team, std::size_t place) {
    TeamEdit edit(team, place);
    edit.new_ = true;
    // The editor's save clears a new team's slot first.
    edit.record_grave_.reset();
    return edit;
}

std::string TeamEdit::saved_name() const { return text_of(was_.name); }

void TeamEdit::type_name(std::size_t index, std::string_view text) {
    if (index >= TEAM_NAME_COUNT) {
        return;
    }

    names_.at(index) = std::string(text);
    if (const auto kept = kept_name(text)) {
        name_field(team_, index) = *kept;
    }
}

void TeamEdit::step_weapon(match_setup::StepWay way) {
    constexpr int LAST = static_cast<int>(assets::TEAM_WEAPON_COUNT) - 1;
    const auto weapon = team_.weapon();
    // From none, either way is the first.
    const int next = weapon ? stepped(std::to_underlying(*weapon), way, 0, LAST) : 0;
    team_.team_weapon = static_cast<assets::TeamWeapon>(next);
}

void TeamEdit::step_grave(match_setup::StepWay way) {
    int at = std::min<int>(team_.grave, BUILT_IN_GRAVES - 1);
    if (team_.grave < 0) {
        const auto listed = listed_at(own_graves_, team_);
        at = listed ? BUILT_IN_GRAVES + static_cast<int>(*listed) : UNLISTED;
    }

    const int last = BUILT_IN_GRAVES + static_cast<int>(own_graves_.size()) - 1;
    const int next = stepped(at, way, 0, last);
    // The editor's save writes a grave's name and picture only below zero, so
    // one of the game's leaves the record's as they were.
    if (next < BUILT_IN_GRAVES) {
        team_.grave = static_cast<std::int8_t>(next);
        team_.custom_grave = record_grave_;
        return;
    }

    const OwnGrave& grave = own_graves_.at(static_cast<std::size_t>(next - BUILT_IN_GRAVES));
    team_.grave = OWN_GRAVE;
    team_.custom_grave = assets::CustomGrave{.file = assets::make_team_path(grave.name), .picture = grave.picture};
}

bool TeamEdit::list_own_graves(std::vector<OwnGrave>&& graves) {
    own_graves_ = std::move(graves);
    if (team_.grave >= 0) {
        return false;
    }

    const auto listed = listed_at(own_graves_, team_);
    if (listed && team_.custom_grave) {
        team_.custom_grave->picture = own_graves_.at(*listed).picture;
        return false;
    }

    // The editor finds no item for it, so it zeroes the grave's name and takes
    // Gravestone 1; the picture stays in the record.
    team_.grave = 0;
    if (record_grave_) {
        record_grave_->file = {};
    }

    team_.custom_grave = record_grave_;
    return true;
}

bool TeamEdit::list_flags(const std::vector<ListedFlag>& flags) {
    flag_unlisted_ = false;
    if (flag_listed(flags, team_)) {
        return false;
    }

    const assets::TeamPath file = team_.flag_file;
    const std::uint8_t location = team_.flag_built_in;
    team_.flag_file = assets::make_team_path(DEFAULT_FLAG);
    team_.flag_built_in = BUILT_IN;
    flag_unlisted_ = !flag_listed(flags, team_);
    return team_.flag_file != file || team_.flag_built_in != location;
}

void TeamEdit::list_sounds(std::vector<TeamSound>&& banks, std::vector<TeamSound>&& fanfares) {
    const auto light = [this](SoundList& list, std::vector<TeamSound>&& sounds, std::string_view default_name,
                              const assets::TeamPath& own) {
        list.sounds = std::move(sounds);
        // Each fill ends on the list's first.
        list.lit = list.sounds.empty() ? std::nullopt : std::optional<std::size_t>(std::size_t{0});
        if (const auto found = place_of(list.sounds, default_name)) {
            list.lit = found;
        }

        if (const auto found = new_ ? std::nullopt : place_of(list.sounds, assets::team_text(own))) {
            list.lit = found;
        }
    };

    light(speech_banks_, std::move(banks), assets::default_speech_bank(match_setup::PLAYER_COUNTRY), team_.speech_bank);
    light(fanfares_, std::move(fanfares), assets::default_fanfare(match_setup::PLAYER_COUNTRY), team_.fanfare);
    take_sounds();
}

void TeamEdit::step_speech_bank(match_setup::StepWay way) {
    step_sound(speech_banks_, way);
    take_sounds();
}

void TeamEdit::step_fanfare(match_setup::StepWay way) {
    step_sound(fanfares_, way);
    take_sounds();
}

void TeamEdit::step_sound(SoundList& list, match_setup::StepWay way) {
    if (!list.lit) {
        return;
    }

    const int last = static_cast<int>(list.sounds.size()) - 1;
    list.lit = static_cast<std::size_t>(stepped(static_cast<int>(*list.lit), way, 0, last));
}

void TeamEdit::take_sounds() {
    const auto take = [](const SoundList& list, assets::TeamPath& name, std::uint8_t& built_in) {
        // With nothing lit the list's text isn't copied, and the item's data
        // reads as -1, which isn't the installed data's.
        if (!list.lit) {
            built_in = 0;
            return;
        }

        const TeamSound& lit = list.sounds.at(*list.lit);
        write_name(name, lit.name);
        built_in = lit.built_in ? 1 : 0;
    };

    take(speech_banks_, team_.speech_bank, team_.speech_bank_built_in);
    take(fanfares_, team_.fanfare, team_.fanfare_built_in);
}

std::string TeamEdit::problem() const {
    for (std::size_t index = 0; index < TEAM_NAME_COUNT; ++index) {
        const std::string& typed = names_.at(index);
        const std::string whose = index == 0 ? std::string("The team") : std::format("Worm {}", index);
        if (typed.empty()) {
            return std::format("{} has no name", whose);
        }

        const auto bytes = utils::windows_1252_from_utf8(typed);
        if (!bytes) {
            return std::format("{}'s name has a character the game doesn't have", whose);
        }

        if (bytes->size() > MOST_NAME_CHARACTERS) {
            return std::format("{}'s name is longer than {} characters", whose, MOST_NAME_CHARACTERS);
        }
    }

    return {};
}

}  // namespace wh::game
