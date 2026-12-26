// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/schemes/match_scheme.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/ascii.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

static_assert(MATCH_SCHEME_SIZE == assets::SCHEME_BODY_SIZE);

// What WA's scheme box shows for a CUSTOM scheme that is no file (USER_DEF
// in brackets).
constexpr std::string_view USER_DEFINED = "[ User defined ]";

// The built-ins in the order of the numbers WA exports them as ("{{01}}
// Beginner.wsc" and on), up to Blast Zone: assets' table of the built-ins,
// sorted by its export numbers 1 to 12.
constexpr std::array<std::int32_t, 12> OFFERED{1, 2, 3, 15, 7, 11, 6, 14, 13, 9, 8, 16};

// The English names of the built-ins' language keys.
constexpr std::array<std::pair<std::string_view, std::string_view>, 13> NAMES{{
    {"SCHM_BEGINNER", "Beginner"},
    {"SCHM_DEFAULT", "Intermediate"},
    {"SCHM_ADVANCED", "Pro"},
    {"SCHM_TOURNAMENT", "Tournament"},
    {"SCHM_CLASSIC", "Classic"},
    {"SCHM_RETRO", "Retro"},
    {"SCHM_ARTILLERY", "Artillery"},
    {"SCHM_SUDDENSINKING", "Sudden Sinking"},
    {"SCHM_STRATEGIC", "Strategic"},
    {"SCHM_DARKSIDE", "The Darkside"},
    {"SCHM_ARMAGEDDON", "Armageddon"},
    {"SCHM_BLASTZONE", "Blast Zone"},
    {"SCHM_FULL", "Full Wormage"},
}};

std::size_t offset_of(match_setup::QuickOption option) {
    return static_cast<std::size_t>(std::to_underlying(match_setup::scheme_option(option)));
}

}  // namespace

MatchScheme::MatchScheme(const assets::BuiltinSchemes& builtins) { load(builtins, FIRST_BUILTIN); }

MatchScheme::MatchScheme(std::int32_t builtin, bool stepped, std::span<const std::uint8_t, MATCH_SCHEME_SIZE> bytes,
                         const assets::WormheadRules& wormhead_rules)
    : builtin_(builtin)
    , quick_options_stepped_(stepped)
    , wormhead_rules_(wormhead_rules) {
    std::ranges::copy(bytes, bytes_.begin());
}

MatchScheme MatchScheme::from_file(std::string file, std::span<const std::uint8_t, MATCH_SCHEME_SIZE> bytes,
                                   const assets::WormheadRules& wormhead_rules) {
    MatchScheme scheme(CUSTOM, false, bytes, wormhead_rules);
    scheme.named_file_ = file;
    scheme.file_ = std::move(file);
    return scheme;
}

bool MatchScheme::has_wormhead_rules() const { return assets::any_rule(wormhead_rules_); }

std::string MatchScheme::name() const {
    if (builtin_ == CUSTOM) {
        return named_file_.and_then(filesystem::utf8_file_name).value_or(std::string(USER_DEFINED));
    }

    const std::string_view key = assets::builtin_scheme(builtin_).name_key;
    const auto named = std::ranges::find(NAMES, key, &std::pair<std::string_view, std::string_view>::first);
    std::string name(named == NAMES.end() ? key : named->second);
    if (quick_options_stepped_) {
        name += " *";
    }

    return name;
}

std::uint8_t MatchScheme::quick_option(match_setup::QuickOption option) const { return bytes_[offset_of(option)]; }

std::vector<std::string> MatchScheme::step(const assets::BuiltinSchemes& builtins, match_setup::StepWay way,
                                           std::span<const UserScheme> files) {
    // Where the scheme is among the built-ins and the files, if it is.
    std::optional<std::size_t> at;
    if (file_) {
        const auto found = std::ranges::find_if(
            files, [this](const UserScheme& scheme) { return ids::equal_ignoring_case(scheme.file, *file_); });
        if (found != files.end()) {
            at = OFFERED.size() + static_cast<std::size_t>(std::distance(files.begin(), found));
        }
    } else if (builtin_ != CUSTOM) {
        const auto found = std::ranges::find(OFFERED, builtin_);
        if (found != OFFERED.end()) {
            at = static_cast<std::size_t>(std::distance(OFFERED.begin(), found));
        }
    }

    const std::size_t count = OFFERED.size() + files.size();
    const bool up = way == match_setup::StepWay::UP;
    // From none up is the first and down the last.
    std::size_t next = at ? *at : (up ? count - 1 : 0);
    std::vector<std::string> passed;
    for (std::size_t tried = 0; tried < count; ++tried) {
        next = up ? (next + 1) % count : (next + count - 1) % count;
        if (next < OFFERED.size()) {
            load(builtins, OFFERED[next]);
            return passed;
        }

        const UserScheme& file = files[next - OFFERED.size()];
        if (file.scheme) {
            *this = *file.scheme;
            return passed;
        }

        passed.push_back(file.file);
    }

    return passed;
}

void MatchScheme::step_quick_option(match_setup::QuickOption option, match_setup::StepWay way,
                                    match_setup::StepEnds ends) {
    std::uint8_t& byte = bytes_[offset_of(option)];
    byte = match_setup::step_quick_option(option, byte, way, ends);
    mark_stepped();
    file_.reset();
}

void MatchScheme::step_rule(match_setup::SchemeRule rule, match_setup::StepWay way, match_setup::StepEnds ends) {
    match_setup::step_scheme_rule(bytes_, rule, way, ends);
    make_custom();
}

void MatchScheme::step_weapon(assets::SchemeWeapon weapon, match_setup::WeaponValue value, match_setup::StepWay way,
                              match_setup::StepEnds ends) {
    match_setup::step_weapon_value(bytes_, weapon, value, way, ends);
    make_custom();
}

void MatchScheme::step_super_weapon(assets::SchemeSuperWeapon weapon, match_setup::WeaponValue value,
                                    match_setup::StepWay way, match_setup::StepEnds ends) {
    match_setup::step_super_weapon_value(bytes_, weapon, value, way, ends);
    make_custom();
}

void MatchScheme::switch_team_weapons() {
    match_setup::switch_team_weapons(bytes_);
    make_custom();
}

void MatchScheme::switch_super_weapons() {
    match_setup::switch_super_weapons(bytes_);
    make_custom();
}

void MatchScheme::set_wormhead_rules(const assets::WormheadRules& rules) {
    if (wormhead_rules_ == rules) {
        return;
    }

    wormhead_rules_ = rules;
    make_custom();
}

void MatchScheme::saved_as(std::string file) {
    builtin_ = CUSTOM;
    named_file_ = file;
    file_ = std::move(file);
}

void MatchScheme::file_deleted() {
    file_.reset();
    mark_stepped();
}

void MatchScheme::mark_stepped() {
    // Only the first mark names it anew, as WA's marker does while its
    // modified flag is clear; a save leaves the flag as it was.
    if (!quick_options_stepped_) {
        named_file_.reset();
    }

    quick_options_stepped_ = true;
}

void MatchScheme::make_custom() {
    builtin_ = CUSTOM;
    file_.reset();
    named_file_.reset();
}

void MatchScheme::read_builtin(const assets::BuiltinSchemes& builtins) {
    if (builtin_ != CUSTOM && !quick_options_stepped_ && !has_wormhead_rules()) {
        load(builtins, builtin_);
    }
}

void MatchScheme::load(const assets::BuiltinSchemes& builtins, std::int32_t builtin) {
    builtin_ = builtin;
    quick_options_stepped_ = false;
    file_.reset();
    named_file_.reset();
    bytes_ = builtins.load(builtin).bytes;
    wormhead_rules_ = {};
}

std::span<const std::int32_t> offered_builtin_schemes() { return OFFERED; }

}  // namespace wh::game
